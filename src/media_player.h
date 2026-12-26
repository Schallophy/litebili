#pragma once

#include <memory>
#include <string>

// 原生 AVPlayer + AVPlayerLayer 封装。视频层作为独立子视图覆盖在 Metal 画布之上，
// 只占据 AppImpl 每帧传入的 16:9 舞台矩形；ImGui 继续绘制页面与播放控制。
class MediaPlayer {
public:
    MediaPlayer();
    ~MediaPlayer();

    MediaPlayer(const MediaPlayer&) = delete;
    MediaPlayer& operator=(const MediaPlayer&) = delete;

    // 必须在主线程调用。无头运行器不调用 attach，此时所有播放操作安全地成为空操作。
    void attach(void* ns_view);
    bool attached() const;

    void load(const std::string& url);
    void clear();

    void setVisible(bool visible);
    void setViewport(float x, float y_top, float width, float height, float viewport_height, float corner_radius);

    void play();
    void pause();
    void toggle();
    void seek(double seconds);
    void setMuted(bool muted);

    bool ready() const;
    bool playing() const;
    bool ended() const;
    bool failed() const;
    bool muted() const;
    std::string errorText() const;
    double currentTime() const;
    double duration() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
