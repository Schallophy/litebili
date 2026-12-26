#include "app_impl.h"
#include "accessibility.h"
#if defined(LITEBILI_DEBUG_MODE) && LITEBILI_DEBUG_MODE
#include "debug_overlay.h"
#endif
#include "format.h"
#include "platform.h"
#include "texture_cache.h"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <string>
#include <vector>

namespace {

constexpr float kCardTextBlockHeight = 104.0f;
constexpr float kBatchBarWidth = 136.0f;
constexpr float kBatchButtonSize = 40.0f;
constexpr float kBatchButtonGap = 8.0f;
constexpr float kBatchBarTop = 90.0f;
constexpr float kGridTop = 152.0f;
constexpr float kGridFooterHeight = 48.0f;

} // namespace

void AppImpl::drawMain(ImDrawList* dl, ImVec2 display, double now)
{
    FeedSession& session = activeSession();
    const BatchFeed& feed = session.feed;
    const float x0 = kRailWidth + 34.0f;
    const float x1 = display.x - 34.0f;
    const float content_w = x1 - x0;
    const float top = 26.0f;

    dl->AddRectFilled(ImVec2(kRailWidth, 0), display, ui::color::Canvas);
    const char* title = active_kind == FeedKind::Recommend ? "首页" : "热门";
    ui::a11y::GroupScope main_group("main_content", title, {kRailWidth, 0.0f, std::max(0.0f, display.x - kRailWidth), display.y});

    // 标题与日期
    ui::textMid(dl, fonts, ui::type::PageTitle, x0, top + ui::type::PageTitle.size * 0.5f + 1.0f,
                ui::color::Ink, title);
    ui::a11y::addStaticText("page_title", title,
                            {x0, top, ui::measureWidth(fonts, ui::type::PageTitle, title), ui::type::PageTitle.size});
    const std::string date = formatDateLabel(std::time(nullptr));
    const float date_w = ui::measureWidth(fonts, ui::type::BodySmall, date);
    ui::textMid(dl, fonts, ui::type::BodySmall, x1 - date_w, top + 20.0f, ui::color::Muted, date);
    ui::a11y::addStaticText("page_date", date, {x1 - date_w, top + 9.0f, date_w, ui::type::BodySmall.size});

    // 第二行：左侧只保留会变化的状态，批次导航条靠右对齐。
    drawBatchStatus(dl, session, ImVec2(x0, kBatchBarTop + kBatchButtonSize * 0.5f), now);
    drawBatchBar(dl, session, ImVec2(x1 - kBatchBarWidth, kBatchBarTop), now);

    // 视频网格区域；底部留出批次计数的固定页脚，不与滚动内容重叠。
    const float grid_height = std::max(0.0f, display.y - kGridTop - kGridFooterHeight);
    const ImGuiIO& io = ImGui::GetIO();
    if (!feed.empty() && !login_open && !font_dialog_open && io.MouseWheel != 0.0f
        && io.MousePos.x >= kRailWidth && io.MousePos.x <= display.x
        && io.MousePos.y >= kGridTop && io.MousePos.y <= kGridTop + grid_height) {
        session.scroll_offset -= io.MouseWheel * 56.0f;
    }
    if (!feed.empty()) {
        drawBatchCounter(dl, feed, (x0 + x1) * 0.5f, display.y - kGridFooterHeight * 0.5f);
        drawGrid(dl, session, x0, kGridTop, content_w, grid_height, now);
    } else if (session.initial_failed) {
        drawErrorState(dl, session, x0, kGridTop, content_w, grid_height);
    } else {
        drawSkeletonGrid(dl, x0, kGridTop, content_w, grid_height, now);
    }
}

