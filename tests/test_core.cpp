#include "appearance_prefs.h"
#include "accessibility.h"
#include "batch_feed.h"
#include "bilibili.h"
#include "font_catalog.h"
#include "font_metrics.h"
#include "font_prefs.h"
#include "format.h"
#include "storage.h"
#include "tooltip_logic.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::cerr << "  FAIL " << __FILE__ << ":" << __LINE__ << "  " << #condition << "\n"; \
            ++g_failures;                                                                          \
        }                                                                                          \
    } while (false)

std::vector<VideoItem> makeItems(int round, size_t count = 8)
{
    std::vector<VideoItem> items;
    for (size_t i = 0; i < count; ++i) {
        VideoItem v;
        v.bvid = "BV" + std::to_string(round) + "_" + std::to_string(i);
        v.title = "title";
        items.push_back(std::move(v));
    }
    return items;
}

void testFormat()
{
    CHECK(formatCount(0) == "0");
    CHECK(formatCount(9999) == "9999");
    CHECK(formatCount(10000) == "1万");
    CHECK(formatCount(12345) == "1.2万");
    CHECK(formatCount(100000000) == "1亿");
    CHECK(formatDuration(0) == "00:00");
    CHECK(formatDuration(65) == "01:05");
    CHECK(formatDuration(3661) == "1:01:01");
    CHECK(trim("  a b \r\n") == "a b");
    CHECK(lowerAscii("Set-Cookie") == "set-cookie");
    CHECK(decodeHtmlEntities("A &amp; B &lt;3") == "A & B <3");
    CHECK(formatDateLabel(1798156800).find("12月25日") != std::string::npos);
}

void testBatchInitialAndPrefetch()
{
    BatchFeed feed;
    CHECK(feed.empty());
    CHECK(feed.batchCount() == 0);
    CHECK(feed.requestInitial());
    CHECK(feed.pending() == FetchPurpose::InitialRound);
    CHECK(!feed.requestInitial());

    // 一轮 22 条由接口决定；每批只切 8 条（4 列 × 2 行），尾巴留在队列里。
    CHECK(feed.onRoundArrived(makeItems(1, 22), FetchPurpose::InitialRound));
    CHECK(feed.itemCount() == 22);
    CHECK(feed.batchCount() == 3);
    CHECK(feed.currentIndex() == 0);
    CHECK(feed.currentItemCount() == 8);
    CHECK(feed.itemInCurrentBatch(0)->bvid == "BV1_0");
    CHECK(feed.itemInCurrentBatch(7)->bvid == "BV1_7");
    CHECK(feed.itemInCurrentBatch(8) == nullptr);
    CHECK(feed.roundSize() == 22);
    CHECK(feed.aheadCount() == 14);

    // 前方只剩 14 条 < 一轮 22 条：水位按整轮计算，立刻预载下一轮。
    CHECK(!feed.nextRoundReady());
    CHECK(feed.maybePrefetchNextRound() == FetchPurpose::PrefetchNextRound);
    CHECK(feed.isPrefetching());
    CHECK(!feed.isBusy()); // 预载不阻塞窗口导航
    CHECK(feed.pressNext() == NextDecision::MovedBuffered); // 有缓存的下批可立即翻
    CHECK(feed.currentIndex() == 1);
    CHECK(feed.aheadCount() == 6); // 相对当前批，下一轮还没落地

    // 预载的一轮落地（22 条）只扩充队列，不改变当前窗口。
    CHECK(feed.onRoundArrived(makeItems(2, 22), FetchPurpose::PrefetchNextRound));
    CHECK(feed.itemCount() == 44);
    CHECK(feed.batchCount() == 6);
    CHECK(feed.currentIndex() == 1);
    CHECK(feed.currentItemCount() == 8);
    CHECK(feed.aheadCount() == 28); // 44 - (8 + 8)
    CHECK(feed.nextRoundReady());   // 28 >= 22
    CHECK(feed.maybePrefetchNextRound() == FetchPurpose::None);
}

void testRefreshWaitsForPrefetch()
{
    BatchFeed feed;
    feed.requestInitial();
    feed.onRoundArrived(makeItems(1, 22), FetchPurpose::InitialRound);
    CHECK(feed.maybePrefetchNextRound() == FetchPurpose::PrefetchNextRound);

    // 预载在飞时点“换一批”：进入排队，不取消预载，也不复用它当结果。
    CHECK(feed.pressRefresh() == RefreshDecision::WaitingPending);
    CHECK(feed.queuedAction() == QueuedAction::Refresh);
    CHECK(feed.pending() == FetchPurpose::PrefetchNextRound);
    CHECK(feed.isBusy());
    CHECK(feed.pressRefresh() == RefreshDecision::Ignored);
    CHECK(feed.pressNext() == NextDecision::Ignored);
    CHECK(!feed.pressPrev());

    // 预载落地：只入队，不切窗；pending 随即变成真正的新一轮“换一批”。
    CHECK(feed.onRoundArrived(makeItems(2, 22), FetchPurpose::PrefetchNextRound));
    CHECK(feed.queuedAction() == QueuedAction::None);
    CHECK(feed.pending() == FetchPurpose::AppendNewBatch);
    CHECK(feed.currentIndex() == 0);
    CHECK(feed.itemCount() == 44);

    // 新的一轮落地：在旧队列末尾追加，并落到包含第一批新内容的那一批。
    // 旧队列 44 条，新内容从下标 44 开始，44 / 8 向下取整 = 第 5 批（下标从 0 起）。
    CHECK(feed.onRoundArrived(makeItems(3, 22), FetchPurpose::AppendNewBatch));
    CHECK(feed.itemCount() == 66);
    CHECK(feed.batchCount() == 9);
    CHECK(feed.currentIndex() == 5);
    CHECK(feed.currentItemCount() == 8);
    const VideoItem* first = feed.itemInCurrentBatch(0);
    CHECK(first != nullptr && first->bvid == "BV2_18"); // 旧第 2 轮的尾巴
    CHECK(feed.itemInCurrentBatch(3)->bvid == "BV2_21");
    CHECK(feed.itemInCurrentBatch(4)->bvid == "BV3_0"); // 新内容从这里开始
    CHECK(feed.aheadCount() == 18);
    CHECK(!feed.nextRoundReady());
    CHECK(feed.maybePrefetchNextRound() == FetchPurpose::PrefetchNextRound);

    // 没有在飞预载时，“换一批”直接启动新一轮。
    BatchFeed idle;
    idle.requestInitial();
    idle.onRoundArrived(makeItems(1, 8), FetchPurpose::InitialRound);
    CHECK(idle.roundSize() == 8);
    CHECK(idle.pressRefresh() == RefreshDecision::StartRefresh);
    CHECK(idle.pending() == FetchPurpose::AppendNewBatch);
}

