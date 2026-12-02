#include "effect/effect.h"
#include "effect/effecthandler.h"
#include "effect/quickeffect.h"
#include "input.h"
#include "input_event.h"
#include "input_event_spy.h"
#include "virtualdesktops.h"
#include "wayland_server.h"
#include "window.h"
#include "workspace.h"
#include <QDBusConnection>
#include <QCoreApplication>
#include <QEvent>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQmlComponent>

class SwipeTestDriver : public KWin::Effect
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.kwin.SwipeTest")
public:
    SwipeTestDriver()
    {
        QDBusConnection::sessionBus().registerObject(QStringLiteral("/SwipeTest"), this, QDBusConnection::ExportAllSlots);
    }
    ~SwipeTestDriver() override
    {
        QDBusConnection::sessionBus().unregisterObject(QStringLiteral("/SwipeTest"));
    }

public Q_SLOTS:
    QString snapshot()
    {
        QJsonObject data;
        data["showingDesktop"] = KWin::workspace()->showingDesktop();
        data["screenLocked"] = KWin::effects->isScreenLocked();
        data["inputLocked"] = KWin::waylandServer()->isScreenLocked();
        data["desktop"] = int(KWin::VirtualDesktopManager::self()->current());
        data["screens"] = int(KWin::effects->screens().size());
        data["activeEffects"] = QJsonArray::fromStringList(KWin::effects->activeEffects());
        auto *overview = KWin::effects->findEffect(QStringLiteral("overview"));
        data["overviewLoaded"] = bool(overview);
        data["overviewOwnsScreen"] = overview && KWin::effects->activeFullScreenEffect() == overview;
        if (overview) {
            if (auto *quick = dynamic_cast<KWin::QuickSceneEffect *>(overview)) {
                data["overviewRunning"] = quick->isRunning();
                if (auto *delegate = quick->delegate()) {
                    data["delegateStatus"] = int(delegate->status());
                    data["delegateErrors"] = delegate->errorString();
                }
            }
            for (const auto *name : {"overviewPartialActivationFactor", "gridPartialActivationFactor", "overviewGestureInProgress",
                                     "transitionGestureInProgress", "gridGestureInProgress", "searchText"})
                data[name] = QJsonValue::fromVariant(overview->property(name));
        }
        QJsonArray windows;
        for (auto *window : KWin::workspace()->windows()) {
            QJsonObject item;
            item["caption"] = window->caption();
            item["minimized"] = window->isMinimized();
            item["lockScreen"] = window->isLockScreen();
            item["hiddenByShowDesktop"] = window->isHiddenByShowDesktop();
            windows.append(item);
        }
        data["windows"] = windows;
        return QString::fromUtf8(QJsonDocument(data).toJson(QJsonDocument::Compact));
    }

    void swipe(int fingers, double x, double y, bool cancelled)
    {
        beginSwipe(fingers);
        for (int i = 0; i < 10; ++i)
            updateSwipe(x / 10, y / 10);
        finishSwipe(cancelled);
    }

    void beginSwipe(int fingers)
    {
        KWin::PointerSwipeGestureBeginEvent begin{fingers, timestamp()};
        KWin::input()->processSpies(&KWin::InputEventSpy::swipeGestureBegin, &begin);
        KWin::input()->processFilters(&KWin::InputEventFilter::swipeGestureBegin, &begin);
    }

    void updateSwipe(double x, double y)
    {
        KWin::PointerSwipeGestureUpdateEvent update{QPointF(x, y), timestamp()};
        KWin::input()->processSpies(&KWin::InputEventSpy::swipeGestureUpdate, &update);
        KWin::input()->processFilters(&KWin::InputEventFilter::swipeGestureUpdate, &update);
    }

    void finishSwipe(bool cancelled)
    {
        if (cancelled) {
            KWin::PointerSwipeGestureCancelEvent end{timestamp()};
            KWin::input()->processSpies(&KWin::InputEventSpy::swipeGestureCancelled, &end);
            KWin::input()->processFilters(&KWin::InputEventFilter::swipeGestureCancelled, &end);
        } else {
            KWin::PointerSwipeGestureEndEvent end{timestamp()};
            KWin::input()->processSpies(&KWin::InputEventSpy::swipeGestureEnd, &end);
            KWin::input()->processFilters(&KWin::InputEventFilter::swipeGestureEnd, &end);
        }
    }

    void setShowingDesktop(bool value) { KWin::workspace()->setShowingDesktop(value); }

    bool setOverview(bool value)
    {
        auto *effect = KWin::effects->findEffect(QStringLiteral("overview"));
        return effect && QMetaObject::invokeMethod(effect, value ? "activate" : "deactivate", Qt::DirectConnection);
    }

    bool setSearch(const QString &text)
    {
        auto *effect = KWin::effects->findEffect(QStringLiteral("overview"));
        return effect && effect->setProperty("searchText", text);
    }

    bool minimizeWindow(const QString &caption)
    {
        for (auto *window : KWin::workspace()->windows()) {
            if (window->caption() == caption) {
                window->setMinimized(true);
                return true;
            }
        }
        return false;
    }

    void swipeThenUnload()
    {
        // Cancel the candidate's queued desktop operation before it can run.
        swipe(3, 0, 400, false);
        KWin::effects->unloadEffect(QStringLiteral("kwin_gestures"));
    }

    void swipeThenShowDesktop()
    {
        swipe(3, 0, -400, false);
        KWin::workspace()->setShowingDesktop(true);
    }

    bool lockScreen()
    {
        // Require the private system bus too: KSldApp must not update the real
        // logind session's locked hint while this test is running.
        if (qEnvironmentVariableIsEmpty("DBUS_SYSTEM_BUS_ADDRESS")
            || qgetenv("DBUS_SYSTEM_BUS_ADDRESS") != qgetenv("DBUS_SESSION_BUS_ADDRESS"))
            return false;
        auto *locker = QDBusConnection::sessionBus().objectRegisteredAt(QStringLiteral("/ScreenSaver"));
        return locker && QMetaObject::invokeMethod(locker, "Lock", Qt::DirectConnection)
            && KWin::waylandServer()->isScreenLocked();
    }

    QString swipeThenLock()
    {
        if (qEnvironmentVariableIsEmpty("DBUS_SYSTEM_BUS_ADDRESS")
            || qgetenv("DBUS_SYSTEM_BUS_ADDRESS") != qgetenv("DBUS_SESSION_BUS_ADDRESS"))
            return QStringLiteral("{}");
        swipe(3, 0, 400, false);
        QJsonObject result;
        result["lockAccepted"] = lockScreen();
        result["beforeDispatch"] = QJsonDocument::fromJson(snapshot().toUtf8()).object();
        // Run the queued zero-timer operation while native lock acquisition is
        // active, before greeter I/O can complete or fail. This schedules real
        // plugin work; it does not fake or override either KWin lock state.
        QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
        result["afterDispatch"] = QJsonDocument::fromJson(snapshot().toUtf8()).object();
        swipe(3, 0, -400, false);
        swipe(3, 0, 400, false);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::MetaCall);
        result["afterLockedInput"] = QJsonDocument::fromJson(snapshot().toUtf8()).object();
        return QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact));
    }

    bool invalidateOverviewDelegate()
    {
        auto *quick = dynamic_cast<KWin::QuickSceneEffect *>(KWin::effects->findEffect(QStringLiteral("overview")));
        if (!quick || !quick->delegate() || quick->isRunning())
            return false;
        quick->delegate()->setData("invalid QML for readiness guard test", QUrl());
        return !quick->delegate()->isReady();
    }

private:
    static std::chrono::microseconds timestamp()
    {
        return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch());
    }
};

KWIN_EFFECT_FACTORY_SUPPORTED_ENABLED(SwipeTestDriver, "metadata.json",
    return qEnvironmentVariable("KWIN_GESTURES_INTEGRATION_TEST") == QStringLiteral("1");,
    return false;)

#include "driver.moc"