void AppImpl::drawBatchBar(ImDrawList* dl, FeedSession& session, ImVec2 origin, double now)
{
    BatchFeed& feed = session.feed;

    const bool busy = feed.isBusy();
    const bool refresh_spinning = feed.pending() == FetchPurpose::AppendNewBatch
        || feed.queuedAction() == QueuedAction::Refresh;
    const bool next_spinning = feed.pending() == FetchPurpose::AppendNextBatch
        || feed.queuedAction() == QueuedAction::Next;

    const float side_radius = kBatchButtonSize * 0.5f;
    const ImVec2 prev_center = origin + ImVec2(side_radius, side_radius);
    const ImVec2 next_center = origin
        + ImVec2((kBatchButtonSize + kBatchButtonGap) * 2.0f + side_radius, side_radius);
    for (const ImVec2 center : {prev_center, next_center}) {
        dl->AddCircleFilled(center, side_radius, ui::color::Surface);
        dl->AddCircle(center, side_radius - ui::stroke::hairline, ui::color::Line, 0, ui::stroke::hairline);
    }

    ui::ButtonSpec prev;
    prev.leading_icon = ui::Icon::ChevronLeft;
    prev.style = ui::ButtonStyle::GhostLight;
    prev.width = kBatchButtonSize;
    prev.height = kBatchButtonSize;
    prev.radius = kBatchButtonSize * 0.5f;
    prev.enabled = feed.canGoPrev();
    prev.tooltip.label = "上一批";
    prev.tooltip.shortcut = "⌘ ←";
    if (ui::button(fonts, "##batch_prev", origin, prev, now).pressed)
        onPrev(session);

    ui::ButtonSpec refresh;
    refresh.leading_icon = ui::Icon::Refresh;
    refresh.style = ui::ButtonStyle::Primary;
    refresh.width = kBatchButtonSize;
    refresh.height = kBatchButtonSize;
    refresh.radius = kBatchButtonSize * 0.5f;
    refresh.enabled = !feed.empty() && (!busy || refresh_spinning);
    refresh.busy = refresh_spinning;
    refresh.tooltip.label = "换一批";
    refresh.tooltip.shortcut = "⌘ R";
    if (ui::button(fonts, "##batch_refresh", origin + ImVec2(kBatchButtonSize + kBatchButtonGap, 0.0f), refresh, now).pressed)
        onRefresh(session);

    ui::ButtonSpec next;
    next.trailing_icon = ui::Icon::ChevronRight;
    next.style = ui::ButtonStyle::GhostLight;
    next.width = kBatchButtonSize;
    next.height = kBatchButtonSize;
    next.radius = kBatchButtonSize * 0.5f;
    next.enabled = !feed.empty() && (!busy || next_spinning);
    next.busy = next_spinning;
    next.tooltip.label = "下一批";
    next.tooltip.shortcut = "⌘ →";
    if (ui::button(fonts, "##batch_next", origin + ImVec2((kBatchButtonSize + kBatchButtonGap) * 2.0f, 0.0f), next, now).pressed)
        onNext(session);
}

void AppImpl::drawBatchStatus(ImDrawList* dl, const FeedSession& session, ImVec2 origin, double now)
{
    const BatchFeed& feed = session.feed;
    std::string status;
    ImU32 dot_color = ui::color::Subtle;
    bool pulse = false;
    if (feed.empty()) {
        if (feed.pending() == FetchPurpose::InitialRound || feed.queuedAction() != QueuedAction::None) {
            status = "正在加载…";
            dot_color = ui::color::Accent;
            pulse = true;
        } else {
            status = "准备加载";
        }
    } else if (feed.queuedAction() == QueuedAction::Refresh || feed.pending() == FetchPurpose::AppendNewBatch) {
        status = "正在换一批…";
        dot_color = ui::color::Accent;
        pulse = true;
    } else if (feed.queuedAction() == QueuedAction::Next || feed.pending() == FetchPurpose::AppendNextBatch) {
        status = "正在加载下一批…";
        dot_color = ui::color::Accent;
        pulse = true;
    } else if (feed.pending() == FetchPurpose::PrefetchNextRound) {
        status = "正在预载下一轮…";
        dot_color = ui::color::Accent;
        pulse = true;
    } else if (feed.nextRoundReady()) {
        // 预载成功是静默的后台行为，不再常驻显示“下一轮已预载”。
        return;
    } else if (feed.aheadCount() > 0) {
        status = "下一轮预载未完成";
        dot_color = ui::color::Amber;
    } else {
        status = "下一轮按需加载";
        dot_color = ui::color::Subtle;
    }

    const float center_y = origin.y;
    const float text_x = origin.x + 14.0f;
    const float dot_x = origin.x + 4.0f;
    const float w = ui::measureWidth(fonts, ui::type::Meta, status);
    float alpha = 1.0f;
    if (pulse)
        alpha = 0.55f + 0.45f * (0.5f + 0.5f * std::sin(static_cast<float>(now) * 4.2f));
    if (pulse)
        dl->AddCircleFilled(ImVec2(dot_x, center_y), 6.0f, ui::withAlpha(dot_color, 0.16f * alpha));
    dl->AddCircleFilled(ImVec2(dot_x, center_y), 3.5f, ui::withAlpha(dot_color, pulse ? alpha : 1.0f));
    ui::textMid(dl, fonts, ui::type::Meta, text_x, center_y, ui::color::Muted, status);
    ui::a11y::addStaticText("batch_status", status,
                            {origin.x - 2.0f, center_y - 11.0f, 16.0f + w, 22.0f});
}

