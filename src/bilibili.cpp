#include "bilibili.h"

#include "format.h"

#include <nlohmann/json.hpp>

#include <CommonCrypto/CommonDigest.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <map>
#include <mutex>
#include <thread>
#include <utility>

using json = nlohmann::json;

namespace {

constexpr const char* kUserAgent =
    "Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/537.36 "
    "(KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36";

// WBI 混淆表。
constexpr int kMixinKeyEncTab[64] = {
    46, 47, 18, 2, 53, 8, 23, 32, 15, 50, 10, 31, 58, 3, 45, 35,
    27, 43, 5, 49, 33, 9, 42, 19, 29, 28, 14, 39, 12, 38, 41, 13,
    37, 48, 7, 16, 24, 55, 40, 61, 26, 17, 0, 1, 60, 51, 30, 4,
    22, 25, 54, 21, 56, 59, 6, 63, 57, 62, 11, 36, 20, 34, 44, 52,
};

constexpr auto kWbiKeyTtl = std::chrono::minutes(30);

std::vector<std::string> commonHeaders(const std::string& cookie = {})
{
    std::vector<std::string> headers = {
        std::string("User-Agent: ") + kUserAgent,
        "Referer: https://www.bilibili.com/",
        "Accept: application/json, text/plain, */*",
        "Accept-Language: zh-CN,zh;q=0.9",
    };
    if (!cookie.empty())
        headers.push_back("Cookie: " + cookie);
    return headers;
}

json parseJson(const std::string& body, bool& ok)
{
    json value = json::parse(body, nullptr, false);
    ok = !value.is_discarded() && value.is_object();
    return value;
}

std::string stringAt(const json& object, const char* key, const std::string& fallback = {})
{
    if (!object.is_object())
        return fallback;
    const auto it = object.find(key);
    if (it == object.end() || it->is_null())
        return fallback;
    if (it->is_string())
        return it->get<std::string>();
    if (it->is_number_integer())
        return std::to_string(it->get<int64_t>());
    if (it->is_number_unsigned())
        return std::to_string(it->get<uint64_t>());
    return fallback;
}

uint64_t uintAt(const json& object, const char* key, uint64_t fallback = 0)
{
    if (!object.is_object())
        return fallback;
    const auto it = object.find(key);
    if (it == object.end() || it->is_null())
        return fallback;
    if (it->is_number_unsigned())
        return it->get<uint64_t>();
    if (it->is_number_integer()) {
        const int64_t value = it->get<int64_t>();
        return value > 0 ? static_cast<uint64_t>(value) : 0;
    }
    if (it->is_number_float()) {
        const double value = it->get<double>();
        return value > 0 ? static_cast<uint64_t>(value) : 0;
    }
    if (it->is_string()) {
        try {
            return std::stoull(it->get<std::string>());
        } catch (...) {
            return fallback;
        }
    }
    return fallback;
}

int intAt(const json& object, const char* key, int fallback = 0)
{
    if (!object.is_object())
        return fallback;
    const auto it = object.find(key);
    if (it == object.end() || it->is_null())
        return fallback;
    if (it->is_number_integer())
        return static_cast<int>(it->get<int64_t>());
    if (it->is_number_unsigned())
        return static_cast<int>(it->get<uint64_t>());
    if (it->is_number_float())
        return static_cast<int>(it->get<double>());
    if (it->is_string()) {
        try {
            return std::stoi(it->get<std::string>());
        } catch (...) {
            return fallback;
        }
    }
    return fallback;
}

bool boolAt(const json& object, const char* key, bool fallback = false)
{
    if (!object.is_object())
        return fallback;
    const auto it = object.find(key);
    if (it == object.end())
        return fallback;
    if (it->is_boolean())
        return it->get<bool>();
    if (it->is_number_integer())
        return it->get<int64_t>() != 0;
    return fallback;
}

std::string apiFailure(const json& root, const std::string& fallback)
{
    std::string message = stringAt(root, "message");
    if (message.empty() || message == "0")
        message = fallback;
    const int code = intAt(root, "code", 0);
    if (code != 0)
        return message + "（" + std::to_string(code) + "）";
    return message;
}

bool isAdItem(const json& item)
{
    if (!item.is_object())
        return true;
    if (boolAt(item, "is_ad", false))
        return true;
    if (item.contains("ad_info") && !item["ad_info"].is_null())
        return true;
    if (stringAt(item, "card_type") == "ad")
        return true;
    const std::string goto_value = stringAt(item, "goto");
    if (!goto_value.empty() && goto_value != "av")
        return true;
    return false;
}

std::string sanitizeHeaderValue(std::string value)
{
    value.erase(std::remove_if(value.begin(), value.end(), [](unsigned char ch) {
        return ch == '\r' || ch == '\n' || ch == '\0';
    }), value.end());
    return trim(std::move(value));
}

std::string md5Hex(std::string_view input)
{
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    unsigned char digest[CC_MD5_DIGEST_LENGTH] = {};
    CC_MD5(input.data(), static_cast<CC_LONG>(input.size()), digest);
#pragma clang diagnostic pop
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(32);
    for (unsigned char byte : digest) {
        out.push_back(kHex[byte >> 4]);
        out.push_back(kHex[byte & 0x0f]);
    }
    return out;
}

std::mutex g_wbi_mutex;
std::string g_wbi_key;
std::chrono::steady_clock::time_point g_wbi_fetched_at;

std::string wbiKeyFromNavBody(const std::string& body)
{
    bool ok = false;
    const json root = parseJson(body, ok);
    if (!ok)
        return {};
    const json& data = root.contains("data") ? root["data"] : json::object();
    if (!data.is_object() || !data.contains("wbi_img") || !data["wbi_img"].is_object())
        return {};
    const json& wbi = data["wbi_img"];
    return wbiMixinKeyFromUrls(stringAt(wbi, "img_url"), stringAt(wbi, "sub_url"));
}

std::string getWbiMixinKey(const std::string& cookie, bool force_refresh)
{
    std::lock_guard<std::mutex> lock(g_wbi_mutex);
    const auto now = std::chrono::steady_clock::now();
    if (!force_refresh && !g_wbi_key.empty() && now - g_wbi_fetched_at < kWbiKeyTtl)
        return g_wbi_key;

    // nav 在未登录时返回 -101，但仍带 wbi_img；这里只取签名素材。
    const HttpResponse response =
        httpGet("https://api.bilibili.com/x/web-interface/nav", commonHeaders(cookie), 10, 4);
    if (!response.error.empty() || !response.ok())
        return {};
    std::string key = wbiKeyFromNavBody(response.body);
    if (key.empty())
        return {};
    g_wbi_key = std::move(key);
    g_wbi_fetched_at = now;
    return g_wbi_key;
}

std::vector<std::pair<std::string, std::string>> rcmdParams(const RcmdRequest& request,
                                                            const FeedRoundPlan& plan)
{
    const std::string size = std::to_string(request.page_size);
    return {
        {"web_location", "1430650"},
        {"feed_version", "V8"},
        {"homepage_ver", "1"},
        {"fresh_type", std::to_string(request.fresh_type)},
        {"y_num", std::to_string(plan.columns)},
        {"last_y_num", "0"},
        {"screen", plan.screen},
        {"device", "mac"},
        {"ps", size},
        {"domestic_zh_ps", size},
        {"domestic_other_ps", size},
        {"overseas_zh_ps", size},
        {"overseas_other_ps", "15"},
        {"fresh_idx", std::to_string(request.fresh_idx)},
        {"fresh_idx_1h", std::to_string(request.fresh_idx_1h)},
        {"fetch_row", std::to_string(request.fetch_row)},
        {"brush", std::to_string(request.brush)},
        {"last_showlist", ""},
        {"last_clicklist", ""},
    };
}

struct RcmdSubResult {
    std::vector<VideoItem> items;
    std::string error;
};

RcmdSubResult fetchRcmdSubrequest(const RcmdRequest& request, const FeedRoundPlan& plan,
                                  const std::string& cookie)
{
    RcmdSubResult result;
    for (int key_attempt = 0; key_attempt < 2; ++key_attempt) {
        const std::string key = getWbiMixinKey(cookie, key_attempt > 0);
        if (key.empty()) {
            result.error = "B 站签名信息不可用，请稍后重试";
            return result;
        }
        const int64_t now_seconds = std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        const std::string query = wbiSignedQuery(rcmdParams(request, plan), key, now_seconds);
        const std::string url =
            "https://api.bilibili.com/x/web-interface/wbi/index/top/feed/rcmd?" + query;
        const HttpResponse response = httpGet(url, commonHeaders(cookie), 10, 4);
        if (!response.error.empty()) {
            result.error = "网络连接失败：" + response.error;
            return result;
        }
        if (!response.ok()) {
            result.error = "B 站接口返回 HTTP " + std::to_string(response.status);
            return result;
        }

        bool ok = false;
        const json root = parseJson(response.body, ok);
        const int code = ok ? intAt(root, "code", -1) : -1;
        if (ok && code == -403 && key_attempt == 0) {
            // 签名过期：强制刷新 mixin key 后再试一次。
            continue;
        }
        if (!ok) {
            result.error = "B 站返回了无法解析的内容";
            return result;
        }
        if (code != 0) {
            result.error = apiFailure(root, "推荐接口暂时不可用");
            return result;
        }
        FeedPage page = parseFeedResponse(FeedKind::Recommend, response.body, 64);
        result.items = std::move(page.items);
        result.error = std::move(page.error);
        return result;
    }
    result.error = "WBI 签名校验失败，请重试";
    return result;
}

std::string baseNameWithoutExtension(const std::string& url)
{
    const size_t slash = url.find_last_of('/');
    std::string name = slash == std::string::npos ? url : url.substr(slash + 1);
    const size_t dot = name.find('.');
    if (dot != std::string::npos)
        name.erase(dot);
    return name;
}

std::string popularUrl(int page)
{
    return "https://api.bilibili.com/x/web-interface/popular?ps=20&pn=" + std::to_string(page)
        + "&web_location=333.934";
}

} // namespace

