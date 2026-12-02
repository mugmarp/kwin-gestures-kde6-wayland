#include "kwindesktopcontroller.h"

#include "effect/effecthandler.h"
#include "effect/quickeffect.h"
#include "wayland_server.h"
#include "workspace.h"
#include <QQmlComponent>
#include <QTimer>
#include <QVariant>

using namespace libgestures;

DesktopState KWinDesktopController::state() const
{
    if (!KWin::effects || !KWin::workspace())
        return DesktopState::Unavailable;
    // The effects API reports only a completed lock. The input API also covers
    // AcquiringLock, when queued desktop actions must already be suppressed.
    if ((KWin::waylandServer() && KWin::waylandServer()->isScreenLocked())
        || KWin::effects->isScreenLocked())
        return DesktopState::Locked;

    auto *overview = KWin::effects->findEffect(QStringLiteral("overview"));
    auto *active = KWin::effects->activeFullScreenEffect();
    if (active && active != overview)
        return DesktopState::OtherEffect;
    if (active) {
        const auto overviewFactor = active->property("overviewPartialActivationFactor");
        const auto gridFactor = active->property("gridPartialActivationFactor");
        const auto overviewGesture = active->property("overviewGestureInProgress");
        const auto gridGesture = active->property("gridGestureInProgress");
        const auto transitionGesture = active->property("transitionGestureInProgress");
        if (!overviewFactor.isValid() || !gridFactor.isValid() || !overviewGesture.isValid()
            || !gridGesture.isValid() || !transitionGesture.isValid())
            return DesktopState::Unavailable;
        if (overviewGesture.toBool() || gridGesture.toBool() || transitionGesture.toBool())
            return DesktopState::Transition;
        if (overviewFactor.toDouble() == 1.0 && gridFactor.toDouble() == 0.0)
            return DesktopState::Overview;
        if (gridFactor.toDouble() == 1.0 && overviewFactor.toDouble() == 0.0)
            return DesktopState::Grid;
        return DesktopState::Transition;
    }
    // Do not reopen an effect whose views are still being torn down.
    if (overview && overview->isActive())
        return DesktopState::Transition;
    return KWin::workspace()->showingDesktop() ? DesktopState::ShowingDesktop : DesktopState::Workspace;
}

void KWinDesktopController::requestSwipe(SwipeDirection direction)
{
    // Leave input-event dispatch before changing effects. QObject destruction cancels pending work.
    QTimer::singleShot(0, this, [this, direction] {
        DesktopController::requestSwipe(direction);
    });
}

void KWinDesktopController::perform(DesktopOperation operation)
{
    switch (operation) {
    case DesktopOperation::ShowDesktop:
        KWin::workspace()->setShowingDesktop(true);
        break;
    case DesktopOperation::RestoreWindows:
        KWin::workspace()->setShowingDesktop(false);
        break;
    case DesktopOperation::OpenOverview:
    case DesktopOperation::CloseOverview:
        if (auto *overview = KWin::effects->findEffect(QStringLiteral("overview"))) {
            // KWin changes the toggle state before trying to construct its views.
            // Activating while the asynchronous QML delegate is loading can leave
            // it marked active with no views, and later activate() calls won't retry.
            if (operation == DesktopOperation::OpenOverview) {
                if (auto *quick = dynamic_cast<KWin::QuickSceneEffect *>(overview)) {
                    if (!quick->delegate() || !quick->delegate()->isReady()) {
                        qWarning("kwin_gestures: Overview QML is not ready; ignoring swipe");
                        return;
                    }
                }
            }
            const auto method = operation == DesktopOperation::OpenOverview ? "activate" : "deactivate";
            if (!QMetaObject::invokeMethod(overview, method, Qt::DirectConnection))
                qWarning("kwin_gestures: Overview does not expose %s", method);
        } else {
            qWarning("kwin_gestures: Overview is not loaded");
        }
        break;
    case DesktopOperation::None:
        break;
    }
}
