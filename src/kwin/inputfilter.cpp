#include "inputfilter.h"
#include "input_event_spy.h"
#include <input_event.h>

#include "wayland_server.h"
#include <utility>

GestureInputEventFilter::GestureInputEventFilter()
#ifdef KWIN_6_2_OR_GREATER
    : KWin::InputEventFilter(KWin::InputFilterOrder::TabBox)
#endif
{
    connect(&m_touchpadHoldGestureTimer, &QTimer::timeout, this, [this]() {
        holdGestureUpdate(1);
    });
    if (auto *server = KWin::waylandServer()) {
        connect(server, &KWin::WaylandServer::lockStateChanged, this, [this, server] {
            if (server->isScreenLocked())
                abandonSwipe(true);
        });
    }
}

void GestureInputEventFilter::setTouchpadGestureRecognizer(const std::shared_ptr<libgestures::GestureRecognizer> &gestureRecognizer)
{
    abandonSwipe(false);
    m_touchpadGestureRecognizer = gestureRecognizer;
}

void GestureInputEventFilter::abandonSwipe(bool blockRemainder)
{
    if (!m_swipeInProgress)
        return;
    const bool cancel = !m_swipeDiscarded;
    m_swipeDiscarded = true;
    m_swipeClaimed = m_swipeClaimed || blockRemainder;
    if (cancel)
        m_touchpadGestureRecognizer->swipeGestureCancel();
}

void GestureInputEventFilter::resetSwipe()
{
    m_swipeInProgress = false;
    m_swipeClaimed = false;
    m_swipeDiscarded = false;
    m_swipeFingerCount = 0;
}

void GestureInputEventFilter::cancelNativeSwipe(std::chrono::microseconds time)
{
#ifdef KWIN_6_5_OR_GREATER
    KWin::PointerSwipeGestureCancelEvent event{time};
    KWin::input()->processSpies(&KWin::InputEventSpy::swipeGestureCancelled, &event);
    KWin::input()->processFilters(&KWin::InputEventFilter::swipeGestureCancelled, &event);
#else
    KWin::input()->processSpies([time](KWin::InputEventSpy *spy) { spy->swipeGestureCancelled(time); });
    KWin::input()->processFilters([time](KWin::InputEventFilter *filter) { return filter->swipeGestureCancelled(time); });
#endif
}

bool GestureInputEventFilter::beginSwipe(int fingers, std::chrono::microseconds time)
{
    if (KWin::waylandServer() && KWin::waylandServer()->isScreenLocked()) {
        abandonSwipe(true);
        return false;
    }
    if (m_swipeInProgress) {
        // Finish the old native stream too, before passing along a fresh begin.
        abandonSwipe(false);
        resetSwipe();
        cancelNativeSwipe(time);
    }
    m_swipeInProgress = true;
    m_swipeFingerCount = fingers;
    if (fingers >= 3)
        m_touchpadGestureRecognizer->swipeGestureBegin(fingers);
    return false;
}

bool GestureInputEventFilter::updateSwipe(const QPointF &delta, std::chrono::microseconds time)
{
    Q_UNUSED(time)
    if (KWin::waylandServer() && KWin::waylandServer()->isScreenLocked()) {
        abandonSwipe(true);
        return false;
    }
    if (!m_swipeInProgress || m_swipeFingerCount < 3)
        return false;
    if (m_swipeDiscarded)
        return m_swipeClaimed;

    bool endedPrematurely = false;
    const bool handled = m_touchpadGestureRecognizer->swipeGestureUpdate(delta, endedPrematurely);
    // Buffering initial jitter is tentative. Do not permanently claim a later
    // horizontal stream merely because vertical candidates existed before axis lock.
    m_swipeClaimed = m_swipeClaimed
        || (handled && m_touchpadGestureRecognizer->swipeDirectionDetermined()) || endedPrematurely;
    if (endedPrematurely) {
        m_touchpadGestureRecognizer->swipeGestureEnd();
        m_swipeDiscarded = true;
    }
    return handled || m_swipeClaimed;
}