std::string httpsUrl(std::string url)
{
    url = trim(std::move(url));
    if (url.rfind("//", 0) == 0)
        return "https:" + url;
    if (url.rfind("http://", 0) == 0)
        return "https://" + url.substr(7);
    return url;
}

std::string sizedImageUrl(const std::string& url, const std::string& suffix)
{
    std::string base = httpsUrl(url);
    if (base.empty())
        return {};
    const size_t slash = base.rfind('/');
    const size_t at = base.rfind('@');
    if (at != std::string::npos && (slash == std::string::npos || at > slash))
        base.erase(at);
    return base + "@" + suffix;
}

std::string cookiesFromHeaders(const std::vector<HttpHeader>& headers)
{
    std::map<std::string, std::string> jar;
    std::vector<std::string> order;
    for (const auto& header : headers) {
        if (lowerAscii(header.name) != "set-cookie")
            continue;
        std::string line = header.value;
        const size_t semicolon = line.find(';');
        if (semicolon != std::string::npos)
            line.erase(semicolon);
        const size_t equals = line.find('=');
        if (equals == std::string::npos || equals == 0)
            continue;
        const std::string name = trim(line.substr(0, equals));
        const std::string value = sanitizeHeaderValue(line.substr(equals + 1));
        if (name.empty() || value.empty())
            continue;
        if (!jar.contains(name))
            order.push_back(name);
        jar[name] = value;
    }
    std::string joined;
    for (const auto& name : order) {
        if (!joined.empty())
            joined += "; ";
        joined += name + "=" + jar[name];
    }
    return joined;
}

