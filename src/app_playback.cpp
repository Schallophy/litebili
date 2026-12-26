#include "app_impl.h"

#include <algorithm>
#include <memory>
#include <thread>
#include <utility>

void AppImpl::openPlayback(const VideoItem& video)
{
    playback_video = video;
    playback_open = true;
    playback_scrubbing = false;
    playback_scrub_seconds = 0.0;
    startPlaybackLoad();
}

void AppImpl::startPlaybackLoad()
{
    player.clear();
    playback_source = {};
    playback_error.clear();
    playback_state = PlaybackState::Loading;
    playback_scrubbing = false;
    playback_scrub_seconds = 0.0;
    playback_headless_playing = false;
    playback_headless_muted = false;
    playback_headless_position = 0.0;
    if (!playback_video.cover_url.empty())
        ensureImage(playback_video.cover_url, 640);

    const uint64_t request_id = ++playback_request_id;
    const auto async = async_state;
    const std::string bvid = playback_video.bvid;
    const std::string cookie = cookies;
    std::thread([async, request_id, bvid, cookie] {
        PlaybackEnvelope envelope;
        envelope.request_id = request_id;
        envelope.source = fetchPlaybackSource(bvid, cookie);
        {
            std::lock_guard<std::mutex> lock(async->mutex);
            async->playback_results.push_back(std::move(envelope));
        }
    }).detach();
}

void AppImpl::closePlayback()
{
    if (!playback_open)
        return;
    ++playback_request_id; // 在途结果作废
    player.clear();
    playback_open = false;
    playback_state = PlaybackState::Idle;
    playback_source = {};
    playback_error.clear();
    playback_scrubbing = false;
    playback_scrub_seconds = 0.0;
    playback_headless_playing = false;
    playback_headless_muted = false;
    playback_headless_position = 0.0;
}

void AppImpl::handlePlaybackResult(PlaybackEnvelope& envelope)
{
    if (!playback_open || envelope.request_id != playback_request_id)
        return;
    if (!envelope.source.error.empty()) {
        playback_error = envelope.source.error;
        playback_state = PlaybackState::Failed;
        return;
    }
    playback_source = std::move(envelope.source);
    if (player.attached()) {
        playback_state = PlaybackState::Buffering;
        player.load(playback_source.url);
    } else {
        // 无头运行器没有 AVPlayerLayer：用独立时钟模拟自动播放，便于截图与语义测试。
        playback_state = PlaybackState::Ready;
        playback_headless_position = 0.0;
        playback_headless_playing = true;
        playback_headless_muted = false;
    }
}

double AppImpl::playbackTotalSeconds() const
{
    if (player.attached())
        return player.duration();
    return static_cast<double>(playback_source.duration_ms) / 1000.0;
}

double AppImpl::playbackCurrentSeconds() const
{
    return player.attached() ? player.currentTime() : playback_headless_position;
}

bool AppImpl::playbackPlaying() const
{
    return player.attached() ? player.playing() : playback_headless_playing;
}

bool AppImpl::playbackMuted() const
{
    return player.attached() ? player.muted() : playback_headless_muted;
}

void AppImpl::togglePlaybackPlay()
{
    if (playback_state != PlaybackState::Ready)
        return;
    if (player.attached()) {
        player.toggle();
        return;
    }
    const double total = playbackTotalSeconds();
    if (!playback_headless_playing && total > 0.0 && playback_headless_position >= total - 0.05)
        playback_headless_position = 0.0;
    playback_headless_playing = !playback_headless_playing;
}

void AppImpl::togglePlaybackMuted()
{
    if (playback_state != PlaybackState::Ready)
        return;
    if (player.attached()) {
        player.setMuted(!player.muted());
        return;
    }
    playback_headless_muted = !playback_headless_muted;
}

void AppImpl::seekPlayback(double seconds)
{
    if (playback_state != PlaybackState::Ready)
        return;
    const double total = playbackTotalSeconds();
    const double target = std::clamp(seconds, 0.0, total > 0.0 ? total : std::max(0.0, seconds));
    if (player.attached()) {
        player.seek(target);
        return;
    }
    playback_headless_position = target;
}

void AppImpl::pausePlaybackForWindowClose()
{
    // 窗口关闭后 App 仍驻留 Dock、计时器停止；必须显式暂停，避免只剩后台声音。
    if (!playback_open)
        return;
    if (player.attached())
        player.pause();
    playback_headless_playing = false;
}

void AppImpl::tickPlayback()
{
    if (!playback_open)
        return;
    if (!player.attached()) {
        if (playback_state == PlaybackState::Ready && playback_headless_playing) {
            const double dt = std::clamp(static_cast<double>(ImGui::GetIO().DeltaTime), 0.0, 0.25);
            const double total = playbackTotalSeconds();
            playback_headless_position += dt;
            if (total > 0.0 && playback_headless_position >= total) {
                playback_headless_position = total;
                playback_headless_playing = false;
            }
        }
        return;
    }
    if (playback_state == PlaybackState::Buffering) {
        if (player.failed()) {
            playback_error = player.errorText();
            if (playback_error.empty())
                playback_error = "视频解码或网络加载失败";
            player.clear();
            playback_state = PlaybackState::Failed;
        } else if (player.ready()) {
            playback_state = PlaybackState::Ready;
            player.setVisible(true);
        }
    } else if (playback_state == PlaybackState::Ready && player.failed()) {
        playback_error = player.errorText();
        if (playback_error.empty())
            playback_error = "视频播放中断";
        player.clear();
        playback_state = PlaybackState::Failed;
    }
}
