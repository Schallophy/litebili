#import <AppKit/AppKit.h>
#import <AVFoundation/AVFoundation.h>
#import <QuartzCore/QuartzCore.h>

#include "media_player.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <memory>

namespace {

NSString* const kUserAgent = @"Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/537.36 "
                             @"(KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36";

} // namespace

// 只负责显示 AVPlayerLayer，不接收鼠标事件；点击统一由底层 LiteBiliView / ImGui 处理。
@interface LiteBiliVideoSurfaceView : NSView
@end

@implementation LiteBiliVideoSurfaceView

- (NSView*)hitTest:(NSPoint)point
{
    (void)point;
    return nil;
}

- (BOOL)acceptsFirstMouse:(NSEvent*)event
{
    (void)event;
    return YES;
}

@end

// 通知 / seek 回调可能在 MediaPlayer 销毁或重新加载后才被主队列执行；
// 用独立共享状态判断结果是否仍属于当前这一次播放请求。
struct PlaybackSignals {
    std::atomic<bool> reached_end{false};
    std::atomic<uint64_t> generation{0};
};

struct MediaPlayer::Impl {
    __strong NSView* host = nil;
    __strong LiteBiliVideoSurfaceView* surface = nil;
    __strong AVPlayerLayer* layer = nil;
    __strong AVPlayer* player = nil;
    __strong NSString* error_message = nil;
    __strong id end_observer = nil;
    std::shared_ptr<PlaybackSignals> signals = std::make_shared<PlaybackSignals>();
    bool visible = false;

    void stopObservingEnd()
    {
        if (end_observer) {
            [[NSNotificationCenter defaultCenter] removeObserver:end_observer];
            end_observer = nil;
        }
    }
};

MediaPlayer::MediaPlayer()
    : impl_(std::make_unique<Impl>())
{
}

MediaPlayer::~MediaPlayer()
{
    @autoreleasepool {
        impl_->stopObservingEnd();
        ++impl_->signals->generation;
        if (impl_->player)
            [impl_->player pause];
        if (impl_->surface)
            [impl_->surface removeFromSuperview];
    }
}

void MediaPlayer::attach(void* ns_view)
{
    if (!ns_view)
        return;
    NSView* host = (__bridge NSView*)ns_view;
    if (impl_->host == host)
        return;
    @autoreleasepool {
        if (impl_->surface)
            [impl_->surface removeFromSuperview];
        impl_->host = host;
        impl_->surface = [[LiteBiliVideoSurfaceView alloc] initWithFrame:NSZeroRect];
        impl_->surface.wantsLayer = YES;
        impl_->surface.layer.backgroundColor = [NSColor colorWithSRGBRed:0.02 green:0.02 blue:0.025 alpha:1.0].CGColor;
        impl_->surface.layer.cornerRadius = 16.0;
        impl_->surface.layer.masksToBounds = YES;
        impl_->surface.hidden = YES;
        impl_->layer = [AVPlayerLayer playerLayerWithPlayer:nil];
        impl_->layer.videoGravity = AVLayerVideoGravityResizeAspect;
        impl_->layer.backgroundColor = impl_->surface.layer.backgroundColor;
        [impl_->surface.layer addSublayer:impl_->layer];
        [host addSubview:impl_->surface positioned:NSWindowAbove relativeTo:nil];
    }
}

bool MediaPlayer::attached() const
{
    return impl_->surface != nil;
}

void MediaPlayer::load(const std::string& url)
{
    if (!attached() || url.empty())
        return;
    @autoreleasepool {
        impl_->stopObservingEnd();
        ++impl_->signals->generation;
        impl_->error_message = nil;
        impl_->signals->reached_end = false;
        if (!impl_->player) {
            impl_->player = [[AVPlayer alloc] init];
            impl_->player.actionAtItemEnd = AVPlayerActionAtItemEndPause;
        }
        NSURL* ns_url = [NSURL URLWithString:[NSString stringWithUTF8String:url.c_str()]];
        if (!ns_url) {
            impl_->error_message = @"播放地址无效";
            return;
        }
        // B 站 CDN 要求 Referer / UA；AVURLAsset 通过该选项把请求头带到媒体请求。
        NSDictionary* headers = @{@"Referer": @"https://www.bilibili.com/", @"User-Agent": kUserAgent};
        NSDictionary* options = @{@"AVURLAssetHTTPHeaderFieldsKey": headers};
        AVURLAsset* asset = [AVURLAsset URLAssetWithURL:ns_url options:options];
        AVPlayerItem* item = [AVPlayerItem playerItemWithAsset:asset];
        // 到达片尾时 AVPlayer 按 actionAtItemEnd 暂停；用 item 通知记录真实结束，
        // 不依赖 currentTime 与 duration 的浮点误差，播完后再点播放会先零秒 seek。
        const std::shared_ptr<PlaybackSignals> signals = impl_->signals;
        impl_->end_observer = [[NSNotificationCenter defaultCenter]
            addObserverForName:AVPlayerItemDidPlayToEndTimeNotification
                        object:item
                         queue:[NSOperationQueue mainQueue]
                    usingBlock:^(NSNotification* note) {
                        (void)note;
                        signals->reached_end = true;
                    }];
        impl_->layer.player = impl_->player;
        [impl_->player replaceCurrentItemWithPlayerItem:item];
        [impl_->player play];
    }
}