FeedPage parseFeedResponse(FeedKind kind, const std::string& body, size_t limit)
{
    FeedPage page;
    bool ok = false;
    const json root = parseJson(body, ok);
    if (!ok) {
        page.error = "B 站返回了无法解析的内容";
        return page;
    }

    const int code = intAt(root, "code", -1);
    if (code != 0) {
        page.error = apiFailure(root, "B 站接口暂时不可用");
        return page;
    }

    const json& data = root.contains("data") ? root["data"] : json::object();
    const char* list_key = kind == FeedKind::Recommend ? "item" : "list";
    if (!data.is_object() || !data.contains(list_key) || !data[list_key].is_array()) {
        page.error = "B 站返回的数据格式有变化";
        return page;
    }

    const json& list = data[list_key];
    page.items.reserve(std::min(limit, list.size()));
    for (const auto& item : list) {
        if (page.items.size() >= limit)
            break;
        if (isAdItem(item))
            continue;

        VideoItem video;
        video.bvid = stringAt(item, "bvid");
        if (video.bvid.empty())
            continue;
        video.title = decodeHtmlEntities(trim(stringAt(item, "title")));
        if (video.title.empty())
            video.title = "（没有标题）";
        video.cover_url = sizedImageUrl(stringAt(item, "pic"), "480w_270h_1c.jpg");
        video.duration_seconds = static_cast<int>(uintAt(item, "duration", 0));
        video.pubdate = static_cast<int64_t>(uintAt(item, "pubdate", 0));

        if (item.contains("owner") && item["owner"].is_object()) {
            const json& owner = item["owner"];
            video.author = decodeHtmlEntities(trim(stringAt(owner, "name")));
            video.author_mid = uintAt(owner, "mid", 0);
            video.author_face = httpsUrl(stringAt(owner, "face"));
        }
        if (item.contains("stat") && item["stat"].is_object()) {
            const json& stat = item["stat"];
            video.views = uintAt(stat, "view", 0);
            video.danmaku = uintAt(stat, "danmaku", 0);
        }
        if (item.contains("rcmd_reason") && item["rcmd_reason"].is_object()) {
            video.reason = decodeHtmlEntities(trim(stringAt(item["rcmd_reason"], "content")));
        }
        page.items.push_back(std::move(video));
    }

    if (page.items.empty())
        page.error = "这一轮没有可显示的视频";
    return page;
}