void AppImpl::drawBatchCounter(ImDrawList* dl, const BatchFeed& feed, float center_x, float center_y)
{
    if (feed.empty())
        return;
    const std::string batch = std::to_string(feed.currentIndex() + 1) + " / "
        + std::to_string(feed.batchCount());
    const float w = ui::measureWidth(fonts, ui::type::Meta, batch);
    ui::textMid(dl, fonts, ui::type::Meta, center_x - w * 0.5f, center_y, ui::color::Muted, batch);
    ui::a11y::addStaticText("batch_counter", batch, {center_x - w * 0.5f, center_y - 11.0f, w, 22.0f});
}

void AppImpl::drawGrid(ImDrawList* dl, FeedSession& session, float x0, float top, float width, float height, double now)
{
    const BatchFeed& feed = session.feed;
    const float column_gap = 18.0f;
    const float row_gap = 18.0f;
    const float card_w = (width - 3.0f * column_gap) / 4.0f;
    // 封面始终 16:9；高度不足时由网格纵向滚动消化，不压缩封面。
    const float cover_h = card_w * 9.0f / 16.0f;
    const float card_h = cover_h + kCardTextBlockHeight;
    const float content_h = 2.0f * card_h + row_gap;
    const float max_scroll = std::max(0.0f, content_h - height);
    session.scroll_offset = std::clamp(session.scroll_offset, 0.0f, max_scroll);
    const float scroll = session.scroll_offset;
    const ImVec2 clip_min(x0, top);
    const ImVec2 clip_max(x0 + width, top + height);

    dl->PushClipRect(clip_min, clip_max, true);
    for (size_t slot = 0; slot < kBatchSize; ++slot) {
        const VideoItem* video = feed.itemInCurrentBatch(slot);
        if (!video)
            continue;
        const size_t column = slot % 4;
        const size_t row = slot / 4;
        const ImVec2 pos(x0 + static_cast<float>(column) * (card_w + column_gap),
                         top + static_cast<float>(row) * (card_h + row_gap) - scroll);
        if (pos.y + card_h <= top || pos.y >= top + height)
            continue;
        drawCard(dl, *video, feed.batchStart() + slot, pos, card_w, cover_h, clip_min, clip_max, now);
    }
    dl->PopClipRect();

    if (max_scroll > 0.0f) {
        const float track_x = x0 + width + 10.0f;
        const float thumb_h = std::clamp(height * height / content_h, 36.0f, height);
        const float thumb_y = top + (scroll / max_scroll) * (height - thumb_h);
        dl->AddRectFilled(ImVec2(track_x, top), ImVec2(track_x + 4.0f, top + height),
                          ui::withAlpha(ui::color::Muted, 0.22f), 2.0f);
        dl->AddRectFilled(ImVec2(track_x, thumb_y), ImVec2(track_x + 4.0f, thumb_y + thumb_h),
                          ui::withAlpha(ui::color::Muted, 0.56f), 2.0f);
    }
}

void AppImpl::drawCoverPlaceholder(ImDrawList* dl, ImVec2 p0, ImVec2 p1, float rounding) const
{
    dl->AddRectFilled(p0, p1, ui::color::Placeholder, rounding);
}