void testNextAtTail()
{
    BatchFeed feed;
    feed.requestInitial();
    feed.onRoundArrived(makeItems(1, 22), FetchPurpose::InitialRound);
    CHECK(feed.pressNext() == NextDecision::MovedBuffered);
    CHECK(feed.pressNext() == NextDecision::MovedBuffered);
    CHECK(feed.currentIndex() == 2);
    CHECK(feed.currentItemCount() == 6); // 最后一批只有接口给的尾巴 6 条

    // 末尾按“下一批”：按需追加一轮；新内容先补齐当前未满的一批。
    CHECK(feed.pressNext() == NextDecision::StartExplicit);
    CHECK(feed.pending() == FetchPurpose::AppendNextBatch);
    CHECK(feed.onRoundArrived(makeItems(2, 22), FetchPurpose::AppendNextBatch));
    CHECK(feed.currentIndex() == 2);
    CHECK(feed.currentItemCount() == 8);
    CHECK(feed.itemInCurrentBatch(5)->bvid == "BV1_21");
    CHECK(feed.itemInCurrentBatch(6)->bvid == "BV2_0");
    CHECK(feed.itemInCurrentBatch(7)->bvid == "BV2_1");
    CHECK(feed.pressNext() == NextDecision::MovedBuffered);
    CHECK(feed.currentIndex() == 3);
}

void testNextWaitsForTailPrefetch()
{
    // 接口第一轮只给 6 条（不足一批）。预载在飞时按“下一批”：
    // 预载若只补齐当前批而没有开出下一批，就继续显式拉一轮。
    BatchFeed feed;
    feed.requestInitial();
    CHECK(feed.onRoundArrived(makeItems(1, 6), FetchPurpose::InitialRound));
    CHECK(feed.batchCount() == 1);
    CHECK(feed.roundSize() == 6);
    CHECK(feed.aheadCount() == 0);
    CHECK(feed.maybePrefetchNextRound() == FetchPurpose::PrefetchNextRound);
    CHECK(feed.pressNext() == NextDecision::WaitingPending);
    CHECK(feed.queuedAction() == QueuedAction::Next);

    CHECK(feed.onRoundArrived(makeItems(2, 2), FetchPurpose::PrefetchNextRound));
    CHECK(feed.itemCount() == 8);
    CHECK(feed.batchCount() == 1);
    CHECK(feed.currentIndex() == 0);
    CHECK(feed.currentItemCount() == 8);
    CHECK(feed.roundSize() == 6);
    CHECK(feed.aheadCount() == 0);
    // 没有缓存下一批，状态机已经把后续请求准备好。
    CHECK(feed.pending() == FetchPurpose::AppendNextBatch);
    CHECK(!feed.hasBufferedNext());

    CHECK(feed.onRoundArrived(makeItems(3, 6), FetchPurpose::AppendNextBatch));
    CHECK(feed.itemCount() == 14);
    CHECK(feed.batchCount() == 2);
    CHECK(feed.currentIndex() == 1); // 前 8 条刚好占满第 1 批，新内容落到第 2 批

    // 预载落地后开出了下一批，直接翻过去，不额外发请求。
    BatchFeed ready;
    ready.requestInitial();
    ready.onRoundArrived(makeItems(1, 8), FetchPurpose::InitialRound);
    CHECK(ready.maybePrefetchNextRound() == FetchPurpose::PrefetchNextRound);
    CHECK(ready.pressNext() == NextDecision::WaitingPending);
    CHECK(ready.queuedAction() == QueuedAction::Next);
    CHECK(ready.onRoundArrived(makeItems(2, 8), FetchPurpose::PrefetchNextRound));
    CHECK(ready.pending() == FetchPurpose::None);
    CHECK(ready.currentIndex() == 1);
    CHECK(ready.itemCount() == 16);
}

void testPrefetchKeepsWatermark()
{
    BatchFeed feed;
    feed.requestInitial();
    feed.onRoundArrived(makeItems(1, 8), FetchPurpose::InitialRound);
    CHECK(feed.roundSize() == 8);
    CHECK(feed.maybePrefetchNextRound() == FetchPurpose::PrefetchNextRound);

    // 预载只回来 5 条：还不够一轮的水位，需要继续预载下一轮。
    CHECK(feed.onRoundArrived(makeItems(2, 5), FetchPurpose::PrefetchNextRound));
    CHECK(feed.itemCount() == 13);
    CHECK(feed.roundSize() == 8); // 水位取历轮最大值
    CHECK(feed.aheadCount() == 5);
    CHECK(!feed.nextRoundReady());
    CHECK(feed.maybePrefetchNextRound() == FetchPurpose::PrefetchNextRound);

    // 再回来 12 条：水位升到 12，前方 17 条 >= 12，预载完成。
    CHECK(feed.onRoundArrived(makeItems(3, 12), FetchPurpose::PrefetchNextRound));
    CHECK(feed.itemCount() == 25);
    CHECK(feed.roundSize() == 12);
    CHECK(feed.aheadCount() == 17);
    CHECK(feed.nextRoundReady());
    CHECK(feed.maybePrefetchNextRound() == FetchPurpose::None);
}

void testPrefetchFailureQueuesExplicitWork()
{
    BatchFeed feed;
    feed.requestInitial();
    feed.onRoundArrived(makeItems(1, 8), FetchPurpose::InitialRound);
    CHECK(feed.maybePrefetchNextRound() == FetchPurpose::PrefetchNextRound);
    CHECK(feed.pressRefresh() == RefreshDecision::WaitingPending);
    feed.onFetchFailed(FetchPurpose::PrefetchNextRound);
    CHECK(feed.queuedAction() == QueuedAction::None);
    CHECK(feed.pending() == FetchPurpose::AppendNewBatch);
    CHECK(feed.itemCount() == 8);

    BatchFeed next;
    next.requestInitial();
    next.onRoundArrived(makeItems(1, 8), FetchPurpose::InitialRound);
    CHECK(next.maybePrefetchNextRound() == FetchPurpose::PrefetchNextRound);
    CHECK(next.pressNext() == NextDecision::WaitingPending);
    next.onFetchFailed(FetchPurpose::PrefetchNextRound);
    CHECK(next.queuedAction() == QueuedAction::None);
    CHECK(next.pending() == FetchPurpose::AppendNextBatch);

    // 显式请求失败：保留当前窗口，可再次发起。
    next.onFetchFailed(FetchPurpose::AppendNextBatch);
    CHECK(next.pending() == FetchPurpose::None);
    CHECK(next.itemCount() == 8);
    CHECK(next.currentIndex() == 0);
    CHECK(next.pressNext() == NextDecision::StartExplicit);
}

