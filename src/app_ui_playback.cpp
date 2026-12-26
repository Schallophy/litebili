#include "app_impl.h"

#include "accessibility.h"
#include "format.h"

#include <algorithm>
#include <cmath>
#include <string>

void AppImpl::drawPlayback(ImDrawList* dl, ImVec2 display, double now)
{
    ui::a11y::GroupScope page_group("playback", "播放页", {0.0f, 0.0f, display.x, display.y});
    dl->AddRectFilled(ImVec2(0.0f, 0.0f), display, ui::color::Canvas);

    const float pad = ui::space::huge;
    const float top_height = 72.0f;

    // 顶栏：返回、标题、UP 主。
    {
        ui::ButtonSpec back;
        back.label = "返回";
        back.leading_icon = ui::Icon::ChevronLeft;
        back.style = ui::ButtonStyle::GhostLight;
        back.width = 96.0f;
        back.height = 36.0f;
        back.radius = ui::radius::xl;
        if (ui::button(fonts, "##player_back", ImVec2(pad, (top_height - 36.0f) * 0.5f), back).pressed) {
            closePlayback();
            return;
        }

        const std::string author = playback_video.author.empty() ? "未知 UP 主" : playback_video.author;
        const float title_x = pad + 96.0f + ui::space::xxl;
        const float title_max_w = std::max(120.0f, display.x - title_x - pad);
        const std::string title = ui::ellipsize(fonts, ui::type::Heading, playback_video.title, title_max_w);
        const float title_y = 23.0f;
        ui::textMid(dl, fonts, ui::type::Heading, title_x, title_y, ui::color::Ink, title);
        ui::a11y::addStaticText("playback_title", playback_video.title,
                                {title_x, title_y - 14.0f, ui::measureWidth(fonts, ui::type::Heading, title), 28.0f});
        const std::string author_line = author + " · " + formatCount(playback_video.views) + " 播放 · "
            + formatCount(playback_video.danmaku) + " 弹幕";
        const std::string author_text = ui::ellipsize(fonts, ui::type::Meta, author_line, title_max_w);
        ui::textMid(dl, fonts, ui::type::Meta, title_x, 48.0f, ui::color::Muted, author_text);
        ui::a11y::addStaticText("playback_author", author_line,
                                {title_x, 37.0f, ui::measureWidth(fonts, ui::type::Meta, author_text), 23.0f});
    }

    // 16:9 舞台：宽度由可用高度反推，底部留给控制条。
    const float controls_height = 64.0f;
    const float bottom_reserved = controls_height + ui::space::xxl + 28.0f;
    const float available_h = std::max(180.0f, display.y - top_height - bottom_reserved);
    const float max_w = std::max(320.0f, display.x - pad * 2.0f);
    const float video_w = std::min(max_w, available_h * 16.0f / 9.0f);
    const float video_h = video_w * 9.0f / 16.0f;
    const float video_x = (display.x - video_w) * 0.5f;
    const float video_y = top_height + std::max(0.0f, (available_h - video_h) * 0.5f);
    const ImVec2 stage_min(video_x, video_y);
    const ImVec2 stage_max(video_x + video_w, video_y + video_h);
    const ImVec2 stage_center((stage_min.x + stage_max.x) * 0.5f, (stage_min.y + stage_max.y) * 0.5f);
    const float stage_radius = ui::radius::card;
    player.setViewport(video_x, video_y, video_w, video_h, display.y, stage_radius);

    dl->AddRectFilled(stage_min, stage_max, ui::color::RailBg, stage_radius);
    const ImTextureID cover = textures.get(playback_video.cover_url);
    const float poster_alpha = playback_state == PlaybackState::Ready ? 0.34f : 0.48f;
    if (cover != ImTextureID_Invalid) {
        dl->AddImageRounded(cover, stage_min, stage_max, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f),
                            ui::withAlpha(ui::color::ImageTint, poster_alpha), stage_radius);
    }

    if (playback_state == PlaybackState::Loading) {
        ui::spinner(fonts, dl, ImVec2(stage_center.x, stage_center.y - 16.0f), 16.0f, ui::color::Accent,
                    static_cast<float>(now));
        ui::textCenter(dl, fonts, ui::type::Body, ImVec2(stage_center.x, stage_center.y + 26.0f),
                       ui::color::RailText, "正在获取播放地址…");
    } else if (playback_state == PlaybackState::Buffering) {
        ui::spinner(fonts, dl, ImVec2(stage_center.x, stage_center.y - 16.0f), 16.0f, ui::color::Accent,
                    static_cast<float>(now));
        ui::textCenter(dl, fonts, ui::type::Body, ImVec2(stage_center.x, stage_center.y + 26.0f),
                       ui::color::RailText, "正在缓冲…");
    } else if (playback_state == PlaybackState::Failed) {
        dl->AddRectFilled(stage_min, stage_max, ui::withAlpha(ui::color::RailBg, 0.42f), stage_radius);
        ui::icon(dl, fonts, ui::Icon::Alert, ImVec2(stage_center.x, stage_center.y - 58.0f), 30.0f,
                 ui::color::DangerOnDark);
        ui::textCenter(dl, fonts, ui::type::SectionTitle, ImVec2(stage_center.x, stage_center.y - 20.0f),
                       ui::color::RailText, "无法播放");
        const std::string detail = playback_error.empty() ? "视频加载失败" : playback_error;
        ui::a11y::addStaticText("playback_error", "无法播放：" + detail,
                                {stage_center.x - 180.0f, stage_center.y - 36.0f, 360.0f, 24.0f});
        const std::vector<std::string> lines = ui::wrapText(fonts, ui::type::BodySmall, detail, video_w - 96.0f, 2);
        for (size_t i = 0; i < lines.size(); ++i) {
            ui::textCenter(dl, fonts, ui::type::BodySmall,
                           ImVec2(stage_center.x, stage_center.y + 12.0f + static_cast<float>(i) * 24.0f),
                           ui::color::RailMuted, lines[i]);
        }
        ui::ButtonSpec retry;
        retry.label = "重试";
        retry.leading_icon = ui::Icon::RotateCcw;
        retry.style = ui::ButtonStyle::Accent;
        retry.width = 116.0f;
        retry.height = 40.0f;
        retry.radius = ui::radius::xl;
        if (ui::button(fonts, "##player_retry",
                       ImVec2(stage_center.x - 58.0f, stage_center.y + 66.0f), retry).pressed) {
            startPlaybackLoad();
            return;
        }
    } else if (playback_state == PlaybackState::Ready && !player.attached()) {
        // 无头预览没有 AVPlayerLayer：显示海报与当前播放状态的符号。
        dl->AddCircleFilled(stage_center, 34.0f, ui::withAlpha(ui::color::RailBg, 0.68f));
        const bool playing = playbackPlaying();
        ui::icon(dl, fonts, playing ? ui::Icon::Pause : ui::Icon::Play,
                 ImVec2(stage_center.x + (playing ? 0.0f : 2.0f), stage_center.y), 30.0f, ui::color::RailText);
    }

    // 点击舞台切换播放 / 暂停（非活动窗口也由 LiteBiliView 的首次点击策略接管）。
    const bool controls_enabled = playback_state == PlaybackState::Ready;
    if (playback_state != PlaybackState::Failed) {
        const ui::ButtonState stage_hit = ui::hitButton("##player_stage_click", stage_min,
                                                       stage_max - stage_min, controls_enabled);
        if (controls_enabled) {
            ui::a11y::addButton("player_stage_click", playbackPlaying() ? "暂停视频" : "播放视频",
                                {stage_min.x, stage_min.y, stage_max.x - stage_min.x, stage_max.y - stage_min.y},
                                true, false);
        }
        if (stage_hit.pressed)
            togglePlaybackPlay();
    }

    // 底部控制条：播放 / 暂停、时间、进度条、静音。
    const ImVec2 bar_min(video_x, stage_max.y + ui::space::xxl);
    const ImVec2 bar_max(bar_min.x + video_w, bar_min.y + controls_height);
    dl->AddRectFilled(bar_min, bar_max, ui::color::Surface, ui::radius::xxl);
    dl->AddRect(bar_min, bar_max, ui::color::Line, ui::radius::xxl, 0, ui::stroke::hairline);
    const float center_y = bar_min.y + controls_height * 0.5f;
    float cursor_x = bar_min.x + ui::space::xxl;

    const bool playing = playbackPlaying();
    ui::ButtonSpec play_spec;
    play_spec.leading_icon = playing ? ui::Icon::Pause : ui::Icon::Play;
    play_spec.style = ui::ButtonStyle::Accent;
    play_spec.width = 44.0f;
    play_spec.height = 44.0f;
    play_spec.radius = 22.0f;
    play_spec.enabled = controls_enabled;
    play_spec.tooltip.label = playing ? "暂停" : "播放";
    play_spec.tooltip.shortcut = "空格";
    if (ui::button(fonts, "##player_toggle", ImVec2(cursor_x, center_y - 22.0f), play_spec).pressed)
        togglePlaybackPlay();
    cursor_x += 44.0f + ui::space::xl;

    const double total_safe = std::max(0.0, playbackTotalSeconds());
    double current = playbackCurrentSeconds();
    if (playback_scrubbing)
        current = playback_scrub_seconds;
    current = std::clamp(current, 0.0, total_safe > 0.0 ? total_safe : current);
    if (player.attached() && player.ended())
        current = total_safe;

    const std::string time_text = formatDuration(static_cast<int>(current)) + " / " + formatDuration(static_cast<int>(total_safe));
    // 时间逐秒变化时数字宽度不同；用最宽数字占位预留固定槽位，进度轨道不会左右抖动。
    const std::string time_widest = total_safe >= 3600.0 ? "88:88:88 / 88:88:88" : "88:88 / 88:88";
    const float time_w = std::max(ui::measureWidth(fonts, ui::type::Meta, time_text),
                                  ui::measureWidth(fonts, ui::type::Meta, time_widest));
    ui::textMid(dl, fonts, ui::type::Meta, cursor_x, center_y, ui::color::Text, time_text);
    ui::a11y::addStaticText("playback_time", time_text, {cursor_x, center_y - 11.0f, time_w, 23.0f});
    cursor_x += time_w + ui::space::xxl;

    const float mute_size = 40.0f;
    const float mute_x = bar_max.x - ui::space::xxl - mute_size;
    const float track_x0 = cursor_x;
    const float track_x1 = std::max(track_x0 + 40.0f, mute_x - ui::space::xxl);
    const float track_w = track_x1 - track_x0;
    const double progress = total_safe > 0.0 ? std::clamp(current / total_safe, 0.0, 1.0) : 0.0;

    const ImVec2 seek_pos(track_x0, center_y - 20.0f);
    const ImVec2 seek_size(track_w, 40.0f);
    const bool seek_enabled = controls_enabled && total_safe > 0.0;
    if (controls_enabled) {
        ui::a11y::addButton("player_seek", "播放进度", {seek_pos.x, seek_pos.y, seek_size.x, seek_size.y},
                            seek_enabled, false, "按下快进 5 秒");
    }
    const ui::ButtonState seek = ui::hitButton("##player_seek", seek_pos, seek_size, seek_enabled);
    if (seek_enabled && seek.pressed && !seek.active && !playback_scrubbing) {
        // AXPress 没有拖动坐标：每次按下等价于快进 5 秒，让 VoiceOver 也能操作进度。
        seekPlayback(current + 5.0);
        current = playbackCurrentSeconds();
    } else if (seek.active && total_safe > 0.0) {
        // 按住 / 拖动期间只更新旋钮与时间预览，松开时一次性提交 seek。
        playback_scrubbing = true;
        const float ratio = std::clamp((ImGui::GetIO().MousePos.x - track_x0) / track_w, 0.0f, 1.0f);
        playback_scrub_seconds = static_cast<double>(ratio) * total_safe;
        current = playback_scrub_seconds;
    } else if (playback_scrubbing) {
        playback_scrubbing = false;
        seekPlayback(playback_scrub_seconds);
        current = playback_scrub_seconds;
    }
    const double shown_progress = playback_scrubbing && total_safe > 0.0
        ? std::clamp(playback_scrub_seconds / total_safe, 0.0, 1.0) : progress;

    const float track_y = center_y;
    dl->AddRectFilled(ImVec2(track_x0, track_y - 2.0f), ImVec2(track_x1, track_y + 2.0f),
                      ui::withAlpha(ui::color::Muted, 0.28f), 2.0f);
    const float fill_x = track_x0 + static_cast<float>(shown_progress) * track_w;
    if (fill_x > track_x0)
        dl->AddRectFilled(ImVec2(track_x0, track_y - 2.0f), ImVec2(fill_x, track_y + 2.0f), ui::color::Accent, 2.0f);
    const ImVec2 knob(fill_x, track_y);
    const bool seek_hot = seek_enabled && (seek.hovered || seek.active);
    const ImU32 knob_color = seek_enabled ? ui::color::Accent : ui::color::Subtle;
    dl->AddCircleFilled(knob, seek_hot ? 7.0f : 6.0f, ui::color::Surface);
    dl->AddCircle(knob, seek_hot ? 6.0f : 5.0f, knob_color, 0, 2.0f);

    ui::ButtonSpec mute_spec;
    const bool muted = playbackMuted();
    mute_spec.leading_icon = muted ? ui::Icon::VolumeX : ui::Icon::Volume2;
    mute_spec.style = ui::ButtonStyle::GhostLight;
    mute_spec.width = mute_size;
    mute_spec.height = mute_size;
    mute_spec.radius = mute_size * 0.5f;
    mute_spec.enabled = controls_enabled;
    mute_spec.tooltip.label = muted ? "取消静音" : "静音";
    mute_spec.tooltip.shortcut = "M";
    if (ui::button(fonts, "##player_mute", ImVec2(mute_x, center_y - mute_size * 0.5f), mute_spec).pressed)
        togglePlaybackMuted();
}
