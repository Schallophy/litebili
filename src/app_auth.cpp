#include "app_impl.h"
#include "storage.h"

#include <memory>
#include <thread>
#include <utility>

void AppImpl::loadStoredAccount()
{
    const auto stored = loadSessionFile(data_dir);
    if (!stored)
        return;
    cookies = stored->cookies;
    profile = stored->profile;
    startValidateAccount();
}

void AppImpl::saveAccount()
{
    if (cookies.empty() || !profile.valid())
        return;
    saveSessionFile(data_dir, StoredSession{cookies, profile});
}

void AppImpl::startValidateAccount()
{
    validating_account = true;
    account_offline = false;
    validate_request_id = ++nav_request_serial;
    const uint64_t request_id = validate_request_id;
    const auto async = async_state;
    const std::string cookie_copy = cookies;
    std::thread([async, request_id, cookie_copy] {
        NavEnvelope envelope;
        envelope.purpose = NavPurpose::ValidateSession;
        envelope.request_id = request_id;
        envelope.cookies = cookie_copy;
        envelope.nav = fetchNav(cookie_copy);
        {
            std::lock_guard<std::mutex> lock(async->mutex);
            async->nav_results.push_back(std::move(envelope));
        }
    }).detach();
}

void AppImpl::logout()
{
    if (!profile.valid() && cookies.empty())
        return;
    const bool had_profile = profile.valid();
    ++validate_request_id;
    validating_account = false;
    account_offline = false;
    profile = {};
    cookies.clear();
    removeSessionFile(data_dir);
    closeLogin();
    resetSession(recommend_session, active_kind == FeedKind::Recommend);
    if (had_profile)
        showToast("已退出登录", ui::color::Accent);
}

void AppImpl::openLogin()
{
    if (login_open || font_dialog_open || profile.valid())
        return;
    login_open = true;
    startQrGeneration();
}

void AppImpl::closeLogin()
{
    if (!login_open)
        return;
    login_open = false;
    ++login_token; // 让仍在路上的生成 / 轮询 / 账号结果全部失效
    poll_in_flight = false;
    qr_state = QrUiState::Idle;
    qr_url.clear();
    qr_key.clear();
    qr_error.clear();
}

void AppImpl::startQrGeneration()
{
    ++login_token;
    const uint64_t token = login_token;
    qr_state = QrUiState::Generating;
    qr_url.clear();
    qr_key.clear();
    qr_error.clear();
    poll_in_flight = false;
    const auto async = async_state;
    std::thread([async, token] {
        QrGenerateEnvelope envelope;
        envelope.token = token;
        envelope.data = generateQrCode();
        {
            std::lock_guard<std::mutex> lock(async->mutex);
            async->qr_generate_results.push_back(std::move(envelope));
        }
    }).detach();
}

void AppImpl::tickLogin(double now)
{
    if (!login_open || poll_in_flight || qr_key.empty())
        return;
    if (qr_state != QrUiState::Waiting && qr_state != QrUiState::Scanned)
        return;
    if (now < next_poll_at)
        return;

    poll_in_flight = true;
    const uint64_t token = login_token;
    const std::string key = qr_key;
    const auto async = async_state;
    std::thread([async, token, key] {
        QrPollEnvelope envelope;
        envelope.token = token;
        envelope.poll = pollQrCode(key);
        if (envelope.poll.state == QrPollState::Confirmed)
            envelope.nav = fetchNav(envelope.poll.cookies);
        {
            std::lock_guard<std::mutex> lock(async->mutex);
            async->qr_poll_results.push_back(std::move(envelope));
        }
    }).detach();
}