VideoViewInfo parseVideoViewResponse(const std::string& body)
{
    VideoViewInfo result;
    bool ok = false;
    const json root = parseJson(body, ok);
    if (!ok) {
        result.error = "视频信息解析失败";
        return result;
    }
    const int code = intAt(root, "code", -1);
    if (code != 0) {
        result.error = code == -404 ? "视频不存在或已下架" : stringAt(root, "message", "视频信息获取失败");
        return result;
    }
    const json& data = root.contains("data") && root["data"].is_object() ? root["data"] : json::object();
    result.cid = uintAt(data, "cid", 0);
    result.duration_seconds = static_cast<int64_t>(uintAt(data, "duration", 0));
    if (result.cid == 0)
        result.error = "视频信息缺少播放标识";
    return result;
}

PlaybackSource parsePlayurlResponse(const std::string& body)
{
    PlaybackSource result;
    bool ok = false;
    const json root = parseJson(body, ok);
    if (!ok) {
        result.error = "播放地址解析失败";
        return result;
    }
    const int code = intAt(root, "code", -1);
    if (code != 0) {
        const std::string message = stringAt(root, "message");
        result.error = code == -404 ? "该视频暂不可播放，可能需要登录或已下架"
            : (message.empty() ? "播放地址获取失败" : message);
        return result;
    }
    const json& data = root.contains("data") && root["data"].is_object() ? root["data"] : json::object();
    if (data.contains("durl") && data["durl"].is_array() && !data["durl"].empty()) {
        const json& first = data["durl"].front();
        result.url = httpsUrl(stringAt(first, "url"));
        result.duration_ms = uintAt(first, "length", 0);
    }
    if (result.duration_ms == 0)
        result.duration_ms = uintAt(data, "timelength", 0);
    result.quality = intAt(data, "quality", 0);
    result.format = stringAt(data, "format");
    if (result.url.empty())
        result.error = "该视频暂无可用的渐进播放流";
    return result;
}

QrCodeData parseQrGenerateResponse(const std::string& body)
{
    QrCodeData result;
    bool ok = false;
    const json root = parseJson(body, ok);
    if (!ok) {
        result.error = "登录服务返回了无法解析的内容";
        return result;
    }
    const int code = intAt(root, "code", -1);
    if (code != 0) {
        result.error = apiFailure(root, "二维码生成失败");
        return result;
    }
    const json& data = root.contains("data") ? root["data"] : json::object();
    result.url = stringAt(data, "url");
    result.key = stringAt(data, "qrcode_key");
    if (result.url.empty() || result.key.empty()) {
        result.error = "登录服务没有返回二维码";
        result.url.clear();
        result.key.clear();
    }
    return result;
}