void AppImpl::drawCard(ImDrawList* dl, const VideoItem& video, size_t queue_index, ImVec2 pos, float card_width,
                         float cover_height, ImVec2 clip_min, ImVec2 clip_max, double now)
{
    (void)now;
    if (!options.show_placeholders)
        ensureImage(video.cover_url, 640);

    const float card_height = cover_height + kCardTextBlockHeight;
    (void)card_height;
    const std::string bvid_key = std::to_string(queue_index) + "_" + video.bvid;
    const std::string title_id = "##card_" + bvid_key;
    const std::string cover_id = "##card_cover_" + bvid_key;
    const std::string author_id = "##card_author_" + bvid_key;
    const ImVec2 p0 = pos;
    const ImVec2 p1(pos.x + card_width, pos.y + cover_height);
    const float rounding = ui::radius::media;
    const ImTextureID texture = options.show_placeholders ? ImTextureID_Invalid : textures.get(video.cover_url);
    if (texture != ImTextureID_Invalid) {
        dl->AddImageRounded(texture, p0, p1, ImVec2(0, 0), ImVec2(1, 1), ui::color::ImageTint, rounding);
    } else {
        drawCoverPlaceholder(dl, p0, p1, rounding);
    }

    // 推荐理由角标
    if (!video.reason.empty()) {
        const std::string reason = ui::ellipsize(fonts, ui::type::Badge, video.reason, 92.0f);
        ui::badge(dl, fonts, ui::BadgeKind::MediaLabel,
                  ImVec2(p0.x + ui::space::md, p0.y + ui::space::md), reason);
    }

    // 时长角标
    if (video.duration_seconds > 0) {
        const std::string duration = formatDuration(video.duration_seconds);
        const ImVec2 size = ui::badgeSize(fonts, ui::BadgeKind::MediaDuration, duration);
        const ImVec2 d0(p1.x - ui::space::md - size.x, p1.y - ui::space::md - size.y);
        ui::badge(dl, fonts, ui::BadgeKind::MediaDuration, d0, duration);
    }

    // 标题：固定两行高度，换批时网格不跳动。
    const ui::TypeStyle& title_style = ui::type::CardTitle;
    const float title_line_h = title_style.line_height;
    const float title_y = p1.y + 10.0f;
    const std::vector<std::string> title_lines = ui::wrapText(fonts, title_style, video.title, card_width, 2);
    for (size_t i = 0; i < title_lines.size(); ++i) {
        ui::textMid(dl, fonts, title_style, pos.x,
                    title_y + static_cast<float>(i) * title_line_h + title_line_h * 0.5f, ui::color::Text, title_lines[i]);
    }

    // UP 主
    const float author_center_y = title_y + title_line_h * 2.0f + 10.0f;
    const std::string author = video.author.empty() ? "未知 UP 主" : video.author;
    const std::string author_text = ui::ellipsize(fonts, ui::type::Meta, author, card_width);
    ui::textMid(dl, fonts, ui::type::Meta, pos.x, author_center_y, ui::color::Muted, author_text);

    // 播放 / 弹幕
    const float stats_center_y = author_center_y + 20.0f;
    const std::string views = formatCount(video.views);
    ui::icon(dl, fonts, ui::Icon::Play, ImVec2(pos.x + 5.0f, stats_center_y), 10.0f, ui::color::Subtle);
    ui::textMid(dl, fonts, ui::type::Footnote, pos.x + 14.0f, stats_center_y, ui::color::Muted, views);
    const float views_w = ui::measureWidth(fonts, ui::type::Footnote, views);
    const float danmaku_x = pos.x + 14.0f + views_w + 15.0f;
    const std::string danmaku = formatCount(video.danmaku);
    ui::icon(dl, fonts, ui::Icon::Danmaku, ImVec2(danmaku_x + 5.0f, stats_center_y), 11.0f, ui::color::Subtle);
    ui::textMid(dl, fonts, ui::type::Footnote, danmaku_x + 14.0f, stats_center_y, ui::color::Muted, danmaku);

    // 三个独立命中区域：封面、标题 → 视频页；作者名 → UP 主空间；播放量 / 弹幕 / 空白不参与点击。
    auto visible_rect = [&](ImVec2 region_pos, ImVec2 region_size) {
        const float left = std::max(region_pos.x, clip_min.x);
        const float top = std::max(region_pos.y, clip_min.y);
        const float right = std::min(region_pos.x + region_size.x, clip_max.x);
        const float bottom = std::min(region_pos.y + region_size.y, clip_max.y);
        return ImVec4(left, top, right, bottom);
    };
    auto register_link = [&](const std::string& link_id, std::string_view value, ImVec2 region_pos, ImVec2 region_size) {
        const ImVec4 rect = visible_rect(region_pos, region_size);
        if (rect.z > rect.x && rect.w > rect.y) {
            ui::a11y::addLink(link_id, video.title, value, {rect.x, rect.y, rect.z - rect.x, rect.w - rect.y}, true);
        }
    };

    const ImVec2 cover_size(card_width, cover_height);
    const ui::ButtonState cover_state = ui::hitButtonClipped(cover_id.c_str(), p0, cover_size, clip_min, clip_max, true);
    register_link(cover_id, "视频封面", p0, cover_size);

    // 标题按实际换行逐行建立热区：每行只覆盖自己的文字宽度，较短的第二行右侧留白不可点击。
    struct TitleHitRegion {
        ImVec2 pos;
        ImVec2 size;
        ui::ButtonState state;
    };
    std::vector<TitleHitRegion> title_regions;
    title_regions.reserve(title_lines.size());
    const std::string author_label = video.author.empty() ? "未知 UP 主" : video.author;
    bool title_pressed = false;
    const float title_line_gap = std::max(0.0f, title_line_h - title_style.size);
    for (size_t i = 0; i < title_lines.size(); ++i) {
        const float line_width = ui::measureWidth(fonts, title_style, title_lines[i]);
        if (line_width <= 0.0f)
            continue;
        const float line_center_y = title_y + static_cast<float>(i) * title_line_h + title_line_h * 0.5f;
        // 相邻两行之间的行距空隙由两行 hitbox 各承担一半：上一行向下、下一行向上，边界在行间中线相接。
        // 首行上方 / 末行下方仍保持原字框高度，不侵占标题块以外的留白。
        const float extend_up = i > 0 ? title_line_gap * 0.5f : 0.0f;
        const float extend_down = i + 1 < title_lines.size() ? title_line_gap * 0.5f : 0.0f;
        const ImVec2 line_pos(pos.x, line_center_y - title_style.size * 0.5f - extend_up);
        const ImVec2 line_size(line_width, title_style.size + extend_up + extend_down);
        const std::string line_id = i == 0 ? title_id : "##card_title_" + bvid_key + "_" + std::to_string(i + 1);
        ui::ButtonState line_state = ui::hitButtonClipped(line_id.c_str(), line_pos, line_size, clip_min, clip_max, true);
        register_link(line_id, author_label, line_pos, line_size);
        title_pressed = title_pressed || line_state.pressed;
        title_regions.push_back({line_pos, line_size, line_state});
    }

    const std::string author_url = authorSpaceUrl(video);
    const float author_width = ui::measureWidth(fonts, ui::type::Meta, author_text);
    const ImVec2 author_pos(pos.x, author_center_y - ui::type::Meta.size * 0.5f);
    const ImVec2 author_size(author_width, ui::type::Meta.size);
    ui::ButtonState author_state;
    if (!author_url.empty() && author_width > 0.0f) {
        author_state = ui::hitButtonClipped(author_id.c_str(), author_pos, author_size, clip_min, clip_max, true);
        register_link(author_id, "UP 主", author_pos, author_size);
    }

    const bool open_video = cover_state.pressed || title_pressed;
    if (open_video) {
        openPlayback(video);
    } else if (author_state.pressed) {
        if (platform::openUrl(author_url)) {
            const std::string short_author = ui::ellipsize(fonts, ui::type::BodySmall, author, 260.0f);
            showToast("已在浏览器打开：" + short_author + " 的空间", ui::color::Accent);
        } else {
            showToast("无法打开浏览器，请检查默认浏览器设置", ui::color::DangerOnDark);
        }
    }

#if defined(LITEBILI_DEBUG_MODE) && LITEBILI_DEBUG_MODE
    if (options.debug_mode) {
        auto draw_region = [&](ImVec2 region_pos, ImVec2 region_size, const ui::ButtonState& region_state) {
            const ImVec4 rect = visible_rect(region_pos, region_size);
            if (rect.z > rect.x && rect.w > rect.y) {
                ui::debug::drawHitRegion(dl, ImVec2(rect.x, rect.y), ImVec2(rect.z, rect.w),
                                         region_state.hovered, region_state.active);
            }
        };
        draw_region(p0, cover_size, cover_state);
        for (const TitleHitRegion& line : title_regions)
            draw_region(line.pos, line.size, line.state);
        if (!author_url.empty() && author_width > 0.0f)
            draw_region(author_pos, author_size, author_state);
    }
#endif
}

