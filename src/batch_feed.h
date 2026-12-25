#pragma once

#include "model.h"

#include <cstddef>
#include <set>
#include <string>
#include <vector>

inline constexpr size_t kBatchSize = 8;        // 每批显示 8 个视频
inline constexpr size_t kBatchColumns = 4;     // 4 列 × 2 行
inline constexpr size_t kMaxQueueItems = 1000; // 队列上限；超出时从队头裁剪

struct FeedBatch {
    std::vector<VideoItem> items;
};

// 首页批次状态机。术语与职责：
//   一轮（round）：调用方拉取一次“一批推荐”所得到的全部视频；个数由接口决定，可能多于或少于 8 个。
//   队列（queue）：按到达顺序累积视频；批次只是队列上固定大小的窗口（每批 8 个）。
//   预载（prefetch）：当前批窗口之后剩余的视频不足“一轮”（roundSize）时，在后台再拉一轮。
// “换一批”会追加新的一轮，然后落到包含第一批新视频的那个批次；
// 如果此时正在预载，会先等预载落地，再发新的“换一批”请求（不复用预载结果）。
// 本类不接触网络和 UI：需要发请求时，通过 pending() 告诉调用方为何发请求。
enum class FetchPurpose {
    None,
    InitialRound,      // 队列为空时拉首批
    PrefetchNextRound, // 后台预载下一轮，落地后只增加队列，不改变当前窗口
    AppendNextBatch,   // 末尾按“下一批”按需追加一轮
    AppendNewBatch,    // “换一批”追加一轮并落到新内容所在批
};

enum class QueuedAction {
    None,
    Next,    // 预载在飞时点了“下一批”：等它落地后翻到下一批，不够则再拉一轮
    Refresh, // 预载在飞时点了“换一批”：等它落地后再拉新的一轮
};

enum class NextDecision {
    Ignored,
    MovedBuffered,
    WaitingPending,
    StartExplicit,
};

enum class RefreshDecision {
    Ignored,
    WaitingPending,
    StartRefresh,
};

class BatchFeed {
public:
    explicit BatchFeed(size_t batch_size = kBatchSize, size_t max_queue_items = kMaxQueueItems);

    void reset();

    bool empty() const { return items_.empty(); }
    size_t itemCount() const { return items_.size(); }
    size_t batchCount() const;
    size_t currentIndex() const;
    size_t batchStart() const { return batch_start_; }
    const std::vector<VideoItem>& items() const { return items_; }
    const VideoItem* itemInCurrentBatch(size_t slot) const;
    size_t currentItemCount() const;

    size_t roundSize() const { return round_size_; }
    size_t aheadCount() const;
    bool hasBufferedNext() const;
    bool nextRoundReady() const;
    bool canGoPrev() const;
    bool isBusy() const;
    bool isPrefetching() const { return pending_ == FetchPurpose::PrefetchNextRound; }
    FetchPurpose pending() const { return pending_; }
    QueuedAction queuedAction() const { return queued_; }
    size_t batchSize() const { return batch_size_; }

    // 空队列时启动首批。
    bool requestInitial();

    // 下一批：有窗口内的下一批就直接翻；在末尾时等待预载或按需追加一轮。
    NextDecision pressNext();

    // 换一批：追加新的一轮并落到新内容所在批；预载在飞时先在 queuedAction() 里排队。
    RefreshDecision pressRefresh();

    // 上一批：忙碌（含已排队的翻页/换一批）时不允许离开。
    bool pressPrev();

    // 预载策略：当前批之后剩余不足 roundSize 时，占用 pending 并返回 PrefetchNextRound。
    FetchPurpose maybePrefetchNextRound();

    // 一轮落地：过滤重复、追加到队列，并按 purpose / queuedAction 更新窗口。
    // 返回 false 表示这一轮没有带来任何新视频。
    // 预载落地时如果此前排了 Next/Refresh，可能把 pending 改成新的 AppendNextBatch/AppendNewBatch，
    // 调用方应继续检查 pending() 并据此启动下一轮。
    bool onRoundArrived(std::vector<VideoItem> round, FetchPurpose purpose);

    // 一轮失败：清掉 pending；若此前排了 Next/Refresh，则改为对应的显式追加请求。
    void onFetchFailed(FetchPurpose purpose);

    // 显式追加的一轮没有带来任何新内容时，允许调用方为同一目的再试一次。
    bool retryAfterNoNewContent(FetchPurpose purpose);

    bool isSeen(const std::string& bvid) const { return seen_.contains(bvid); }
    std::set<std::string> seenSnapshot() const { return seen_; }

private:
    size_t alignDownToBatch(size_t index) const { return (index / batch_size_) * batch_size_; }
    void clampBatchStart();

    size_t batch_size_ = kBatchSize;
    size_t max_queue_items_ = kMaxQueueItems;
    std::vector<VideoItem> items_;
    size_t batch_start_ = 0; // 当前窗口起点；始终是 batch_size_ 的整数倍
    size_t round_size_ = 0;  // “一轮”的大小（接口实际新增的条数，取历史最大值）
    std::set<std::string> seen_;
    FetchPurpose pending_ = FetchPurpose::None;
    QueuedAction queued_ = QueuedAction::None;
};