void testDuplicatesAndHistoryWindow()
{
    BatchFeed feed;
    feed.requestInitial();
    feed.onRoundArrived(makeItems(1, 10), FetchPurpose::InitialRound);
    CHECK(feed.batchCount() == 2);
    CHECK(feed.roundSize() == 10);

    // 整轮重复：不追加、不切窗、pending 清空；只有显式导航/换一批或成功落地后才再次预载。
    CHECK(feed.maybePrefetchNextRound() == FetchPurpose::PrefetchNextRound);
    CHECK(!feed.onRoundArrived(makeItems(1, 10), FetchPurpose::PrefetchNextRound));
    CHECK(feed.itemCount() == 10);
    CHECK(feed.batchCount() == 2);
    CHECK(feed.currentIndex() == 0);
    CHECK(feed.pending() == FetchPurpose::None);

    // 一轮里混入已见内容的，只追加新的部分，水位按实际新增数更新。
    std::vector<VideoItem> mixed = makeItems(2, 4);
    mixed.push_back(makeItems(1, 1).front());
    mixed.push_back(mixed.front()); // 轮内重复
    CHECK(feed.pressRefresh() == RefreshDecision::StartRefresh);
    CHECK(feed.onRoundArrived(mixed, FetchPurpose::AppendNewBatch));
    CHECK(feed.itemCount() == 14);
    CHECK(feed.batchCount() == 2);
    CHECK(feed.currentIndex() == 1); // 新内容从下标 10 开始，10 / 8 向下取整 = 1
    CHECK(feed.currentItemCount() == 6);
    CHECK(feed.roundSize() == 10);
    CHECK(feed.aheadCount() == 0);

    // 队列上限：裁剪队头后，落点仍指向第一批新内容。
    BatchFeed capped(8, 20);
    capped.requestInitial();
    capped.onRoundArrived(makeItems(1, 12), FetchPurpose::InitialRound); // 12
    CHECK(capped.pressNext() == NextDecision::MovedBuffered);
    CHECK(capped.currentIndex() == 1);
    CHECK(capped.pressRefresh() == RefreshDecision::StartRefresh);
    CHECK(capped.onRoundArrived(makeItems(2, 12), FetchPurpose::AppendNewBatch));
    CHECK(capped.itemCount() == 20); // 24 - 4
    CHECK(capped.batchCount() == 3);
    CHECK(capped.currentIndex() == 1); // base = 12 - 4 = 8 → 批 1
    CHECK(capped.currentItemCount() == 8);
    CHECK(capped.items()[0].bvid == "BV1_4");  // 队头被裁掉 4 条
    CHECK(capped.items()[8].bvid == "BV2_0"); // 新内容从窗口开头开始

    // 显式追加的一轮全是旧内容时，允许同目的再试一次；首轮失败后也能重新请求。
    BatchFeed retry;
    retry.requestInitial();
    retry.onRoundArrived(makeItems(1, 8), FetchPurpose::InitialRound);
    CHECK(retry.pressRefresh() == RefreshDecision::StartRefresh);
    CHECK(!retry.onRoundArrived(makeItems(1, 8), FetchPurpose::AppendNewBatch));
    CHECK(retry.pending() == FetchPurpose::None);
    CHECK(retry.retryAfterNoNewContent(FetchPurpose::AppendNewBatch));
    CHECK(retry.pending() == FetchPurpose::AppendNewBatch);
    retry.onFetchFailed(FetchPurpose::AppendNewBatch);
    CHECK(retry.pending() == FetchPurpose::None);
    CHECK(retry.itemCount() == 8);
    CHECK(!retry.retryAfterNoNewContent(FetchPurpose::PrefetchNextRound));

    BatchFeed first_failed;
    CHECK(first_failed.requestInitial());
    first_failed.onFetchFailed(FetchPurpose::InitialRound);
    CHECK(first_failed.empty());
    CHECK(first_failed.pending() == FetchPurpose::None);
    CHECK(first_failed.requestInitial());
}

void testWbiAndRoundPlans()
{
    const std::string key = wbiMixinKeyFromUrls(
        "https://i0.hdslb.com/bfs/wbi/7cd084941338484aae1ad9425b84077c.png",
        "https://i0.hdslb.com/bfs/wbi/4932caff0ff746eab6f01bf08b70ac45.png");
    CHECK(key == "ea1db124af3c7062474693fa704f4ff8");
    CHECK(percentEncode("a b!'()*~-_.") == "a%20b%21%27%28%29%2A~-_.");
    const std::string signed_query = wbiSignedQuery(
        {{"foo", "114"}, {"bar", "514"}, {"zab", "1919810"}}, key, 1702204169);
    CHECK(signed_query == "bar=514&foo=114&wts=1702204169&zab=1919810&w_rid=8f6f2b5b3d485fe1886cec6a0be8c5d4");

    RecommendCursor cursor = makeRecommendCursor(1000);
    // 一轮推荐 = 两次子请求；重试会推进游标，首次尝试走 refresh，其后走 scroll。
    const FeedRoundPlan plan = planRecommendRound(cursor, true, 4, "1440-900", 1000, 3);
    CHECK(plan.kind == FeedKind::Recommend);
    CHECK(plan.recommend_attempts.size() == 3);
    const RcmdRequest& first = plan.recommend_attempts[0][0];
    CHECK(first.fresh_type == 0);
    CHECK(first.page_size == 10);
    CHECK(first.fresh_idx == 0);
    CHECK(first.fresh_idx_1h == 0);
    CHECK(first.fetch_row == 1);
    CHECK(first.brush == 0);
    const RcmdRequest& second = plan.recommend_attempts[0][1];
    CHECK(second.fresh_type == 4);
    CHECK(second.page_size == 12);
    CHECK(second.fresh_idx == 1);
    CHECK(second.fetch_row == 4);
    CHECK(second.brush == 1);
    const RcmdRequest& retry_first = plan.recommend_attempts[1][0];
    CHECK(retry_first.fresh_type == 4);
    CHECK(retry_first.page_size == 12);
    CHECK(retry_first.fresh_idx == 2);
    CHECK(retry_first.fetch_row == 7);
    CHECK(retry_first.brush == 2);

    // 之后点“换一批”：首次子请求走 refresh（新 brush，row 从 1 开始），重试走 scroll。
    const FeedRoundPlan refresh = planRecommendRound(cursor, true, 4, "1440-900", 1060, 3);
    const RcmdRequest& refresh_first = refresh.recommend_attempts[0][0];
    CHECK(refresh_first.fresh_type == 5);
    CHECK(refresh_first.page_size == 10);
    CHECK(refresh_first.fresh_idx == 6);
    CHECK(refresh_first.fresh_idx_1h == 6);
    CHECK(refresh_first.fetch_row == 1);
    CHECK(refresh_first.brush == 0);
    const RcmdRequest& refresh_second = refresh.recommend_attempts[0][1];
    CHECK(refresh_second.fresh_type == 4);
    CHECK(refresh_second.fresh_idx == 7);
    CHECK(refresh_second.fetch_row == 4);
    CHECK(refresh_second.brush == 6);
    const RcmdRequest& refresh_retry = refresh.recommend_attempts[1][0];
    CHECK(refresh_retry.fresh_type == 4);
    CHECK(refresh_retry.page_size == 12);
    CHECK(refresh_retry.fresh_idx == 8);
    CHECK(refresh_retry.fetch_row == 7);
    CHECK(refresh_retry.brush == 7);

    // 预载/末尾追加：全部走 scroll。
    const FeedRoundPlan prefetch = planRecommendRound(cursor, false, 4, "1440-900", 1100, 1);
    CHECK(prefetch.recommend_attempts[0][0].fresh_type == 4);
    CHECK(prefetch.recommend_attempts[0][0].fresh_idx == 12);

    // 跨小时后 fresh_idx_1h 重新计数。
    RecommendCursor hourly = makeRecommendCursor(1000);
    const FeedRoundPlan first_hour = planRecommendRound(hourly, false, 4, "1440-900", 1000, 1);
    CHECK(first_hour.recommend_attempts[0][0].fresh_idx_1h == 0);
    const FeedRoundPlan next_hour = planRecommendRound(hourly, false, 4, "1440-900", 4700, 1);
    CHECK(next_hour.recommend_attempts[0][0].fresh_idx_1h == 1); // reset to 0, then increment for each subrequest

    int page = 1;
    const FeedRoundPlan popular_first = planPopularRound(page);
    CHECK(popular_first.kind == FeedKind::Popular);
    CHECK(popular_first.popular_page == 1);
    CHECK(page == 2);
}