QrPollResult parseQrPollResponse(const std::string& body, const std::vector<HttpHeader>& headers)
{
    QrPollResult result;
    bool ok = false;
    const json root = parseJson(body, ok);
    if (!ok) {
        result.message = "登录服务返回了无法解析的内容";
        return result;
    }
    if (intAt(root, "code", -1) != 0) {
        result.message = apiFailure(root, "登录状态查询失败");
        return result;
    }

    const json& data = root.contains("data") ? root["data"] : json::object();
    const int code = intAt(data, "code", -1);
    switch (code) {
    case 0: {
        const std::string cookies = cookiesFromHeaders(headers);
        if (cookies.empty()) {
            result.message = "登录成功，但没有拿到会话，请重新生成二维码";
            return result;
        }
        result.state = QrPollState::Confirmed;
        result.cookies = cookies;
        result.message = "登录成功";
        return result;
    }
    case 86101:
        result.state = QrPollState::Waiting;
        result.message = "等待扫码";
        return result;
    case 86090:
        result.state = QrPollState::Scanned;
        result.message = "已扫码，请在手机上确认";
        return result;
    case 86038:
        result.state = QrPollState::Expired;
        result.message = "二维码已过期";
        return result;
    default:
        result.message = stringAt(data, "message");
        if (result.message.empty())
            result.message = "登录状态异常（" + std::to_string(code) + "）";
        return result;
    }
}

NavResult parseNavResponse(const std::string& body)
{
    NavResult result;
    bool ok = false;
    const json root = parseJson(body, ok);
    if (!ok) {
        result.state = NavState::Error;
        result.message = "账号服务返回了无法解析的内容";
        return result;
    }

    const int code = intAt(root, "code", -1);
    const json& data = root.contains("data") ? root["data"] : json::object();
    if ((code == -101 || code == 0) && data.is_object() && !boolAt(data, "isLogin", false)) {
        result.state = NavState::NotLoggedIn;
        result.message = "登录状态已失效";
        return result;
    }
    if (code != 0) {
        result.state = NavState::Error;
        result.message = apiFailure(root, "读取账号失败");
        return result;
    }

    UserProfile profile;
    profile.mid = uintAt(data, "mid", 0);
    profile.uname = stringAt(data, "uname");
    profile.face_url = httpsUrl(stringAt(data, "face"));
    if (data.contains("level_info") && data["level_info"].is_object())
        profile.level = static_cast<int>(uintAt(data["level_info"], "current_level", 0));
    if (!profile.valid()) {
        result.state = NavState::Error;
        result.message = "账号信息不完整";
        return result;
    }
    result.state = NavState::LoggedIn;
    result.profile = std::move(profile);
    return result;
}

std::string messageFromErrorBody(const std::string& body, const std::string& fallback)
{
    bool ok = false;
    const json root = parseJson(body, ok);
    if (!ok)
        return fallback;
    std::string message = stringAt(root, "message");
    if (message.empty() || message == "0")
        message = fallback;
    const int code = intAt(root, "code", 0);
    if (code != 0)
        message += "（" + std::to_string(code) + "）";
    return message;
}

RecommendCursor makeRecommendCursor(int64_t now_seconds)
{
    RecommendCursor cursor;
    cursor.hour_started = now_seconds;
    return cursor;
}

