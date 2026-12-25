#include "batch_feed.h"

#include <algorithm>
#include <cassert>
#include <utility>

BatchFeed::BatchFeed(size_t batch_size, size_t max_queue_items)
    : batch_size_(batch_size == 0 ? 1 : batch_size)
    , max_queue_items_(max_queue_items == 0 ? 1 : max_queue_items)
{
}

void BatchFeed::reset()
{
    items_.clear();
    seen_.clear();
    batch_start_ = 0;
    round_size_ = 0;
    pending_ = FetchPurpose::None;
    queued_ = QueuedAction::None;
}

size_t BatchFeed::batchCount() const
{
    if (items_.empty())
        return 0;
    return (items_.size() + batch_size_ - 1) / batch_size_;
}

size_t BatchFeed::currentIndex() const
{
    return items_.empty() ? 0 : batch_start_ / batch_size_;
}

const VideoItem* BatchFeed::itemInCurrentBatch(size_t slot) const
{
    if (slot >= batch_size_)
        return nullptr;
    const size_t index = batch_start_ + slot;
    if (index >= items_.size())
        return nullptr;
    return &items_[index];
}

size_t BatchFeed::currentItemCount() const
{
    if (items_.empty() || batch_start_ >= items_.size())
        return 0;
    return std::min(batch_size_, items_.size() - batch_start_);
}

size_t BatchFeed::aheadCount() const
{
    const size_t end = batch_start_ + batch_size_;
    return end < items_.size() ? items_.size() - end : 0;
}

bool BatchFeed::hasBufferedNext() const
{
    return !items_.empty() && currentIndex() + 1 < batchCount();
}

bool BatchFeed::nextRoundReady() const
{
    return !items_.empty() && round_size_ > 0 && aheadCount() >= round_size_;
}

bool BatchFeed::isBusy() const
{
    return pending_ == FetchPurpose::InitialRound || pending_ == FetchPurpose::AppendNextBatch
        || pending_ == FetchPurpose::AppendNewBatch || queued_ != QueuedAction::None;
}

bool BatchFeed::canGoPrev() const
{
    return !items_.empty() && currentIndex() > 0 && !isBusy();
}

bool BatchFeed::requestInitial()
{
    if (!items_.empty() || pending_ != FetchPurpose::None || queued_ != QueuedAction::None)
        return false;
    pending_ = FetchPurpose::InitialRound;
    return true;
}

NextDecision BatchFeed::pressNext()
{
    if (items_.empty() || isBusy())
        return NextDecision::Ignored;
    if (hasBufferedNext()) {
        batch_start_ += batch_size_;
        return NextDecision::MovedBuffered;
    }
    if (pending_ == FetchPurpose::PrefetchNextRound) {
        queued_ = QueuedAction::Next;
        return NextDecision::WaitingPending;
    }
    pending_ = FetchPurpose::AppendNextBatch;
    return NextDecision::StartExplicit;
}

RefreshDecision BatchFeed::pressRefresh()
{
    if (items_.empty() || isBusy())
        return RefreshDecision::Ignored;
    if (pending_ == FetchPurpose::PrefetchNextRound) {
        queued_ = QueuedAction::Refresh;
        return RefreshDecision::WaitingPending;
    }
    pending_ = FetchPurpose::AppendNewBatch;
    return RefreshDecision::StartRefresh;
}

bool BatchFeed::pressPrev()
{
    if (!canGoPrev())
        return false;
    batch_start_ -= batch_size_;
    return true;
}

FetchPurpose BatchFeed::maybePrefetchNextRound()
{
    if (items_.empty() || pending_ != FetchPurpose::None || queued_ != QueuedAction::None)
        return FetchPurpose::None;
    if (round_size_ > 0 && aheadCount() >= round_size_)
        return FetchPurpose::None;
    pending_ = FetchPurpose::PrefetchNextRound;
    return pending_;
}

bool BatchFeed::onRoundArrived(std::vector<VideoItem> round, FetchPurpose purpose)
{
    if (purpose == FetchPurpose::None || pending_ != purpose)
        return false;

    pending_ = FetchPurpose::None;
    const size_t before = items_.size();
    size_t added = 0;
    for (auto& video : round) {
        if (video.bvid.empty() || !seen_.insert(video.bvid).second)
            continue;
        items_.push_back(std::move(video));
        ++added;
    }

    // 队列上限：从队头裁掉超出部分，窗口起点随之左移。
    size_t over = 0;
    if (items_.size() > max_queue_items_) {
        over = items_.size() - max_queue_items_;
        items_.erase(items_.begin(), items_.begin() + static_cast<std::ptrdiff_t>(over));
        batch_start_ = batch_start_ > over ? batch_start_ - over : 0;
        batch_start_ = alignDownToBatch(batch_start_);
    }

    if (added > 0) {
        if (purpose == FetchPurpose::InitialRound) {
            batch_start_ = 0;
            round_size_ = std::max<size_t>(1, added);
        } else {
            // 一轮实际新增的条数决定“一轮”的预载水位；接口给得多，水位就高。
            round_size_ = std::max(round_size_, added);
            if (purpose == FetchPurpose::AppendNextBatch || purpose == FetchPurpose::AppendNewBatch) {
                // 落到包含第一批新内容的那一批；末批未满时，新内容从末尾补齐该批。
                const size_t new_content_start = before > over ? before - over : 0;
                batch_start_ = alignDownToBatch(new_content_start);
            }
        }
    }
    clampBatchStart();

    // 预载期间排队的用户动作，在预载落地后继续执行。
    if (queued_ == QueuedAction::Next) {
        queued_ = QueuedAction::None;
        if (!items_.empty() && hasBufferedNext())
            batch_start_ += batch_size_;
        else
            pending_ = FetchPurpose::AppendNextBatch;
    } else if (queued_ == QueuedAction::Refresh) {
        queued_ = QueuedAction::None;
        // 不复用预载结果：等它落地后，再为“换一批”拉新的一轮。
        pending_ = FetchPurpose::AppendNewBatch;
    }

    return added > 0;
}

bool BatchFeed::retryAfterNoNewContent(FetchPurpose purpose)
{
    if (items_.empty() || pending_ != FetchPurpose::None || queued_ != QueuedAction::None)
        return false;
    if (purpose != FetchPurpose::AppendNextBatch && purpose != FetchPurpose::AppendNewBatch)
        return false;
    pending_ = purpose;
    return true;
}

void BatchFeed::onFetchFailed(FetchPurpose purpose)
{
    if (pending_ != purpose)
        return;
    pending_ = FetchPurpose::None;
    if (queued_ == QueuedAction::Next) {
        queued_ = QueuedAction::None;
        pending_ = FetchPurpose::AppendNextBatch;
    } else if (queued_ == QueuedAction::Refresh) {
        queued_ = QueuedAction::None;
        pending_ = FetchPurpose::AppendNewBatch;
    }
}

void BatchFeed::clampBatchStart()
{
    if (items_.empty()) {
        batch_start_ = 0;
        return;
    }
    if (batch_start_ >= items_.size())
        batch_start_ = alignDownToBatch(items_.size() - 1);
    batch_start_ = alignDownToBatch(batch_start_);
}