bool GestureInputEventFilter::finishSwipe(std::chrono::microseconds time, bool cancelled)
{
    if (KWin::waylandServer() && KWin::waylandServer()->isScreenLocked()) {
        abandonSwipe(true);
        return false;
    }
    if (!m_swipeInProgress)
        return false;
    if (!m_swipeDiscarded && m_swipeFingerCount >= 3) {
        if (cancelled)
            m_touchpadGestureRecognizer->swipeGestureCancel();
        else
            m_swipeClaimed = m_touchpadGestureRecognizer->swipeGestureEnd() || m_swipeClaimed;
    }
    const bool claimed = m_swipeClaimed;
    resetSwipe(); // Synthetic cancellation re-enters this filter.
    if (cancelled)
        return false; // The existing cancel event must reach native handlers.
    if (claimed)
        cancelNativeSwipe(time);
    return claimed;
}

#ifdef KWIN_6_5_OR_GREATER
// KWin 6.5+ event-based API implementations

bool GestureInputEventFilter::holdGestureBegin(KWin::PointerHoldGestureBeginEvent *event)
{
#ifndef KWIN_6_2_OR_GREATER
    if (KWin::waylandServer()->isScreenLocked())
        return false;
#endif

    m_touchpadGestureFingerCount = event->fingerCount;
    m_touchpadGestureRecognizer->holdGestureBegin(event->fingerCount);
    m_touchpadHoldGestureTimer.start(1);
    return false;
}

void GestureInputEventFilter::holdGestureUpdate(const qreal &delta)
{
#ifndef KWIN_6_2_OR_GREATER
    if (KWin::waylandServer()->isScreenLocked())
        return;
#endif

    auto endedPrematurely = false;
    m_touchpadGestureRecognizer->holdGestureUpdate(delta, endedPrematurely);
    if (!endedPrematurely)
        return;

    // TODO proper time
    KWin::PointerHoldGestureEndEvent endEvent{std::chrono::microseconds(0)};
    holdGestureEnd(&endEvent);
}

bool GestureInputEventFilter::holdGestureEnd(KWin::PointerHoldGestureEndEvent *event)
{
#ifndef KWIN_6_2_OR_GREATER
    if (KWin::waylandServer()->isScreenLocked())
        return false;
#endif

    m_touchpadHoldGestureTimer.stop();

    if (m_touchpadGestureFingerCount >= 3 && m_touchpadGestureRecognizer->holdGestureEnd()) {
        KWin::PointerHoldGestureCancelEvent cancelEvent{event->time};
        KWin::input()->processSpies(&KWin::InputEventSpy::holdGestureCancelled, &cancelEvent);
        KWin::input()->processFilters(&KWin::InputEventFilter::holdGestureCancelled, &cancelEvent);
        return true;
    }

    m_touchpadGestureFingerCount = 0;
    return false;
}

bool GestureInputEventFilter::holdGestureCancelled(KWin::PointerHoldGestureCancelEvent *event)
{
#ifndef KWIN_6_2_OR_GREATER
    if (KWin::waylandServer()->isScreenLocked())
        return false;
#endif

    m_touchpadHoldGestureTimer.stop();

    if (m_touchpadGestureFingerCount >= 2)
        m_touchpadGestureRecognizer->holdGestureCancel();

    return false;
}

bool GestureInputEventFilter::swipeGestureBegin(KWin::PointerSwipeGestureBeginEvent *event)
{
    return beginSwipe(event->fingerCount, event->time);
}

bool GestureInputEventFilter::swipeGestureUpdate(KWin::PointerSwipeGestureUpdateEvent *event)
{
    return updateSwipe(event->delta, event->time);
}

bool GestureInputEventFilter::swipeGestureEnd(KWin::PointerSwipeGestureEndEvent *event)
{
    return finishSwipe(event->time, false);
}

