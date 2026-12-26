#include "app_impl.h"
#include "accessibility.h"

#include "image_decode.h"

#include <cstdlib>
#include <fstream>
#include <iterator>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>

AppImpl::AppImpl(TextureCache& textures_ref, ui::Fonts fonts_ref, FontPreferences font_prefs_ref, AppOptions options_ref)
    : textures(textures_ref)
    , fonts(fonts_ref)
    , options(options_ref)
    , image_loader(4)
    , async_state(std::make_shared<AsyncState>())
    , data_dir(options_ref.data_dir.empty() ? platform::appSupportDir() : options_ref.data_dir)
    , font_prefs(font_prefs_ref)
    , control_server(controlSocketPath())
{
    appearance_mode = options.appearance_mode;
    system_dark = platform::applicationUsesDarkAppearance();
    applyAppearanceTheme();
    recommend_session.kind = FeedKind::Recommend;
    popular_session.kind = FeedKind::Popular;
    const int64_t now = unixNow();
    recommend_session.recommend_cursor = makeRecommendCursor(now);
    loadBrandMark();
    loadStoredAccount();
    ensureSessionStarted(recommend_session);
    if (fonts.custom_unsupported && font_prefs.hasCustom()) {
        // 旧版本允许把纯拉丁字体存为 UI 字体；启动时回退默认并清掉无效偏好，避免每次都混排。
        font_prefs = {};
        font_save_failed = !saveFontPreferences(data_dir, font_prefs);
    }
    if (!fonts.notice.empty())
        showToast(fonts.notice, ui::color::Amber);

    // 本地截图 / 冒烟检查入口；正常启动不触发。
    if (const char* tab = std::getenv("LITEBILI_TAB"); tab && std::string(tab) == "popular")
        switchFeed(FeedKind::Popular);
    if (const char* login = std::getenv("LITEBILI_OPEN_LOGIN"); login && std::string(login) == "1")
        openLogin();
    if (const char* fonts_dialog = std::getenv("LITEBILI_OPEN_FONTS"); fonts_dialog) {
        const std::string mode = fonts_dialog;
        if (mode == "1") {
            openFontDialog();
        } else if (mode == "faces") {
            openFontDialog();
            stageFontFile(platform::pingFangFontPath());
        }
    }
    if (const char* reload = std::getenv("LITEBILI_TEST_FONT_RELOAD"); reload && std::string(reload) == "1")
        font_reload_requested = true;

    // Tooltip 的悬停延迟跟随系统偏好，不在界面里写死。
    ui::tooltip::setSystemDelayMs(platform::initialToolTipDelayMs());
    if (options.enable_control_server)
        control_server.start();
}

FeedSession& AppImpl::activeSession()
{
    return active_kind == FeedKind::Recommend ? recommend_session : popular_session;
}

void AppImpl::loadBrandMark()
{
    // 侧栏品牌图形是随包的透明 PNG：浅色主题用深色字形，深色主题用亮色字形。
    const auto upload = [&](const char* filename, const char* texture_key) {
        if (textures.contains(texture_key))
            return;
        const std::string path = platform::resourcePath(filename);
        if (path.empty())
            return;
        std::ifstream file(path, std::ios::binary);
        if (!file)
            return;
        const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        DecodedImage decoded;
        if (!decodeImageRgba(bytes, 256, decoded, true))
            return;
        ImageResult image;
        image.key = texture_key;
        image.width = decoded.width;
        image.height = decoded.height;
        image.rgba = std::move(decoded.rgba);
        image.ok = true;
        textures.upload(image);
    };
    upload("BrandMark.png", kBrandMarkTexture);
    upload("BrandMark-OnLight.png", kBrandMarkOnLightTexture);
}

void AppImpl::ensureImage(const std::string& url, int max_size)
{
    if (url.empty() || textures.contains(url) || requested_images.contains(url) || failed_images.contains(url))
        return;
    requested_images.insert(url);
    image_loader.request(url, url, max_size);
}