void AppImpl::completeLogin(const std::string& new_cookies, const UserProfile& new_profile)
{
    cookies = new_cookies;
    profile = new_profile;
    account_offline = false;
    validating_account = false;
    ++validate_request_id;
    saveAccount();

    login_open = false;
    ++login_token; // 已拿到账号，后续轮询结果作废
    poll_in_flight = false;
    qr_state = QrUiState::Idle;
    qr_url.clear();
    qr_key.clear();
    qr_error.clear();

    showToast("已登录：" + ui::ellipsize(fonts, ui::type::ButtonLarge, profile.uname, 220.0f), ui::color::Green);
    // 登录后推荐会变化：清空推荐队列，用带会话的请求重新拉首轮。
    resetSession(recommend_session, active_kind == FeedKind::Recommend);
}

void AppImpl::handleQrGenerated(QrGenerateEnvelope& envelope, double now)
{
    if (!login_open || envelope.token != login_token || qr_state != QrUiState::Generating)
        return;
    if (!envelope.data.error.empty()) {
        qr_state = QrUiState::Failed;
        qr_error = envelope.data.error;
        return;
    }
    qr_url = envelope.data.url;
    qr_key = envelope.data.key;
    qr_state = QrUiState::Waiting;
    poll_in_flight = false;
    next_poll_at = now + 0.6;
}

void AppImpl::handleQrPolled(QrPollEnvelope& envelope, double now)
{
    if (!login_open || envelope.token != login_token)
        return;
    poll_in_flight = false;

    switch (envelope.poll.state) {
    case QrPollState::Waiting:
        qr_state = QrUiState::Waiting;
        next_poll_at = now + kPollIntervalSeconds;
        qr_error.clear();
        break;
    case QrPollState::Scanned:
        qr_state = QrUiState::Scanned;
        next_poll_at = now + kPollIntervalSeconds;
        qr_error.clear();
        break;
    case QrPollState::Expired:
        qr_state = QrUiState::Expired;
        qr_error = "二维码已过期";
        break;
    case QrPollState::Error:
        qr_state = QrUiState::Failed;
        qr_error = envelope.poll.message.empty() ? "登录状态查询失败" : envelope.poll.message;
        break;
    case QrPollState::Confirmed:
        if (envelope.nav.state == NavState::LoggedIn) {
            completeLogin(envelope.poll.cookies, envelope.nav.profile);
        } else {
            qr_state = QrUiState::Failed;
            qr_error = envelope.nav.state == NavState::Error
                ? "登录成功，但读取账号失败：" + envelope.nav.message
                : "登录没有完成，请重新生成二维码";
        }
        break;
    }
}

void AppImpl::handleNav(NavEnvelope& envelope, double now)
{
    (void)now;
    if (envelope.purpose == NavPurpose::ValidateSession) {
        if (envelope.request_id != validate_request_id)
            return;
        validating_account = false;
        if (envelope.nav.state == NavState::LoggedIn) {
            profile = envelope.nav.profile;
            account_offline = false;
            saveAccount();
        } else if (envelope.nav.state == NavState::NotLoggedIn) {
            const bool had_profile = profile.valid();
            profile = {};
            cookies.clear();
            account_offline = false;
            removeSessionFile(data_dir);
            if (had_profile && login_open) {
                // 极端情况：打开登录弹窗时旧会话刚好失效；保留弹窗继续扫码。
            }
            resetSession(recommend_session, active_kind == FeedKind::Recommend);
            if (had_profile)
                showToast("登录已过期，请重新登录", ui::color::Amber);
        } else {
            account_offline = true; // 保留上次的账号展示，不强制退出
        }
        return;
    }

    // CompleteLogin 的账号结果：只在弹窗仍处于本次登录流程时生效。
    if (!login_open || envelope.login_token != login_token)
        return;
    if (envelope.nav.state == NavState::LoggedIn) {
        completeLogin(envelope.cookies, envelope.nav.profile);
    } else {
        qr_state = QrUiState::Failed;
        qr_error = envelope.nav.state == NavState::Error
            ? "登录成功，但读取账号失败：" + envelope.nav.message
            : "登录没有完成，请重新生成二维码";
    }
}

void AppImpl::showToast(const std::string& message, ImU32 accent)
{
    toast_message = message;
    toast_accent = accent;
    toast_expires_at = ImGui::GetTime() + kToastSeconds;
}