bool GestureInputEventFilter::swipeGestureCancelled(KWin::PointerSwipeGestureCancelEvent *event)
{
    return finishSwipe(event->time, true);
}

bool GestureInputEventFilter::pinchGestureBegin(KWin::PointerPinchGestureBeginEvent *event)
{
#ifndef KWIN_6_2_OR_GREATER
    if (KWin::waylandServer()->isScreenLocked())
        return false;
#endif

    m_touchpadGestureFingerCount = event->fingerCount;
    if (m_touchpadGestureFingerCount >= 2)
        m_touchpadGestureRecognizer->pinchGestureBegin(event->fingerCount);

    return false;
}

bool GestureInputEventFilter::pinchGestureUpdate(KWin::PointerPinchGestureUpdateEvent *event)
{
#ifndef KWIN_6_2_OR_GREATER
    if (KWin::waylandServer()->isScreenLocked())
        return false;
#endif

    if (m_touchpadGestureFingerCount < 2)
        return false;

    auto endedPrematurely = false;
    const auto filter = m_touchpadGestureRecognizer->pinchGestureUpdate(event->scale, event->angleDelta, event->delta, endedPrematurely);
    if (endedPrematurely) {
        KWin::PointerPinchGestureEndEvent endEvent{event->time};
        pinchGestureEnd(&endEvent);
        return true;
    }

    return filter;
}

bool GestureInputEventFilter::pinchGestureEnd(KWin::PointerPinchGestureEndEvent *event)
{
#ifndef KWIN_6_2_OR_GREATER
    if (KWin::waylandServer()->isScreenLocked())
        return false;
#endif

    if (m_touchpadGestureFingerCount >= 2 && m_touchpadGestureRecognizer->pinchGestureEnd()) {
        KWin::PointerPinchGestureCancelEvent cancelEvent{event->time};
        KWin::input()->processSpies(&KWin::InputEventSpy::pinchGestureCancelled, &cancelEvent);
        KWin::input()->processFilters(&KWin::InputEventFilter::pinchGestureCancelled, &cancelEvent);
        return true;
    }

    m_touchpadGestureFingerCount = 0;
    return false;
}

bool GestureInputEventFilter::pinchGestureCancelled(KWin::PointerPinchGestureCancelEvent *event)
{
#ifndef KWIN_6_2_OR_GREATER
    if (KWin::waylandServer()->isScreenLocked())
        return false;
#endif

    if (m_touchpadGestureFingerCount >= 2)
        m_touchpadGestureRecognizer->pinchGestureCancel();

    return false;
}

#else
// Legacy KWin < 6.5 API implementations

bool GestureInputEventFilter::holdGestureBegin(int fingerCount, std::chrono::microseconds time)
{
    Q_UNUSED(time)

#ifndef KWIN_6_2_OR_GREATER
    if (KWin::waylandServer()->isScreenLocked())
        return false;
#endif

    m_touchpadGestureFingerCount = fingerCount;
    m_touchpadGestureRecognizer->holdGestureBegin(fingerCount);
    m_touchpadHoldGestureTimer.start(1);
    return false;
}

void GestureInputEventFilter::holdGestureUpdate(const qreal &delta)
{
#ifndef KWIN_6_2_OR_GREATER
    if (KWin::waylandServer()->isScreenLocked())
        return;
#endif

    auto endedPrematurely = false;
    m_touchpadGestureRecognizer->holdGestureUpdate(delta, endedPrematurely);
    if (!endedPrematurely)
        return;

    // TODO proper time
    holdGestureEnd(std::chrono::microseconds(0));
}