void AppImpl::drainAsync()
{
    // 图片：后台解码完成后在 UI 线程上传到 Metal。
    ImageResult image;
    while (image_loader.tryPop(image)) {
        if (!image.ok || !textures.upload(image))
            failed_images.insert(image.key);
    }

    std::vector<FeedFetchResult> feed_results;
    std::vector<QrGenerateEnvelope> qr_generated;
    std::vector<QrPollEnvelope> qr_polled;
    std::vector<NavEnvelope> nav_results;
    std::vector<PlaybackEnvelope> playback_results;
    {
        std::lock_guard<std::mutex> lock(async_state->mutex);
        feed_results.swap(async_state->feed_results);
        qr_generated.swap(async_state->qr_generate_results);
        qr_polled.swap(async_state->qr_poll_results);
        nav_results.swap(async_state->nav_results);
        playback_results.swap(async_state->playback_results);
    }

    const double now = ImGui::GetTime();
    for (auto& result : feed_results)
        handleFeedResult(result);
    for (auto& envelope : nav_results)
        handleNav(envelope, now);
    for (auto& envelope : playback_results)
        handlePlaybackResult(envelope);
    for (auto& envelope : qr_generated)
        handleQrGenerated(envelope, now);
    for (auto& envelope : qr_polled)
        handleQrPolled(envelope, now);
}

void AppImpl::handleFeedResult(FeedFetchResult& result)
{
    FeedSession& session = result.kind == FeedKind::Recommend ? recommend_session : popular_session;
    if (result.session_token != session.token || session.feed.pending() == FetchPurpose::None
        || result.request_id != session.pending_request_id)
        return;

    const FetchPurpose arrived = session.feed.pending();

    if (!result.error.empty()) {
        session.feed.onFetchFailed(arrived);
        session.error = result.error;

        // 预载失败时，如果此前排队了“下一批”或“换一批”，继续把显式请求发出去。
        const FetchPurpose follow_up = session.feed.pending();
        if (arrived == FetchPurpose::PrefetchNextRound
            && (follow_up == FetchPurpose::AppendNextBatch || follow_up == FetchPurpose::AppendNewBatch)) {
            const bool refresh_first = follow_up == FetchPurpose::AppendNewBatch && session.pending_refresh_first;
            launchFetch(session, follow_up, refresh_first);
            return;
        }

        if (arrived == FetchPurpose::InitialRound) {
            session.initial_failed = true;
        } else if (arrived == FetchPurpose::PrefetchNextRound) {
            // 预载失败保持安静；末批的“下一批”会在需要时重试。
        } else if (arrived == FetchPurpose::AppendNewBatch) {
            session.pending_refresh_first = false;
            showToast("换一批失败：" + ui::ellipsize(fonts, ui::type::BodySmall, result.error, 320.0f),
                      ui::color::DangerOnDark);
        } else {
            showToast("下一批加载失败：" + ui::ellipsize(fonts, ui::type::BodySmall, result.error, 300.0f),
                      ui::color::DangerOnDark);
        }
        return;
    }

    const size_t old_start = session.feed.batchStart();
    const bool appended = session.feed.onRoundArrived(std::move(result.items), arrived);
    const FetchPurpose follow_up = session.feed.pending();

    if (follow_up == FetchPurpose::AppendNextBatch || follow_up == FetchPurpose::AppendNewBatch) {
        // 预载落地后继续执行排队的动作；换一批的首轮使用 refresh 场景。
        bool refresh_first = false;
        if (follow_up == FetchPurpose::AppendNewBatch) {
            refresh_first = session.pending_refresh_first;
            if (arrived == FetchPurpose::AppendNewBatch)
                session.pending_refresh_first = false;
        }
        if (follow_up == FetchPurpose::AppendNextBatch && arrived == FetchPurpose::AppendNextBatch)
            session.no_new_retries_left = 0;
        launchFetch(session, follow_up, refresh_first);
        return;
    }

    if (!appended) {
        if (arrived == FetchPurpose::InitialRound) {
            session.initial_failed = true;
            session.error = "这一轮没有可显示的视频";
            return;
        }
        if (arrived == FetchPurpose::PrefetchNextRound) {
            // 预载没有带来新内容时停止自动补页，等待显式操作重试。
            return;
        }
        if ((arrived == FetchPurpose::AppendNextBatch || arrived == FetchPurpose::AppendNewBatch)
            && session.no_new_retries_left > 0) {
            session.no_new_retries_left = 0;
            session.pending_refresh_first = false;
            if (session.feed.retryAfterNoNewContent(arrived)) {
                launchFetch(session, arrived, false);
                return;
            }
        }
        showToast("这次没有新视频，稍后再试", ui::color::Accent);
        return;
    }

    if (arrived == FetchPurpose::AppendNextBatch || arrived == FetchPurpose::AppendNewBatch) {
        session.no_new_retries_left = 0;
        session.pending_refresh_first = false;
    }
    session.error.clear();
    session.initial_failed = false;

    (void)old_start;
    if (auto next = session.feed.maybePrefetchNextRound(); next != FetchPurpose::None)
        launchFetch(session, next, false);
}