void AppImpl::drawSkeletonGrid(ImDrawList* dl, float x0, float top, float width, float height, double now) const
{
    const float column_gap = 18.0f;
    const float row_gap = 18.0f;
    const float card_w = (width - 3.0f * column_gap) / 4.0f;
    const float normal_cover_h = card_w * 9.0f / 16.0f;
    const float max_cover_h = (height - row_gap) * 0.5f - kCardTextBlockHeight;
    const float cover_h = std::max(76.0f, std::min(normal_cover_h, max_cover_h));
    const float card_h = cover_h + kCardTextBlockHeight;

    const float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(now) * 3.0f);
    const ImU32 cover = ui::mixColor(ui::color::SkeletonCoverA, ui::color::SkeletonCoverB, pulse);
    const ImU32 bar = ui::mixColor(ui::color::SkeletonBarA, ui::color::SkeletonBarB, pulse);
    const ImU32 bar_soft = ui::withAlpha(bar, 0.72f);

    for (size_t slot = 0; slot < kBatchSize; ++slot) {
        const size_t column = slot % 4;
        const size_t row = slot / 4;
        const ImVec2 pos(x0 + static_cast<float>(column) * (card_w + column_gap),
                         top + static_cast<float>(row) * (card_h + row_gap));
        dl->AddRectFilled(pos, ImVec2(pos.x + card_w, pos.y + cover_h), cover, ui::radius::media);
        dl->AddRectFilled(ImVec2(pos.x + card_w * 0.66f, pos.y + cover_h * 0.30f),
                          ImVec2(pos.x + card_w * 0.82f, pos.y + cover_h * 0.46f), ui::color::SkeletonHighlight, 12.0f);
        const float y = pos.y + cover_h + 12.0f;
        dl->AddRectFilled(ImVec2(pos.x, y), ImVec2(pos.x + card_w * 0.88f, y + 15.0f), bar, 7.5f);
        dl->AddRectFilled(ImVec2(pos.x, y + 27.0f), ImVec2(pos.x + card_w * 0.62f, y + 42.0f), bar, 7.5f);
        dl->AddRectFilled(ImVec2(pos.x, y + 58.0f), ImVec2(pos.x + card_w * 0.36f, y + 69.0f), bar_soft, 5.5f);
        dl->AddRectFilled(ImVec2(pos.x, y + 80.0f), ImVec2(pos.x + card_w * 0.50f, y + 91.0f), bar_soft, 5.5f);
    }
}