FeedRoundPlan planRecommendRound(RecommendCursor& cursor, bool refresh_first, int columns,
                                 const std::string& screen, int64_t now_seconds, int attempts)
{
    FeedRoundPlan plan;
    plan.kind = FeedKind::Recommend;
    plan.columns = std::clamp(columns, 1, 12);
    plan.screen = screen;
    attempts = std::max(1, attempts);
    plan.recommend_attempts.reserve(static_cast<size_t>(attempts));

    if (now_seconds - cursor.hour_started > 3600) {
        cursor.hourly_index = 0;
        cursor.hour_started = now_seconds;
    }

    for (int attempt = 0; attempt < attempts; ++attempt) {
        std::array<RcmdRequest, 2> specs;
        for (size_t sub = 0; sub < specs.size(); ++sub) {
            // 第一段：首轮/换一批走 refresh（仅首次尝试）；第二段始终是 scroll 续页。
            int fresh_type = 4;
            if (sub == 0) {
                if (!cursor.initialized)
                    fresh_type = 0;
                else if (refresh_first && attempt == 0)
                    fresh_type = 5;
            }
            if (!cursor.initialized || fresh_type == 5)
                cursor.row = -2;
            ++cursor.index;
            ++cursor.hourly_index;
            cursor.row += 3;
            const int brush = fresh_type == 5 ? ++cursor.refresh_brush : ++cursor.scroll_brush;
            specs[sub] = RcmdRequest{
                .fresh_type = fresh_type,
                .page_size = fresh_type == 4 ? 12 : 10,
                .fresh_idx = cursor.index,
                .fresh_idx_1h = cursor.hourly_index,
                .fetch_row = cursor.row,
                .brush = brush,
            };
            cursor.initialized = true;
        }
        plan.recommend_attempts.push_back(specs);
    }
    return plan;
}

FeedRoundPlan planPopularRound(int& next_page)
{
    if (next_page < 1)
        next_page = 1;
    FeedRoundPlan plan;
    plan.kind = FeedKind::Popular;
    plan.popular_page = next_page++;
    return plan;
}