void MediaPlayer::clear()
{
    @autoreleasepool {
        impl_->stopObservingEnd();
        ++impl_->signals->generation;
        impl_->signals->reached_end = false;
        if (impl_->player) {
            [impl_->player pause];
            [impl_->player replaceCurrentItemWithPlayerItem:nil];
        }
        impl_->error_message = nil;
        setVisible(false);
    }
}

void MediaPlayer::setVisible(bool visible)
{
    impl_->visible = visible;
    if (impl_->surface)
        impl_->surface.hidden = !visible;
}

void MediaPlayer::setViewport(float x, float y_top, float width, float height, float viewport_height,
                              float corner_radius)
{
    if (!impl_->surface || !impl_->host)
        return;
    const CGFloat y = static_cast<CGFloat>(viewport_height - y_top - height);
    const NSRect frame = NSMakeRect(x, y, std::max(0.0f, width), std::max(0.0f, height));
    impl_->surface.frame = frame;
    impl_->layer.frame = NSMakeRect(0.0, 0.0, frame.size.width, frame.size.height);
    impl_->surface.layer.cornerRadius = corner_radius;
}

void MediaPlayer::play()
{
    if (!impl_->player || !impl_->player.currentItem)
        return;
    const std::shared_ptr<PlaybackSignals> signals = impl_->signals;
    if (ended()) {
        signals->reached_end = false;
        const uint64_t generation = ++signals->generation;
        AVPlayer* player = impl_->player;
        // 等零秒 seek 完成再 play，避免片尾已暂停的 item 把立即 play 吞掉。
        [player seekToTime:kCMTimeZero
            toleranceBefore:kCMTimeZero
                 toleranceAfter:kCMTimeZero
              completionHandler:^(BOOL finished) {
                  if (finished && signals->generation.load() == generation)
                      [player play];
              }];
        return;
    }
    ++signals->generation;
    [impl_->player play];
}

void MediaPlayer::pause()
{
    ++impl_->signals->generation;
    if (impl_->player)
        [impl_->player pause];
}

void MediaPlayer::toggle()
{
    if (playing())
        pause();
    else
        play();
}

void MediaPlayer::seek(double seconds)
{
    if (!impl_->player || !impl_->player.currentItem)
        return;
    const double total = duration();
    const double target = std::clamp(seconds, 0.0, total > 0.0 ? total : seconds);
    ++impl_->signals->generation;
    if (total > 0.0 && target < total - 0.05)
        impl_->signals->reached_end = false;
    [impl_->player seekToTime:CMTimeMakeWithSeconds(target, 600) toleranceBefore:kCMTimeZero toleranceAfter:kCMTimeZero];
}

void MediaPlayer::setMuted(bool muted_value)
{
    if (impl_->player)
        impl_->player.muted = muted_value ? YES : NO;
}

bool MediaPlayer::ready() const
{
    AVPlayerItem* item = impl_->player ? impl_->player.currentItem : nil;
    return item && item.status == AVPlayerItemStatusReadyToPlay;
}

bool MediaPlayer::playing() const
{
    return impl_->player && impl_->player.timeControlStatus == AVPlayerTimeControlStatusPlaying;
}

bool MediaPlayer::ended() const
{
    if (!impl_->player || !impl_->player.currentItem)
        return false;
    if (impl_->signals->reached_end)
        return !playing();
    const double total = duration();
    const double now = currentTime();
    return total > 0.0 && now >= total - 0.2 && !playing()
        && impl_->player.timeControlStatus == AVPlayerTimeControlStatusPaused;
}

bool MediaPlayer::failed() const
{
    AVPlayerItem* item = impl_->player ? impl_->player.currentItem : nil;
    return (item && item.status == AVPlayerItemStatusFailed) || impl_->error_message != nil;
}

bool MediaPlayer::muted() const
{
    return impl_->player && impl_->player.muted;
}

std::string MediaPlayer::errorText() const
{
    if (impl_->error_message)
        return impl_->error_message.UTF8String;
    AVPlayerItem* item = impl_->player ? impl_->player.currentItem : nil;
    if (item && item.error) {
        NSString* description = item.error.localizedDescription;
        if (description)
            return description.UTF8String;
    }
    return {};
}

double MediaPlayer::currentTime() const
{
    if (!impl_->player)
        return 0.0;
    const CMTime time = impl_->player.currentTime;
    if (!CMTIME_IS_NUMERIC(time))
        return 0.0;
    const double seconds = CMTimeGetSeconds(time);
    return std::isfinite(seconds) ? std::max(0.0, seconds) : 0.0;
}

double MediaPlayer::duration() const
{
    AVPlayerItem* item = impl_->player ? impl_->player.currentItem : nil;
    if (!item)
        return 0.0;
    const CMTime time = item.duration;
    if (!CMTIME_IS_NUMERIC(time))
        return 0.0;
    const double seconds = CMTimeGetSeconds(time);
    return std::isfinite(seconds) ? std::max(0.0, seconds) : 0.0;
}
