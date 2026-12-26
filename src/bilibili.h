#pragma once

#include "batch_feed.h"
#include "http.h"
#include "model.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

enum class FeedKind {
    Recommend,
    Popular,
};

struct FeedPage {
    std::vector<VideoItem> items;
    std::string error;
};

struct VideoViewInfo {
    uint64_t cid = 0;
    int64_t duration_seconds = 0;
    std::string error;
};

struct PlaybackSource {
    std::string url;
    uint64_t duration_ms = 0;
    int quality = 0;
    std::string format;
    std::string error;
};

struct QrCodeData {
    std::string url;
    std::string key;
    std::string error;
};

enum class QrPollState {
    Waiting,
    Scanned,
    Confirmed,
    Expired,
    Error,
};

struct QrPollResult {
    QrPollState state = QrPollState::Error;
    std::string cookies;
    std::string message;
};

enum class NavState {
    LoggedIn,
    NotLoggedIn,
    Error,
};

struct NavResult {
    NavState state = NavState::Error;
    UserProfile profile;
    std::string message;
};

// 推荐流的一次子请求参数（一轮推荐由两次子请求拼接）。
struct RcmdRequest {
    int fresh_type = 0;
    int page_size = 10;
    int fresh_idx = 0;
    int fresh_idx_1h = 0;
    int fetch_row = 1;
    int brush = 1;
};

struct RecommendCursor {
    int index = -1;
    int hourly_index = -1;
    int row = -2;
    int scroll_brush = -1;
    int refresh_brush = -1;
    bool initialized = false;
    int64_t hour_started = 0;
};

// 一个“轮”的抓取计划。推荐流会预先规划重试参数：每次重试都推进游标，
// 与单次交互中“首轮走 refresh，重试走 scroll”的协议保持一致。
struct FeedRoundPlan {
    FeedKind kind = FeedKind::Recommend;
    int columns = static_cast<int>(kBatchColumns);
    std::string screen = "1440-900";
    std::vector<std::array<RcmdRequest, 2>> recommend_attempts;
    int popular_page = 1;
};

struct FeedRound {
    std::vector<VideoItem> items;
    std::string error;
    bool no_more = false;
};

// --- 纯解析 / 计划函数（供网络层和测试共用） ---

std::string httpsUrl(std::string url);
std::string sizedImageUrl(const std::string& url, const std::string& suffix);
std::string cookiesFromHeaders(const std::vector<HttpHeader>& headers);

FeedPage parseFeedResponse(FeedKind kind, const std::string& body, size_t limit = 64);
VideoViewInfo parseVideoViewResponse(const std::string& body);
PlaybackSource parsePlayurlResponse(const std::string& body);
QrCodeData parseQrGenerateResponse(const std::string& body);
QrPollResult parseQrPollResponse(const std::string& body, const std::vector<HttpHeader>& headers);
NavResult parseNavResponse(const std::string& body);
std::string messageFromErrorBody(const std::string& body, const std::string& fallback);

RecommendCursor makeRecommendCursor(int64_t now_seconds);
FeedRoundPlan planRecommendRound(RecommendCursor& cursor, bool refresh_first, int columns,
                                 const std::string& screen, int64_t now_seconds, int attempts = 3);
FeedRoundPlan planPopularRound(int& next_page);
std::string wbiMixinKeyFromUrls(const std::string& img_url, const std::string& sub_url);
std::string wbiSignedQuery(const std::vector<std::pair<std::string, std::string>>& params,
                           const std::string& mixin_key, int64_t timestamp_seconds);
std::string percentEncode(std::string_view value);

// --- 同步网络调用（只在工作线程使用） ---

// 拉取“一轮”：推荐流为两次 WBI 子请求的拼接；热门为接口的一页。条数完全由接口决定。
FeedRound fetchFeedRound(const FeedRoundPlan& plan, const std::string& cookie, int attempts = 3);
PlaybackSource fetchPlaybackSource(const std::string& bvid, const std::string& cookie);
QrCodeData generateQrCode();
QrPollResult pollQrCode(const std::string& key);
NavResult fetchNav(const std::string& cookie);