const char* kRcmdJson = R"JSON({
  "code": 0, "message": "0",
  "data": { "item": [
    {"id": 1, "bvid": "BV1xx", "goto": "av", "title": "A &amp; B", "pic": "http://i0.hdslb.com/bfs/archive/a.jpg",
     "duration": 65, "pubdate": 1700000000, "owner": {"mid": 7, "name": "UP主", "face": "http://i0.hdslb.com/bfs/face/a.jpg"},
     "stat": {"view": 12345, "danmaku": 67}, "rcmd_reason": {"content": "百万播放"}},
    {"id": 2, "bvid": "", "goto": "ad", "title": "广告", "pic": "x"},
    {"id": 3, "bvid": "BV1live", "goto": "live", "title": "直播", "pic": "x"},
    {"id": 4, "bvid": "BV1yy", "goto": "av", "title": "第二条", "pic": "//i1.hdslb.com/bfs/archive/b.png@100w",
     "duration": 3600, "owner": {"name": "作者二"}, "stat": {"view": 100000000, "danmaku": 5}}
  ]}
})JSON";

const char* kPopularJson = R"JSON({
  "code": 0, "message": "0",
  "data": { "list": [
    {"bvid": "BVpop", "title": "热门视频", "pic": "http://i0.hdslb.com/bfs/archive/p.jpg", "duration": 12,
     "owner": {"mid": 1, "name": "极客"}, "stat": {"view": 999, "danmaku": 8}, "rcmd_reason": {"content": "大家都在看"}}
  ]}
})JSON";

void testFeedParsing()
{
    FeedPage page = parseFeedResponse(FeedKind::Recommend, kRcmdJson, 8);
    CHECK(page.error.empty());
    CHECK(page.items.size() == 2);
    CHECK(page.items[0].bvid == "BV1xx");
    CHECK(page.items[0].title == "A & B");
    CHECK(page.items[0].cover_url == "https://i0.hdslb.com/bfs/archive/a.jpg@480w_270h_1c.jpg");
    CHECK(page.items[0].author == "UP主");
    CHECK(page.items[0].author_mid == 7);
    CHECK(authorSpaceUrl(page.items[0]) == "https://space.bilibili.com/7");
    CHECK(page.items[0].views == 12345);
    CHECK(page.items[0].danmaku == 67);
    CHECK(page.items[0].reason == "百万播放");
    CHECK(page.items[1].cover_url == "https://i1.hdslb.com/bfs/archive/b.png@480w_270h_1c.jpg");
    CHECK(page.items[1].author_face.empty());
    CHECK(page.items[1].author_mid == 0);
    CHECK(authorSpaceUrl(page.items[1]).empty());

    FeedPage popular = parseFeedResponse(FeedKind::Popular, kPopularJson, 8);
    CHECK(popular.error.empty());
    CHECK(popular.items.size() == 1);
    CHECK(popular.items[0].bvid == "BVpop");
    CHECK(popular.items[0].author == "极客");

    FeedPage limited = parseFeedResponse(FeedKind::Recommend, kRcmdJson, 1);
    CHECK(limited.items.size() == 1);

    FeedPage limited_api = parseFeedResponse(FeedKind::Recommend, R"({"code":-352,"message":"风控校验失败"})", 8);
    CHECK(limited_api.items.empty());
    CHECK(limited_api.error.find("风控校验失败") != std::string::npos);
    CHECK(!parseFeedResponse(FeedKind::Recommend, "not json", 8).error.empty());
    CHECK(!parseFeedResponse(FeedKind::Recommend, "{}", 8).error.empty());
    CHECK(!parseFeedResponse(FeedKind::Popular, R"({"code":0,"data":{"list":[]}})", 8).error.empty());
}