std::string percentEncode(std::string_view value)
{
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(value.size() * 3);
    for (unsigned char ch : value) {
        const bool unreserved = (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z')
            || (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' || ch == '.' || ch == '~';
        if (unreserved) {
            out.push_back(static_cast<char>(ch));
        } else {
            out.push_back('%');
            out.push_back(kHex[ch >> 4]);
            out.push_back(kHex[ch & 0x0f]);
        }
    }
    return out;
}

std::string wbiMixinKeyFromUrls(const std::string& img_url, const std::string& sub_url)
{
    const std::string raw = baseNameWithoutExtension(img_url) + baseNameWithoutExtension(sub_url);
    if (raw.size() < 64)
        return {};
    std::string key;
    key.reserve(32);
    for (int index : kMixinKeyEncTab) {
        if (index >= 0 && static_cast<size_t>(index) < raw.size())
            key.push_back(raw[static_cast<size_t>(index)]);
    }
    key.resize(32);
    return key;
}

std::string wbiSignedQuery(const std::vector<std::pair<std::string, std::string>>& params,
                           const std::string& mixin_key, int64_t timestamp_seconds)
{
    std::map<std::string, std::string> all;
    for (const auto& [name, value] : params)
        all[name] = value;
    all["wts"] = std::to_string(timestamp_seconds);

    std::string query;
    for (const auto& [name, value] : all) {
        std::string filtered;
        filtered.reserve(value.size());
        for (char ch : value) {
            if (ch != '!' && ch != '\'' && ch != '(' && ch != ')' && ch != '*')
                filtered.push_back(ch);
        }
        if (!query.empty())
            query += '&';
        query += percentEncode(name) + "=" + percentEncode(filtered);
    }
    return query + "&w_rid=" + md5Hex(query + mixin_key);
}

FeedRound fetchFeedRound(const FeedRoundPlan& plan, const std::string& cookie, int attempts)
{
    FeedRound result;
    attempts = std::max(1, attempts);

    if (plan.kind == FeedKind::Popular) {
        for (int attempt = 0; attempt < attempts; ++attempt) {
            const HttpResponse response = httpGet(popularUrl(plan.popular_page), commonHeaders(cookie), 10, 4);
            if (!response.error.empty()) {
                result.error = "网络连接失败：" + response.error;
            } else if (!response.ok()) {
                result.error = "B 站接口返回 HTTP " + std::to_string(response.status);
            } else {
                bool ok = false;
                const json root = parseJson(response.body, ok);
                FeedPage page = parseFeedResponse(FeedKind::Popular, response.body, 64);
                if (ok && page.error.empty()) {
                    result.items = std::move(page.items);
                    result.no_more = boolAt(root.contains("data") ? root["data"] : json::object(), "no_more", false);
                    result.error.clear();
                    return result;
                }
                result.error = page.error.empty() ? "热门接口返回了异常内容" : std::move(page.error);
            }
            if (attempt + 1 < attempts)
                std::this_thread::sleep_for(std::chrono::milliseconds(800 * (attempt + 1)));
        }
        return result;
    }

    const int available = static_cast<int>(plan.recommend_attempts.size());
    const int total_attempts = std::min(attempts, available);
    for (int attempt = 0; attempt < total_attempts; ++attempt) {
        std::vector<VideoItem> combined;
        std::string error;
        for (const RcmdRequest& request : plan.recommend_attempts[static_cast<size_t>(attempt)]) {
            RcmdSubResult part = fetchRcmdSubrequest(request, plan, cookie);
            if (!part.error.empty()) {
                error = std::move(part.error);
                break;
            }
            combined.insert(combined.end(), std::make_move_iterator(part.items.begin()),
                            std::make_move_iterator(part.items.end()));
        }
        if (error.empty() && !combined.empty()) {
            result.items = std::move(combined);
            result.error.clear();
            return result;
        }
        if (error.empty())
            error = "这一轮没有可显示的视频";
        result.error = std::move(error);
        if (attempt + 1 < total_attempts)
            std::this_thread::sleep_for(std::chrono::milliseconds(800 * (attempt + 1)));
    }
    return result;
}

PlaybackSource fetchPlaybackSource(const std::string& bvid, const std::string& cookie)
{
    if (bvid.empty()) {
        PlaybackSource result;
        result.error = "视频标识为空";
        return result;
    }
    const HttpResponse view_response = httpGet(
        "https://api.bilibili.com/x/web-interface/view?bvid=" + percentEncode(bvid),
        commonHeaders(cookie), 10, 4);
    if (!view_response.ok()) {
        PlaybackSource result;
        result.error = view_response.error.empty() ? "视频信息获取失败" : view_response.error;
        return result;
    }
    const VideoViewInfo view = parseVideoViewResponse(view_response.body);
    if (!view.error.empty()) {
        PlaybackSource result;
        result.error = view.error;
        return result;
    }
    const std::string url = "https://api.bilibili.com/x/player/playurl?bvid=" + percentEncode(bvid)
        + "&cid=" + std::to_string(view.cid) + "&qn=80&fnver=0&fnval=1&fourk=1";
    const HttpResponse play_response = httpGet(url, commonHeaders(cookie), 12, 5);
    if (!play_response.ok()) {
        PlaybackSource result;
        result.error = play_response.error.empty() ? "播放地址获取失败" : play_response.error;
        return result;
    }
    return parsePlayurlResponse(play_response.body);
}

QrCodeData generateQrCode()
{
    const std::string url =
        "https://passport.bilibili.com/x/passport-login/web/qrcode/generate?source=main-fe-header";
    const HttpResponse response = httpGet(url, commonHeaders());
    if (!response.error.empty()) {
        QrCodeData result;
        result.error = "网络连接失败：" + response.error;
        return result;
    }
    if (!response.ok()) {
        QrCodeData result;
        result.error = "登录服务返回 HTTP " + std::to_string(response.status);
        return result;
    }
    return parseQrGenerateResponse(response.body);
}

QrPollResult pollQrCode(const std::string& key)
{
    QrPollResult result;
    if (key.empty()) {
        result.message = "二维码尚未准备好";
        return result;
    }
    const std::string url =
        "https://passport.bilibili.com/x/passport-login/web/qrcode/poll?qrcode_key=" + key
        + "&source=main-fe-header";
    const HttpResponse response = httpGet(url, commonHeaders());
    if (!response.error.empty()) {
        result.message = "网络连接失败：" + response.error;
        return result;
    }
    if (!response.ok()) {
        result.message = "登录服务返回 HTTP " + std::to_string(response.status);
        return result;
    }
    return parseQrPollResponse(response.body, response.headers);
}

NavResult fetchNav(const std::string& cookie)
{
    NavResult result;
    const HttpResponse response =
        httpGet("https://api.bilibili.com/x/web-interface/nav", commonHeaders(cookie));
    if (!response.error.empty()) {
        result.state = NavState::Error;
        result.message = "网络连接失败：" + response.error;
        return result;
    }
    if (!response.ok()) {
        result.state = NavState::Error;
        result.message = "账号服务返回 HTTP " + std::to_string(response.status);
        return result;
    }
    return parseNavResponse(response.body);
}