void AppImpl::handleControlCommands()
{
    std::string command;
    while (control_server.tryPop(command)) {
        bool desired = options.show_placeholders;
        if (command == "placeholders" || command == "placeholders toggle")
            desired = !options.show_placeholders;
        else if (command == "placeholders on")
            desired = true;
        else if (command == "placeholders off")
            desired = false;
        else
            continue;

        options.show_placeholders = desired;
        showToast(desired ? "占位图模式：开" : "占位图模式：关",
                  desired ? ui::color::Amber : ui::color::Accent);
    }
}

void AppImpl::applyAppearanceTheme()
{
    const bool dark = appearance_mode == AppearanceMode::Dark
        || (appearance_mode == AppearanceMode::System && system_dark);
    ui::setTheme(dark ? ui::Theme::Dark : ui::Theme::Light);
}

void AppImpl::setAppearanceMode(AppearanceMode mode)
{
    if (mode == appearance_mode)
        return;
    appearance_mode = mode;
    platform::applyApplicationAppearance(mode);
    system_dark = platform::applicationUsesDarkAppearance();
    applyAppearanceTheme();
    if (!saveAppearancePreferences(data_dir, mode))
        showToast("外观已切换，但设置未能保存", ui::color::Amber);
}

void AppImpl::update()
{
    ui::a11y::beginFrame();
    ui::tooltip::beginFrame();
    if (appearance_mode == AppearanceMode::System) {
        const bool dark = platform::applicationUsesDarkAppearance();
        if (dark != system_dark) {
            system_dark = dark;
            applyAppearanceTheme();
        }
    }
    const ImGuiIO& io = ImGui::GetIO();
    char screen_buffer[32];
    std::snprintf(screen_buffer, sizeof(screen_buffer), "%d-%d",
                  static_cast<int>(io.DisplaySize.x), static_cast<int>(io.DisplaySize.y));
    screen_hint = screen_buffer;

    drainAsync();
    handleControlCommands();

    const double now = ImGui::GetTime();
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        if (playback_open)
            closePlayback();
        else if (login_open)
            closeLogin();
        else if (font_dialog_open)
            closeFontDialog();
    }
    tickLogin(now);
    tickPlayback();

    if (playback_open && playback_state == PlaybackState::Ready && !login_open && !font_dialog_open) {
        if (ImGui::IsKeyPressed(ImGuiKey_Space, false))
            togglePlaybackPlay();
        if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, false))
            seekPlayback(playbackCurrentSeconds() - 5.0);
        if (ImGui::IsKeyPressed(ImGuiKey_RightArrow, false))
            seekPlayback(playbackCurrentSeconds() + 5.0);
        if (ImGui::IsKeyPressed(ImGuiKey_Home, false))
            seekPlayback(0.0);
        if (ImGui::IsKeyPressed(ImGuiKey_End, false))
            seekPlayback(playbackTotalSeconds());
        if (ImGui::IsKeyPressed(ImGuiKey_M, false))
            togglePlaybackMuted();
    }

    const bool command = io.KeySuper || io.KeyCtrl;
    if (!playback_open && !settings_page && !login_open && !font_dialog_open && command) {
        FeedSession& session = activeSession();
        if (ImGui::IsKeyPressed(ImGuiKey_R, false))
            onRefresh(session);
        if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, false))
            onPrev(session);
        if (ImGui::IsKeyPressed(ImGuiKey_RightArrow, false))
            onNext(session);
    }

    drawRoot(now);
    if (login_open)
        drawLoginOverlay(io.DisplaySize, now);
    else if (font_dialog_open)
        drawFontOverlay(io.DisplaySize, now);
    ui::tooltip::draw(fonts, ImGui::GetForegroundDrawList(), io.DisplaySize, now);
    drawToast(ImGui::GetForegroundDrawList(), io.DisplaySize, now);
    ui::a11y::endFrame();
}

App::App(TextureCache& textures, ui::Fonts fonts, FontPreferences font_prefs, AppOptions options)
    : impl_(std::make_unique<AppImpl>(textures, fonts, font_prefs, options))
{
}

App::~App() = default;

void App::update()
{
    impl_->update();
}

bool App::takeFontReload(FontPreferences& out)
{
    return impl_->takeFontReload(out);
}

void App::applyFonts(const ui::Fonts& fonts)
{
    impl_->applyFonts(fonts);
}

void App::attachVideoHost(void* ns_view)
{
    impl_->player.attach(ns_view);
}

void App::pausePlaybackForWindowClose()
{
    impl_->pausePlaybackForWindowClose();
}