void AppImpl::drawErrorState(ImDrawList* dl, FeedSession& session, float x0, float top, float width, float height)
{
    const float panel_w = std::min(520.0f, width);
    const float panel_h = 280.0f;
    const float px = x0 + (width - panel_w) * 0.5f;
    const float py = top + std::max(0.0f, (height - panel_h) * 0.5f - 12.0f);
    dl->AddRectFilled(ImVec2(px, py), ImVec2(px + panel_w, py + panel_h), ui::color::Surface, ui::radius::panel);
    dl->AddRect(ImVec2(px, py), ImVec2(px + panel_w, py + panel_h), ui::color::Line, ui::radius::panel, 0, ui::stroke::hairline);

    const float cx = px + panel_w * 0.5f;
    dl->AddCircleFilled(ImVec2(cx, py + 56.0f), 27.0f, ui::color::DangerSoft);
    ui::icon(dl, fonts, ui::Icon::Alert, ImVec2(cx, py + 56.0f), 24.0f, ui::color::Danger);

    const std::string title = active_kind == FeedKind::Recommend ? "首页加载失败" : "热门加载失败";
    ui::textCenter(dl, fonts, ui::type::SectionTitle, ImVec2(cx, py + 108.0f), ui::color::Ink, title);
    ui::a11y::addStaticText("feed_error_title", title, {cx - 180.0f, py + 94.0f, 360.0f, ui::type::SectionTitle.size});

    const std::string message = session.error.empty() ? "网络连接失败，请检查网络后重试" : session.error;
    ui::a11y::addStaticText("feed_error_message", message, {cx - (panel_w - 84.0f) * 0.5f, py + 133.0f, panel_w - 84.0f, 48.0f});
    const std::vector<std::string> lines = ui::wrapText(fonts, ui::type::Body, message, panel_w - 84.0f, 2);
    for (size_t i = 0; i < lines.size(); ++i) {
        ui::textCenter(dl, fonts, ui::type::Body,
                       ImVec2(cx, py + 145.0f + static_cast<float>(i) * 24.0f), ui::color::Muted, lines[i]);
    }

    ui::ButtonSpec retry;
    retry.label = "重试";
    retry.leading_icon = ui::Icon::Refresh;
    retry.style = ui::ButtonStyle::Primary;
    retry.width = 116.0f;
    retry.height = 40.0f;
    retry.tooltip.label = "重试";
    retry.tooltip.detail = "重新加载当前列表";
    if (ui::button(fonts, "##feed_retry", ImVec2(cx - 58.0f, py + 204.0f), retry).pressed)
        showHomeError(session);
}