bool GestureInputEventFilter::holdGestureEnd(std::chrono::microseconds time)
{
    Q_UNUSED(time)

    m_touchpadHoldGestureTimer.stop();

#ifndef KWIN_6_2_OR_GREATER
    if (KWin::waylandServer()->isScreenLocked())
        return false;
#endif

    if (m_touchpadGestureFingerCount >= 3 && m_touchpadGestureRecognizer->holdGestureEnd()) {
        KWin::input()->processSpies([time](KWin::InputEventSpy *spy) {
            spy->holdGestureCancelled(time);
        });
        KWin::input()->processFilters([time](KWin::InputEventFilter *filter) {
            return filter->holdGestureCancelled(time);
        });
        return true;
    }

    m_touchpadGestureFingerCount = 0;
    return false;
}

bool GestureInputEventFilter::holdGestureCancelled(std::chrono::microseconds time)
{
    Q_UNUSED(time)

    m_touchpadHoldGestureTimer.stop();

#ifndef KWIN_6_2_OR_GREATER
    if (KWin::waylandServer()->isScreenLocked())
        return false;
#endif

    if (m_touchpadGestureFingerCount >= 2)
        m_touchpadGestureRecognizer->holdGestureCancel();

    return false;
}

bool GestureInputEventFilter::swipeGestureBegin(int fingerCount, std::chrono::microseconds time)
{
    return beginSwipe(fingerCount, time);
}

bool GestureInputEventFilter::swipeGestureUpdate(const QPointF &delta, std::chrono::microseconds time)
{
    return updateSwipe(delta, time);
}

bool GestureInputEventFilter::swipeGestureEnd(std::chrono::microseconds time)
{
    return finishSwipe(time, false);
}

bool GestureInputEventFilter::swipeGestureCancelled(std::chrono::microseconds time)
{
    return finishSwipe(time, true);
}

bool GestureInputEventFilter::pinchGestureBegin(int fingerCount, std::chrono::microseconds time)
{
    Q_UNUSED(time)

#ifndef KWIN_6_2_OR_GREATER
    if (KWin::waylandServer()->isScreenLocked())
        return false;
#endif

    m_touchpadGestureFingerCount = fingerCount;
    if (m_touchpadGestureFingerCount >= 2)
        m_touchpadGestureRecognizer->pinchGestureBegin(fingerCount);

    return false;
}

bool GestureInputEventFilter::pinchGestureUpdate(qreal scale, qreal angleDelta, const QPointF &delta, std::chrono::microseconds time)
{
    Q_UNUSED(time)

#ifndef KWIN_6_2_OR_GREATER
    if (KWin::waylandServer()->isScreenLocked())
        return false;
#endif

    if (m_touchpadGestureFingerCount < 2)
        return false;

    auto endedPrematurely = false;
    const auto filter = m_touchpadGestureRecognizer->pinchGestureUpdate(scale, angleDelta, delta, endedPrematurely);
    if (endedPrematurely) {
        pinchGestureEnd(time);
        return true;
    }

    return filter;
}

bool GestureInputEventFilter::pinchGestureEnd(std::chrono::microseconds time)
{
    Q_UNUSED(time)

#ifndef KWIN_6_2_OR_GREATER
    if (KWin::waylandServer()->isScreenLocked())
        return false;
#endif

    if (m_touchpadGestureFingerCount >= 2 && m_touchpadGestureRecognizer->pinchGestureEnd()) {
        KWin::input()->processSpies([time](KWin::InputEventSpy *spy) {
            spy->pinchGestureCancelled(time);
        });
        KWin::input()->processFilters([time](KWin::InputEventFilter *filter) {
            return filter->pinchGestureCancelled(time);
        });
        return true;
    }

    m_touchpadGestureFingerCount = 0;
    return false;
}

bool GestureInputEventFilter::pinchGestureCancelled(std::chrono::microseconds time)
{
    Q_UNUSED(time)

#ifndef KWIN_6_2_OR_GREATER
    if (KWin::waylandServer()->isScreenLocked())
        return false;
#endif

    if (m_touchpadGestureFingerCount >= 2)
        m_touchpadGestureRecognizer->pinchGestureCancel();

    return false;
}

#endif

#include "moc_inputfilter.cpp"
