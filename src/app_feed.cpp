#include "app_impl.h"

#include <memory>
#include <thread>
#include <utility>

void AppImpl::ensureSessionStarted(FeedSession& session)
{
    if (!session.feed.empty() || session.initial_failed || session.feed.pending() != FetchPurpose::None
        || session.feed.queuedAction() != QueuedAction::None)
        return;
    if (session.feed.requestInitial())
        launchFetch(session, FetchPurpose::InitialRound, false);
}

void AppImpl::resetSession(FeedSession& session, bool start_now)
{
    ++session.token;
    session.feed.reset();
    session.pending_request_id = 0;
    session.error.clear();
    session.initial_failed = false;
    session.no_new_retries_left = 0;
    session.pending_refresh_first = false;
    session.scroll_offset = 0.0f;
    session.popular_next_page = 1;
    session.recommend_cursor = makeRecommendCursor(unixNow());
    if (start_now)
        ensureSessionStarted(session);
}

void AppImpl::launchFetch(FeedSession& session, FetchPurpose purpose, bool refresh_first)
{
    if (session.feed.pending() != purpose)
        return;

    auto request = std::make_shared<FeedFetchRequest>();
    request->request_id = ++request_serial;
    request->session_token = session.token;
    request->kind = session.kind;
    request->cookie = cookies;
    if (session.kind == FeedKind::Recommend) {
        request->plan = planRecommendRound(session.recommend_cursor, refresh_first,
                                           static_cast<int>(kBatchColumns), screen_hint, unixNow(), 3);
    } else {
        request->plan = planPopularRound(session.popular_next_page);
    }
    session.pending_request_id = request->request_id;

    const auto async = async_state;
    std::thread([async, request] {
        FeedRound round = fetchFeedRound(request->plan, request->cookie, 3);
        FeedFetchResult result;
        result.request_id = request->request_id;
        result.session_token = request->session_token;
        result.kind = request->kind;
        result.items = std::move(round.items);
        result.error = std::move(round.error);
        {
            std::lock_guard<std::mutex> lock(async->mutex);
            async->feed_results.push_back(std::move(result));
        }
    }).detach();
}

void AppImpl::maybePrefetch(FeedSession& session)
{
    if (auto next = session.feed.maybePrefetchNextRound(); next != FetchPurpose::None)
        launchFetch(session, next, false);
}

void AppImpl::onPrev(FeedSession& session)
{
    if (session.feed.pressPrev()) {
        session.scroll_offset = 0.0f;
        maybePrefetch(session);
    }
}

void AppImpl::onNext(FeedSession& session)
{
    if (session.feed.empty() || session.feed.isBusy())
        return;
    const NextDecision decision = session.feed.pressNext();
    if (decision != NextDecision::Ignored)
        session.scroll_offset = 0.0f;
    if (decision == NextDecision::MovedBuffered) {
        maybePrefetch(session);
    } else if (decision == NextDecision::StartExplicit) {
        session.no_new_retries_left = 1;
        session.pending_refresh_first = false;
        launchFetch(session, FetchPurpose::AppendNextBatch, false);
    } else if (decision == NextDecision::WaitingPending) {
        session.no_new_retries_left = 1;
    }
}

void AppImpl::onRefresh(FeedSession& session)
{
    if (session.feed.empty() || session.feed.isBusy())
        return;
    const RefreshDecision decision = session.feed.pressRefresh();
    if (decision != RefreshDecision::Ignored)
        session.scroll_offset = 0.0f;
    if (decision == RefreshDecision::StartRefresh) {
        session.no_new_retries_left = 1;
        session.pending_refresh_first = true;
        launchFetch(session, FetchPurpose::AppendNewBatch, true);
    } else if (decision == RefreshDecision::WaitingPending) {
        // 预载正在飞：等它落地后再发新的一轮，不复用预载结果。
        session.no_new_retries_left = 1;
        session.pending_refresh_first = true;
    }
}

void AppImpl::switchFeed(FeedKind kind)
{
    if (active_kind == kind)
        return;
    active_kind = kind;
    FeedSession& session = activeSession();
    ensureSessionStarted(session);
    if (!session.feed.empty())
        maybePrefetch(session);
}

void AppImpl::showHomeError(FeedSession& session)
{
    session.initial_failed = false;
    session.error.clear();
    if (session.feed.requestInitial())
        launchFetch(session, FetchPurpose::InitialRound, false);
}