void testPlaybackParsing()
{
    const VideoViewInfo view = parseVideoViewResponse(
        R"({"code":0,"data":{"bvid":"BV1xx","cid":44797919972,"duration":781.7}})");
    CHECK(view.error.empty());
    CHECK(view.cid == 44797919972ULL);
    CHECK(view.duration_seconds == 781);
    CHECK(!parseVideoViewResponse(R"({"code":-404,"message":"啥都木有"})").error.empty());
    CHECK(parseVideoViewResponse(R"({"code":-404,"message":"啥都木有"})").error == "视频不存在或已下架");
    CHECK(!parseVideoViewResponse(R"({"code":0,"data":{"duration":10}})").error.empty());
    CHECK(!parseVideoViewResponse("not json").error.empty());

    const PlaybackSource source = parsePlayurlResponse(
        R"({"code":0,"data":{"quality":64,"format":"mp4","timelength":781717,"durl":[{"order":1,"length":781717,"size":130411755,"url":"http://cdn.example/video.mp4?token=a"}]}})");
    CHECK(source.error.empty());
    CHECK(source.url == "https://cdn.example/video.mp4?token=a");
    CHECK(source.duration_ms == 781717);
    CHECK(source.quality == 64);
    CHECK(source.format == "mp4");

    // timelength 作为 durl.length 缺失时的后备时长。
    const PlaybackSource fallback = parsePlayurlResponse(
        R"({"code":0,"data":{"timelength":120000,"durl":[{"url":"//cdn.example/v.mp4"}]}})");
    CHECK(fallback.error.empty());
    CHECK(fallback.url == "https://cdn.example/v.mp4");
    CHECK(fallback.duration_ms == 120000);

    const PlaybackSource dash_only = parsePlayurlResponse(
        R"({"code":0,"data":{"dash":{"video":[]}}})");
    CHECK(dash_only.url.empty());
    CHECK(!dash_only.error.empty());
    const PlaybackSource restricted = parsePlayurlResponse(
        R"({"code":-404,"message":"啥都木有","data":[]})");
    CHECK(restricted.error.find("可能需要登录") != std::string::npos);
    CHECK(!parsePlayurlResponse("not json").error.empty());
}

void testQrAndNavParsing()
{
    QrCodeData generated = parseQrGenerateResponse(
        R"({"code":0,"data":{"url":"https://account.bilibili.com/h5/auth?key=abc","qrcode_key":"abc"}})");
    CHECK(generated.error.empty());
    CHECK(generated.key == "abc");
    CHECK(generated.url.find("account.bilibili.com") != std::string::npos);
    CHECK(!parseQrGenerateResponse(R"({"code":-400,"message":"请求错误"})").error.empty());

    const std::vector<HttpHeader> cookies = {
        {"Set-Cookie", "SESSDATA=abc%2Cdef; Path=/; Domain=.bilibili.com; HttpOnly"},
        {"set-cookie", "bili_jct=csrf123; Path=/"},
        {"Set-Cookie", "DedeUserID=42; Path=/; Max-Age=2592000"},
        {"Content-Type", "application/json"},
    };
    CHECK(cookiesFromHeaders(cookies) == "SESSDATA=abc%2Cdef; bili_jct=csrf123; DedeUserID=42");

    QrPollResult waiting = parseQrPollResponse(R"({"code":0,"data":{"code":86101,"message":"未扫码"}})", {});
    CHECK(waiting.state == QrPollState::Waiting);
    QrPollResult scanned = parseQrPollResponse(R"({"code":0,"data":{"code":86090,"message":"已扫码"}})", {});
    CHECK(scanned.state == QrPollState::Scanned);
    QrPollResult expired = parseQrPollResponse(R"({"code":0,"data":{"code":86038,"message":"二维码已失效"}})", {});
    CHECK(expired.state == QrPollState::Expired);
    QrPollResult confirmed = parseQrPollResponse(
        R"({"code":0,"data":{"code":0,"url":"https://passport.biligame.com/x/passport-login/web/crossDomain?code=xx"}})", cookies);
    CHECK(confirmed.state == QrPollState::Confirmed);
    CHECK(confirmed.cookies.find("SESSDATA=") != std::string::npos);
    CHECK(parseQrPollResponse(R"({"code":0,"data":{"code":0}})", {}).state == QrPollState::Error);
    CHECK(parseQrPollResponse("garbage", {}).state == QrPollState::Error);

    NavResult logged = parseNavResponse(
        R"({"code":0,"data":{"isLogin":true,"mid":42,"uname":"小林","face":"http://i0.hdslb.com/bfs/face/u.jpg","level_info":{"current_level":5}}})");
    CHECK(logged.state == NavState::LoggedIn);
    CHECK(logged.profile.mid == 42);
    CHECK(logged.profile.uname == "小林");
    CHECK(logged.profile.face_url == "https://i0.hdslb.com/bfs/face/u.jpg");
    CHECK(logged.profile.level == 5);

    NavResult anonymous = parseNavResponse(R"({"code":-101,"message":"账号未登录","data":{"isLogin":false}})");
    CHECK(anonymous.state == NavState::NotLoggedIn);
    CHECK(parseNavResponse("{}").state == NavState::Error);
}

void testSessionSerialization()
{
    StoredSession session;
    session.cookies = "SESSDATA=secret; bili_jct=token";
    session.profile.mid = 42;
    session.profile.uname = "小林";
    session.profile.face_url = "https://example.com/a.jpg";
    session.profile.level = 5;

    const std::string text = serializeSession(session);
    const auto parsed = deserializeSession(text);
    CHECK(parsed.has_value());
    if (parsed) {
        CHECK(parsed->cookies == session.cookies);
        CHECK(parsed->profile.mid == 42);
        CHECK(parsed->profile.uname == "小林");
        CHECK(parsed->profile.face_url == session.profile.face_url);
        CHECK(parsed->profile.level == 5);
    }
    CHECK(!deserializeSession("not json").has_value());
    CHECK(!deserializeSession("{}").has_value());
    CHECK(!deserializeSession(R"({"version":2,"cookies":"a","user":{"mid":1,"uname":"x"}})").has_value());
    CHECK(!deserializeSession(R"({"version":1,"cookies":"","user":{"mid":1,"uname":"x"}})").has_value());

    std::error_code ec;
    const std::filesystem::path dir = std::filesystem::temp_directory_path(ec) / "litebili-test-session";
    std::filesystem::remove_all(dir, ec);
    CHECK(saveSessionFile(dir.string(), session));
    const auto loaded = loadSessionFile(dir.string());
    CHECK(loaded.has_value());
    if (loaded) {
        CHECK(loaded->cookies == session.cookies);
        CHECK(loaded->profile.uname == "小林");
    }
    removeSessionFile(dir.string());
    CHECK(!loadSessionFile(dir.string()).has_value());
    std::filesystem::remove_all(dir, ec);
}

void testFontPreferences()
{
    FontPreferences defaults;
    const auto parsed_default = parseFontPreferences(serializeFontPreferences(defaults));
    CHECK(parsed_default.has_value());
    CHECK(parsed_default && *parsed_default == defaults);
    CHECK(!defaults.hasCustom());

    FontPreferences custom;
    custom.path = "/tmp/Family.ttc";
    custom.family = "PingFang SC";
    CHECK(custom.hasCustom());
    const auto parsed = parseFontPreferences(serializeFontPreferences(custom));
    CHECK(parsed.has_value());
    CHECK(parsed && *parsed == custom);

    CHECK(!parseFontPreferences("not json").has_value());
    CHECK(!parseFontPreferences(R"({"version":1,"regular":{},"bold":{}})").has_value());
    CHECK(!parseFontPreferences(R"({"version":2})").has_value());
    const auto no_font = parseFontPreferences(R"({"version":2,"font":{}})");
    CHECK(no_font.has_value());
    CHECK(no_font && !no_font->hasCustom());
    const auto named = parseFontPreferences(R"({"version":2,"font":{"path":"a.ttf","family":"Inter"}})");
    CHECK(named.has_value());
    CHECK(named && named->path == "a.ttf" && named->family == "Inter");
    const auto empty_path = parseFontPreferences(R"({"version":2,"font":{"path":"","family":"Inter"}})");
    CHECK(empty_path.has_value());
    CHECK(empty_path && !empty_path->hasCustom() && empty_path->family.empty());

    std::error_code ec;
    const std::filesystem::path dir = std::filesystem::temp_directory_path(ec) / "litebili-test-fonts";
    std::filesystem::remove_all(dir, ec);
    CHECK(saveFontPreferences(dir.string(), custom));
    CHECK(loadFontPreferences(dir.string()) == custom);
    CHECK(!loadFontPreferences((dir / "missing").string()).hasCustom());
    std::filesystem::remove_all(dir, ec);
}

void testAppearancePreferences()
{
    CHECK(std::string(appearanceModeKey(AppearanceMode::System)) == "system");
    CHECK(std::string(appearanceModeKey(AppearanceMode::Light)) == "light");
    CHECK(std::string(appearanceModeKey(AppearanceMode::Dark)) == "dark");

    for (AppearanceMode mode : {AppearanceMode::System, AppearanceMode::Light, AppearanceMode::Dark}) {
        const auto parsed = parseAppearancePreferences(serializeAppearancePreferences(mode));
        CHECK(parsed.has_value());
        CHECK(parsed && *parsed == mode);
    }
    CHECK(!parseAppearancePreferences("not json").has_value());
    CHECK(!parseAppearancePreferences(R"({"version":2,"mode":"dark"})").has_value());
    CHECK(!parseAppearancePreferences(R"({"version":1,"mode":"sepia"})").has_value());
    CHECK(!parseAppearancePreferences(R"({"version":1})").has_value());
    const auto defaults = parseAppearancePreferences(R"({"version":1,"mode":"system"})");
    CHECK(defaults.has_value() && *defaults == AppearanceMode::System);

    std::error_code ec;
    const std::filesystem::path dir = std::filesystem::temp_directory_path(ec) / "litebili-test-appearance";
    std::filesystem::remove_all(dir, ec);
    CHECK(saveAppearancePreferences(dir.string(), AppearanceMode::Dark));
    CHECK(loadAppearancePreferences(dir.string()) == AppearanceMode::Dark);
    CHECK(saveAppearancePreferences(dir.string(), AppearanceMode::Light));
    CHECK(loadAppearancePreferences(dir.string()) == AppearanceMode::Light);
    std::filesystem::remove_all(dir, ec);
    CHECK(loadAppearancePreferences(dir.string()) == AppearanceMode::System);
}

void testFontCatalog()
{
    const FontFileInfo missing = inspectFontFile("/definitely/not/a/font-file.ttf");
    CHECK(!missing.error.empty());
    CHECK(missing.faces.empty());

    std::error_code ec;
    const std::filesystem::path bad_path = std::filesystem::temp_directory_path(ec) / "litebili-not-a-font.ttf";
    {
        std::ofstream out(bad_path, std::ios::binary | std::ios::trunc);
        out << "this is not a font file";
    }
    const FontFileInfo bad = inspectFontFile(bad_path.string());
    CHECK(!bad.error.empty());
    CHECK(bad.faces.empty());
    std::filesystem::remove(bad_path, ec);

    FontFileInfo synthetic;
    synthetic.faces = {
        {0, "PingFang HK", "Semibold"},
        {3, "PingFang SC", "Regular"},
        {7, "PingFang SC", "Medium"},
        {10, "PingFang TC", "Semibold"},
        {11, "PingFang SC", "Semibold"},
        {12, "PingFang SC", "Italic"},
        {20, "PingFang SC", "Bold"},
    };
    CHECK(preferredFontFaceIndex(synthetic, false) == 3);
    CHECK(preferredFontFaceIndex(synthetic, true) == 11);
    CHECK(preferredFontFaceIndex(FontFileInfo{}, false) == -1);

    const auto families = listFontFamilies(synthetic);
    CHECK(families.size() == 3);
    CHECK(families.front().name == "PingFang HK");

    // 选一次家族，自动得到正文与粗体。
    const ResolvedFont sc = resolveFontFamily(synthetic, "PingFang SC");
    CHECK(sc.valid);
    CHECK(sc.family == "PingFang SC");
    CHECK(sc.regular_face == 3);
    CHECK(sc.regular_style == "Regular");
    CHECK(sc.bold_face == 11);
    CHECK(sc.bold_style == "Semibold");
    CHECK(!sc.synthetic_bold);

    const ResolvedFont automatic = resolveFontFamily(synthetic, "");
    CHECK(automatic.valid);
    CHECK(automatic.family == "PingFang SC");

    // 家族只有常规体：粗体由 FreeType 合成。
    FontFileInfo single;
    single.faces = {{0, "Custom Sans", "Regular"}, {1, "Custom Sans", "Italic"}};
    const ResolvedFont single_resolved = resolveFontFamily(single, "Custom Sans");
    CHECK(single_resolved.valid);
    CHECK(single_resolved.regular_face == 0);
    CHECK(single_resolved.bold_face == -1);
    CHECK(single_resolved.synthetic_bold);
    CHECK(single_resolved.bold_style == "合成粗体");

    // 同家族有真实 Bold 时直接使用，不再合成。
    FontFileInfo pair;
    pair.faces = {{0, "Inter", "Regular"}, {1, "Inter", "Bold"}};
    const ResolvedFont pair_resolved = resolveFontFamily(pair, "Inter");
    CHECK(pair_resolved.regular_face == 0);
    CHECK(pair_resolved.bold_face == 1);
    CHECK(!pair_resolved.synthetic_bold);
    CHECK(pair_resolved.bold_style == "Bold");

    // 只有粗体的文件：正文与加粗都用该 face，不重复加粗。
    FontFileInfo bold_only;
    bold_only.faces = {{0, "Display Bold", "Bold"}};
    const ResolvedFont bold_resolved = resolveFontFamily(bold_only, "");
    CHECK(bold_resolved.valid);
    CHECK(bold_resolved.regular_face == 0);
    CHECK(bold_resolved.bold_face == -1);
    CHECK(!bold_resolved.synthetic_bold);

    const std::filesystem::path hiragino = "/System/Library/Fonts/Hiragino Sans GB.ttc";
    if (std::filesystem::exists(hiragino, ec)) {
        const FontFileInfo info = inspectFontFile(hiragino.string());
        CHECK(info.error.empty());
        CHECK(info.faces.size() >= 2);
        if (!info.faces.empty()) {
            const std::string label = fontFaceDisplayLabel(info, info.faces.front().index);
            CHECK(!label.empty());
            CHECK(label.find("Hiragino") != std::string::npos);
            CHECK(fontFaceDisplayLabel(info, 9999, "fallback") == "fallback");
        }
        const ResolvedFont resolved = resolveFontFamily(info, "");
        CHECK(resolved.valid);
        CHECK(resolved.regular_face != resolved.bold_face);
        CHECK(!resolved.synthetic_bold);
        CHECK(fontFaceSupportsChineseUI(hiragino.string(), resolved.regular_face));
    }

    // 纯拉丁字体不能负责整套中文 UI：否则中文只能回退到另一套字形，粗细与墨面大小不一致。
    CHECK(!fontFaceSupportsChineseUI("/definitely/not/a/font-file.ttf", 0));
    const std::filesystem::path latin_only = "/System/Library/Fonts/Supplemental/Microsoft Sans Serif.ttf";
    if (std::filesystem::exists(latin_only, ec))
        CHECK(!fontFaceSupportsChineseUI(latin_only.string(), 0));
}

bool near(float a, float b) { return std::fabs(a - b) < 0.01f; }
bool nearSeconds(double a, double b) { return std::fabs(a - b) < 1e-9; }

void testFontMetrics()
{
    using namespace font_metrics;
    CHECK(kAscentRatio == 0.8f);
    CHECK(kDescentRatio == 0.2f);
    CHECK(ascent(16.0f) == 13.0f);
    CHECK(descent(16.0f) == -3.0f);
    CHECK(ascent(19.0f) == 15.0f);
    CHECK(descent(19.0f) == -4.0f);
    CHECK(ascent(42.0f) == 34.0f);
    CHECK(descent(42.0f) == -8.0f);
    CHECK(ascent(18.0f, 2.0f) == 14.5f);
    CHECK(descent(18.0f, 2.0f) == -3.5f);

    // 整数字号在任意像素密度下都恰好填满一个 em，且与具体字体无关。
    for (int size = 12; size <= 48; ++size) {
        for (float density : {1.0f, 2.0f}) {
            const float asc = ascent(static_cast<float>(size), density);
            const float desc = descent(static_cast<float>(size), density);
            CHECK(std::abs(asc - static_cast<float>(size) * kAscentRatio) <= 0.5f / density + 1e-5f);
            CHECK(std::abs(desc + static_cast<float>(size) * kDescentRatio) <= 0.5f / density + 1e-5f);
            CHECK(std::abs((asc - desc) - static_cast<float>(size)) < 1e-5f);
        }
    }
}

void testAccessibilitySnapshot()
{
    using namespace ui::a11y;
    beginFrame();
    pushGroup("sidebar", "侧边栏", {0.0f, 0.0f, 220.0f, 700.0f});
    addButton("##nav_settings", "设置", {14.0f, 600.0f, 184.0f, 48.0f}, true, true);
    popGroup();
    pushGroup("main", "首页", {220.0f, 0.0f, 1140.0f, 700.0f});
    addLink("##card_0_BV1", "标题", "UP 主", {250.0f, 150.0f, 260.0f, 220.0f});
    popGroup();
    endFrame();
    CHECK(nodes().size() == 4);
    CHECK(nodes()[1].id == "nav_settings");
    CHECK(nodes()[1].parent == "sidebar");
    CHECK(nodes()[1].role == Role::Button);
    CHECK(nodes()[1].selected);
    CHECK(nodes()[3].role == Role::Link);
    CHECK(nodes()[3].value == "UP 主");

    // AXPress / AXSetValue 排队，下一帧由真实控件按规范 ID 消费。
    requestPress("##nav_settings");
    CHECK(!consumePress("nav_popular"));
    CHECK(consumePress("##nav_settings"));
    CHECK(!consumePress("##nav_settings"));
    requestValue("font_family_input", "Songti SC");
    std::string value;
    CHECK(consumeValue("##font_family_input", value));
    CHECK(value == "Songti SC");
    CHECK(!consumeValue("font_family_input", value));
    requestPress("stale_action");
    endFrame();
    CHECK(!consumePress("stale_action"));

    // 模态打开时，系统树只发布模态分组及其后代，避免点到遮罩下面的页面。
    beginFrame();
    pushGroup("main", "首页", {0.0f, 0.0f, 100.0f, 100.0f});
    addButton("background", "后台按钮", {0.0f, 0.0f, 100.0f, 100.0f});
    popGroup();
    pushGroup("login_dialog", "扫码登录", {100.0f, 100.0f, 400.0f, 300.0f}, true);
    addButton("login_close", "关闭", {460.0f, 110.0f, 32.0f, 32.0f});
    addStaticText("login_status", "等待扫码", {120.0f, 300.0f, 160.0f, 24.0f});
    popGroup();
    endFrame();
    CHECK(nodes().size() == 3);
    CHECK(nodes()[0].id == "login_dialog");
    CHECK(nodes()[1].parent == "login_dialog");
    CHECK(nodes()[2].role == Role::StaticText);
    CHECK(nodes()[2].value == "等待扫码");
}

void testTooltipLogic()
{
    using namespace tooltip_logic;

    // 系统延迟：毫秒原样换算；缺失或非法时才回退。
    CHECK(normalizeDelayMs(500) == 500);
    CHECK(normalizeDelayMs(1200) == 1200);
    CHECK(normalizeDelayMs(0) == kFallbackDelayMs);
    CHECK(normalizeDelayMs(-20) == kFallbackDelayMs);
    CHECK(nearSeconds(hoverDelaySeconds(500), 0.5));
    CHECK(nearSeconds(focusDelaySeconds(500), 0.12));
    CHECK(nearSeconds(focusDelaySeconds(80), 0.08)); // 系统延迟更短时跟随系统
    CHECK(nearSeconds(focusDelaySeconds(0), 0.12)); // 回退 1000ms，被键盘焦点上限截到 120ms

    // 定位：默认上方居中。
    const Placement above = placeTooltip(400.0f, 300.0f, 480.0f, 340.0f, 150.0f, 38.0f, 1000.0f, 700.0f);
    CHECK(above.above);
    CHECK(near(above.x, 365.0f));
    CHECK(near(above.y, 254.0f));

    // 上方空间不足：翻到下方。
    const Placement below = placeTooltip(400.0f, 20.0f, 480.0f, 60.0f, 150.0f, 38.0f, 1000.0f, 700.0f);
    CHECK(!below.above);
    CHECK(near(below.x, 365.0f));
    CHECK(near(below.y, 68.0f));

    // 屏幕左右边缘：水平钳制在 8px 安全边距内。
    const Placement right = placeTooltip(950.0f, 300.0f, 990.0f, 340.0f, 150.0f, 38.0f, 1000.0f, 700.0f);
    CHECK(right.above);
    CHECK(near(right.x, 842.0f));
    const Placement left = placeTooltip(0.0f, 300.0f, 20.0f, 340.0f, 150.0f, 38.0f, 1000.0f, 700.0f);
    CHECK(near(left.x, 8.0f));

    // 贴顶且贴底：选空间更大的一侧并钳制进安全区。
    const Placement bottom_clamp = placeTooltip(100.0f, 30.0f, 180.0f, 60.0f, 120.0f, 38.0f, 400.0f, 100.0f);
    CHECK(!bottom_clamp.above);
    CHECK(near(bottom_clamp.y, 54.0f));
    const Placement top_clamp = placeTooltip(100.0f, 45.0f, 180.0f, 67.0f, 120.0f, 38.0f, 400.0f, 100.0f);
    CHECK(top_clamp.above);
    CHECK(near(top_clamp.y, 8.0f));

    // 悬停：按系统延迟显示，期间保持 pending。
    StateMachine hover;
    hover.setSystemDelayMs(500);
    CHECK(nearSeconds(hover.hoverDelay(), 0.5));
    hover.update(0.0, true, 1, Trigger::Hover, 100.0f, 100.0f);
    CHECK(hover.phase() == Phase::HoverPending);
    CHECK(!hover.visible());
    hover.update(0.49, true, 1, Trigger::Hover, 100.0f, 100.0f);
    CHECK(!hover.visible());
    hover.update(0.50, true, 1, Trigger::Hover, 100.0f, 100.0f);
    CHECK(hover.phase() == Phase::Visible);
    CHECK(hover.id() == 1);

    // 移动超过 4px 重新计时；4px 内的轻微抖动不打断。
    StateMachine still;
    still.setSystemDelayMs(500);
    still.update(0.0, true, 7, Trigger::Hover, 50.0f, 50.0f);
    still.update(0.20, true, 7, Trigger::Hover, 52.0f, 51.0f); // 位移约 2.24px
    still.update(0.50, true, 7, Trigger::Hover, 52.0f, 51.0f);
    CHECK(still.visible());

    StateMachine moved;
    moved.setSystemDelayMs(500);
    moved.update(0.0, true, 7, Trigger::Hover, 100.0f, 100.0f);
    moved.update(0.40, true, 7, Trigger::Hover, 102.0f, 101.0f);
    CHECK(moved.phase() == Phase::HoverPending);
    moved.update(0.41, true, 7, Trigger::Hover, 110.0f, 100.0f); // 超过阈值，从 0.41 重新计时
    CHECK(moved.phase() == Phase::HoverPending);
    moved.update(0.90, true, 7, Trigger::Hover, 110.0f, 100.0f); // 0.49s
    CHECK(moved.phase() == Phase::HoverPending);
    moved.update(0.92, true, 7, Trigger::Hover, 110.0f, 100.0f); // 0.51s
    CHECK(moved.visible());

    // 切换控件：旧提示立即取消，新控件从零开始计时。
    StateMachine shown_switch;
    shown_switch.setSystemDelayMs(500);
    shown_switch.update(0.0, true, 1, Trigger::Hover, 100.0f, 100.0f);
    shown_switch.update(0.50, true, 1, Trigger::Hover, 100.0f, 100.0f);
    CHECK(shown_switch.visible());
    shown_switch.update(0.51, true, 2, Trigger::Hover, 100.0f, 100.0f);
    CHECK(shown_switch.phase() == Phase::HoverPending);
    CHECK(shown_switch.id() == 2);
    CHECK(!shown_switch.visible());
    shown_switch.update(0.70, true, 2, Trigger::Hover, 100.0f, 100.0f);
    CHECK(!shown_switch.visible());
    shown_switch.update(1.02, true, 2, Trigger::Hover, 100.0f, 100.0f);
    CHECK(shown_switch.visible());
    CHECK(shown_switch.id() == 2);

    StateMachine pending_switch;
    pending_switch.setSystemDelayMs(500);
    pending_switch.update(0.0, true, 1, Trigger::Hover, 0.0f, 0.0f);
    pending_switch.update(0.49, true, 1, Trigger::Hover, 0.0f, 0.0f);
    pending_switch.update(0.49, true, 2, Trigger::Hover, 0.0f, 0.0f);
    CHECK(pending_switch.phase() == Phase::HoverPending);
    CHECK(pending_switch.id() == 2);
    pending_switch.update(0.98, true, 2, Trigger::Hover, 0.0f, 0.0f); // 0.49s from switch
    CHECK(!pending_switch.visible());
    pending_switch.update(0.991, true, 2, Trigger::Hover, 0.0f, 0.0f); // 0.501s
    CHECK(pending_switch.visible());

    // 离开已显示的控件：保留 80ms 宽限，期间返回不闪烁，超时后隐藏。
    StateMachine grace;
    grace.setSystemDelayMs(500);
    grace.update(0.0, true, 3, Trigger::Hover, 20.0f, 20.0f);
    grace.update(0.50, true, 3, Trigger::Hover, 20.0f, 20.0f);
    CHECK(grace.visible());
    grace.update(0.60, false, 0, Trigger::Hover, 20.0f, 20.0f);
    CHECK(grace.absent());
    CHECK(grace.visible());
    grace.update(0.65, true, 3, Trigger::Hover, 20.0f, 20.0f);
    CHECK(!grace.absent());
    CHECK(grace.visible());
    grace.update(0.70, false, 0, Trigger::Hover, 20.0f, 20.0f); // 重新离开，从 0.70 计宽限
    grace.update(0.77, false, 0, Trigger::Hover, 20.0f, 20.0f); // 70ms
    CHECK(grace.visible());
    grace.update(0.79, false, 0, Trigger::Hover, 20.0f, 20.0f); // 90ms > 80ms
    CHECK(grace.phase() == Phase::Idle);
    CHECK(!grace.visible());

    // 还在等待延迟时短暂移出再回来：保留已累计的停留时间。
    StateMachine pending_grace;
    pending_grace.setSystemDelayMs(500);
    pending_grace.update(0.0, true, 8, Trigger::Hover, 0.0f, 0.0f);
    pending_grace.update(0.30, false, 0, Trigger::Hover, 0.0f, 0.0f);
    CHECK(pending_grace.phase() == Phase::HoverPending);
    CHECK(pending_grace.absent());
    pending_grace.update(0.35, false, 0, Trigger::Hover, 0.0f, 0.0f);
    CHECK(!pending_grace.visible());
    pending_grace.update(0.37, true, 8, Trigger::Hover, 0.0f, 0.0f);
    CHECK(!pending_grace.absent());
    pending_grace.update(0.505, true, 8, Trigger::Hover, 0.0f, 0.0f);
    CHECK(pending_grace.visible());

    // 宽限超时后重置 pending，下次悬停重新计时。
    StateMachine pending_expired;
    pending_expired.setSystemDelayMs(500);
    pending_expired.update(0.0, true, 9, Trigger::Hover, 0.0f, 0.0f);
    pending_expired.update(0.30, false, 0, Trigger::Hover, 0.0f, 0.0f);
    pending_expired.update(0.39, false, 0, Trigger::Hover, 0.0f, 0.0f); // 90ms
    CHECK(pending_expired.phase() == Phase::Idle);
    pending_expired.update(0.40, true, 9, Trigger::Hover, 0.0f, 0.0f);
    CHECK(pending_expired.phase() == Phase::HoverPending);
    pending_expired.update(0.70, true, 9, Trigger::Hover, 0.0f, 0.0f); // 0.30s
    CHECK(!pending_expired.visible());
    pending_expired.update(0.905, true, 9, Trigger::Hover, 0.0f, 0.0f); // 0.505s
    CHECK(pending_expired.visible());

    // 键盘焦点：短暂延迟后显示；鼠标接管同一个控件时重新按系统悬停延迟计时。
    StateMachine focus;
    focus.setSystemDelayMs(500);
    CHECK(nearSeconds(focus.focusDelay(), 0.12));
    focus.update(0.0, true, 11, Trigger::Focus, -1.0f, -1.0f);
    CHECK(focus.phase() == Phase::FocusPending);
    focus.update(0.119, true, 11, Trigger::Focus, -1.0f, -1.0f);
    CHECK(!focus.visible());
    focus.update(0.12, true, 11, Trigger::Focus, -1.0f, -1.0f);
    CHECK(focus.visible());

    StateMachine handoff;
    handoff.setSystemDelayMs(500);
    handoff.update(0.0, true, 12, Trigger::Focus, -1.0f, -1.0f);
    handoff.update(0.05, true, 12, Trigger::Hover, 300.0f, 200.0f);
    CHECK(handoff.phase() == Phase::HoverPending);
    handoff.update(0.15, true, 12, Trigger::Hover, 300.0f, 200.0f);
    CHECK(!handoff.visible());
    handoff.update(0.551, true, 12, Trigger::Hover, 300.0f, 200.0f);
    CHECK(handoff.visible());

    // 取消立即生效，重新悬停从零计时。
    StateMachine cancelled;
    cancelled.setSystemDelayMs(500);
    cancelled.update(0.0, true, 13, Trigger::Hover, 10.0f, 10.0f);
    cancelled.update(0.50, true, 13, Trigger::Hover, 10.0f, 10.0f);
    CHECK(cancelled.visible());
    cancelled.cancel();
    CHECK(cancelled.phase() == Phase::Idle);
    cancelled.update(0.60, true, 13, Trigger::Hover, 10.0f, 10.0f);
    CHECK(cancelled.phase() == Phase::HoverPending);
    cancelled.update(1.09, true, 13, Trigger::Hover, 10.0f, 10.0f);
    CHECK(!cancelled.visible());
    cancelled.update(1.101, true, 13, Trigger::Hover, 10.0f, 10.0f);
    CHECK(cancelled.visible());
}

} // namespace

int main()
{
    struct Test {
        const char* name;
        void (*run)();
    };
    const Test tests[] = {
        {"format", testFormat},
        {"batch initial and prefetch watermark", testBatchInitialAndPrefetch},
        {"refresh waits for prefetch round", testRefreshWaitsForPrefetch},
        {"next at tail fills current batch", testNextAtTail},
        {"next waits for tail prefetch", testNextWaitsForTailPrefetch},
        {"prefetch keeps round watermark", testPrefetchKeepsWatermark},
        {"prefetch failure queues explicit work", testPrefetchFailureQueuesExplicitWork},
        {"duplicates, dedupe and queue cap", testDuplicatesAndHistoryWindow},
        {"WBI signing and round plans", testWbiAndRoundPlans},
        {"feed parsing", testFeedParsing},
        {"playback parsing", testPlaybackParsing},
        {"qr and nav parsing", testQrAndNavParsing},
        {"session serialization", testSessionSerialization},
        {"font preferences", testFontPreferences},
        {"font catalog", testFontCatalog},
        {"font metrics", testFontMetrics},
        {"accessibility snapshot", testAccessibilitySnapshot},
        {"appearance preferences", testAppearancePreferences},
        {"tooltip placement and timing", testTooltipLogic},
    };
    for (const auto& test : tests) {
        const int before = g_failures;
        test.run();
        std::cout << (g_failures == before ? "ok   " : "FAIL ") << test.name << "\n";
    }
    if (g_failures != 0) {
        std::cerr << g_failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "all tests passed\n";
    return 0;
}
