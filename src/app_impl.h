#pragma once

// AppImpl 的内部声明：控制器（app*.cpp）和绘制层（app_ui_*.cpp）共用，不对外暴露。

#include "app.h"
#include "batch_feed.h"
#include "bilibili.h"
#include "control.h"
#include "font_catalog.h"
#include "font_prefs.h"
#include "image_loader.h"
#include "model.h"
#include "platform.h"
#include "texture_cache.h"
#include "tooltip.h"
#include "ui_kit.h"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

inline constexpr float kRailWidth = 212.0f;
inline constexpr double kPollIntervalSeconds = 2.0;
inline constexpr double kToastSeconds = 3.4;
inline constexpr const char* kBrandMarkTexture = "asset:BrandMark.png";
inline constexpr const char* kBrandMarkOnLightTexture = "asset:BrandMark-OnLight.png";

inline int64_t unixNow()
{
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

inline uint32_t hashText(std::string_view text)
{
    uint32_t hash = 2166136261u;
    for (unsigned char ch : text) {
        hash ^= ch;
        hash *= 16777619u;
    }
    return hash;
}

inline ImU32 mixColor(ImU32 a, ImU32 b, float t)
{
    auto channel = [&](int shift) {
        const float from = static_cast<float>((a >> shift) & 0xFF);
        const float to = static_cast<float>((b >> shift) & 0xFF);
        return static_cast<int>(from + (to - from) * t);
    };
    return IM_COL32(channel(IM_COL32_R_SHIFT), channel(IM_COL32_G_SHIFT), channel(IM_COL32_B_SHIFT), 255);
}

inline std::string firstUtf8Character(const std::string& text)
{
    if (text.empty())
        return {};
    const auto lead = static_cast<unsigned char>(text[0]);
    size_t length = 1;
    if ((lead & 0xE0) == 0xC0)
        length = 2;
    else if ((lead & 0xF0) == 0xE0)
        length = 3;
    else if ((lead & 0xF8) == 0xF0)
        length = 4;
    if (length > text.size())
        length = 1;
    return text.substr(0, length);
}

struct FeedFetchRequest {
    uint64_t request_id = 0;
    uint64_t session_token = 0;
    FeedKind kind = FeedKind::Recommend;
    FeedRoundPlan plan;
    std::string cookie;
};

struct FeedFetchResult {
    uint64_t request_id = 0;
    uint64_t session_token = 0;
    FeedKind kind = FeedKind::Recommend;
    std::vector<VideoItem> items;
    std::string error;
};

struct QrGenerateEnvelope {
    uint64_t token = 0;
    QrCodeData data;
};

struct QrPollEnvelope {
    uint64_t token = 0;
    QrPollResult poll;
    NavResult nav;
};

enum class NavPurpose {
    ValidateSession,
    CompleteLogin,
};

struct NavEnvelope {
    NavPurpose purpose = NavPurpose::ValidateSession;
    uint64_t request_id = 0;
    uint64_t login_token = 0;
    std::string cookies;
    NavResult nav;
};

struct AsyncState {
    std::mutex mutex;
    std::vector<FeedFetchResult> feed_results;
    std::vector<QrGenerateEnvelope> qr_generate_results;
    std::vector<QrPollEnvelope> qr_poll_results;
    std::vector<NavEnvelope> nav_results;
};

struct FeedSession {
    FeedKind kind = FeedKind::Recommend;
    BatchFeed feed;
    RecommendCursor recommend_cursor;
    int popular_next_page = 1;
    uint64_t token = 0;
    uint64_t pending_request_id = 0;
    std::string error;
    bool initial_failed = false;
    int no_new_retries_left = 0;
    bool pending_refresh_first = false;
    float scroll_offset = 0.0f; // 首页网格纵向滚动偏移（仅内容高于视口时生效）
};

struct PalettePair {
    ImU32 base;
    ImU32 blob;
    ImU32 accent;
};

inline constexpr PalettePair kCoverPalettes[] = {
    {IM_COL32(207, 228, 247, 255), IM_COL32(239, 247, 255, 255), IM_COL32(3, 105, 161, 255)},
    {IM_COL32(252, 216, 227, 255), IM_COL32(255, 242, 247, 255), IM_COL32(190, 24, 93, 255)},
    {IM_COL32(253, 235, 198, 255), IM_COL32(255, 250, 235, 255), IM_COL32(180, 83, 9, 255)},
    {IM_COL32(204, 244, 228, 255), IM_COL32(240, 253, 248, 255), IM_COL32(4, 120, 87, 255)},
    {IM_COL32(224, 222, 254, 255), IM_COL32(245, 243, 255, 255), IM_COL32(109, 40, 217, 255)},
    {IM_COL32(210, 225, 244, 255), IM_COL32(240, 247, 255, 255), IM_COL32(30, 64, 175, 255)},
};

inline constexpr ImU32 kAuthorDots[] = {
    IM_COL32(14, 165, 233, 255),
    IM_COL32(244, 114, 182, 255),
    IM_COL32(245, 158, 11, 255),
    IM_COL32(16, 185, 129, 255),
    IM_COL32(139, 92, 246, 255),
};

struct AppImpl {
    AppImpl(TextureCache& textures_ref, ui::Fonts fonts_ref, FontPreferences font_prefs_ref, AppOptions options_ref);

    void update();

    // --- 异步结果 ---
    void loadBrandMark();
    void drainAsync();
    void ensureImage(const std::string& url, int max_size);
    void handleFeedResult(FeedFetchResult& result);
    void handleQrGenerated(QrGenerateEnvelope& envelope, double now);
    void handleQrPolled(QrPollEnvelope& envelope, double now);
    void handleNav(NavEnvelope& envelope, double now);

    // --- 首页批次 ---
    FeedSession& activeSession();
    void ensureSessionStarted(FeedSession& session);
    void resetSession(FeedSession& session, bool start_now);
    void launchFetch(FeedSession& session, FetchPurpose purpose, bool refresh_first);
    void maybePrefetch(FeedSession& session);
    void onPrev(FeedSession& session);
    void onNext(FeedSession& session);
    void onRefresh(FeedSession& session);
    void switchFeed(FeedKind kind);
    void showHomeError(FeedSession& session);

    // --- 账号与登录 ---
    void loadStoredAccount();
    void saveAccount();
    void startValidateAccount();
    void logout();
    void openLogin();
    void closeLogin();
    void startQrGeneration();
    void tickLogin(double now);
    void completeLogin(const std::string& cookies, const UserProfile& profile);

    // --- 字体设置 ---
    void openFontDialog();
    void closeFontDialog();
    void openFontPicker();
    bool stageFontFile(const std::string& path);
    void selectFontFamily(int family_index);
    void resetFontDraft();
    void refreshFontDraftLabels();
    void applyFontDraft();
    void applyFontFamilyName(const std::string& family);
    void resetFontFamily();
    bool takeFontReload(FontPreferences& out);
    void applyFonts(const ui::Fonts& new_fonts);

    void handleControlCommands();
    void applyAppearanceTheme();
    void setAppearanceMode(AppearanceMode mode);
    void showToast(const std::string& message, ImU32 accent);
    void drawToast(ImDrawList* dl, ImVec2 display, double now);

    // --- 绘制 ---
    void drawRoot(double now);
    void drawSidebar(ImDrawList* dl, ImVec2 display, double now);
    void drawMain(ImDrawList* dl, ImVec2 display, double now);
    void drawSettings(ImDrawList* dl, ImVec2 display, double now);
    void drawBatchBar(ImDrawList* dl, FeedSession& session, ImVec2 origin, double now);
    void drawBatchStatus(ImDrawList* dl, FeedSession& session, float right_x, float center_y, double now);
    void drawGrid(ImDrawList* dl, FeedSession& session, float x0, float top, float width, float height, double now);
    void drawCard(ImDrawList* dl, const VideoItem& video, size_t queue_index, ImVec2 pos, float card_width,
                  float cover_height, ImVec2 clip_min, ImVec2 clip_max, double now);
    void drawCoverPlaceholder(ImDrawList* dl, ImVec2 p0, ImVec2 p1, float rounding) const;
    void drawSkeletonGrid(ImDrawList* dl, float x0, float top, float width, float height, double now) const;
    void drawErrorState(ImDrawList* dl, FeedSession& session, float x0, float top, float width, float height);
    void drawLoginOverlay(ImVec2 display, double now);
    void drawFontOverlay(ImVec2 display, double now);
    void drawFontSlots(ImDrawList* dl, ImVec2 card_min, ImVec2 card_max, double now);
    void drawFontFacePicker(ImDrawList* dl, ImVec2 card_min, ImVec2 card_max, double now);
    bool drawQrCode(ImDrawList* dl, ImVec2 box_min, float box_size, const std::string& url, float alpha) const;
    void drawAvatar(ImDrawList* dl, ImVec2 center, float radius, ImU32 fallback_color);

    TextureCache& textures;
    ui::Fonts fonts;
    AppOptions options;
    AppearanceMode appearance_mode = AppearanceMode::System;
    bool system_dark = false;
    ImageLoader image_loader;
    std::shared_ptr<AsyncState> async_state;
    std::string data_dir;

    std::unordered_set<std::string> requested_images;
    std::unordered_set<std::string> failed_images;

    // 首页
    FeedSession recommend_session;
    FeedSession popular_session;
    FeedKind active_kind = FeedKind::Recommend;
    bool settings_page = false; // 当前主区域显示设置页
    uint64_t request_serial = 0;
    std::string screen_hint = "1440-900";

    // 账号
    std::string cookies;
    UserProfile profile;
    bool account_offline = false;
    bool validating_account = false;
    uint64_t nav_request_serial = 0;
    uint64_t validate_request_id = 0;

    // 扫码登录
    bool login_open = false;
    uint64_t login_token = 0;
    enum class QrUiState {
        Idle,
        Generating,
        Waiting,
        Scanned,
        Expired,
        Failed,
    };
    QrUiState qr_state = QrUiState::Idle;
    std::string qr_url;
    std::string qr_key;
    std::string qr_error;
    double next_poll_at = 0.0;
    bool poll_in_flight = false;

    // 字体设置
    FontPreferences font_prefs;
    bool font_reload_requested = false;
    bool font_save_failed = false;
    bool font_dialog_open = false;
    enum class FontDialogPage {
        Slots,
        Faces,
    };
    FontDialogPage font_dialog_page = FontDialogPage::Slots;
    FontPreferences font_draft;
    std::string font_draft_family_label;
    std::string font_draft_style_label;
    std::string font_draft_source_label;
    std::string font_dialog_error;
    FontFileInfo pending_font_file;
    std::vector<FontFamilyInfo> pending_font_families;
    int pending_font_family_index = -1;
    float pending_font_scroll = 0.0f;

    // 设置页字体名输入与补全
    std::vector<std::string> installed_font_families;
    bool installed_font_families_loaded = false;
    char font_name_input[128] = {};
    std::string font_name_seed;
    bool font_name_was_active = false;
    bool font_dropdown_suppressed = false;
    int font_suggestion_highlight = 0;
    int font_dropdown_first = 0;
    float font_dropdown_wheel = 0.0f;

    // Toast
    std::string toast_message;
    ImU32 toast_accent = ui::color::Cyan;
    double toast_expires_at = 0.0;

    // 运行中本地控制通道（最后声明，析构时先停线程并移除套接字）。
    ControlServer control_server;
};
