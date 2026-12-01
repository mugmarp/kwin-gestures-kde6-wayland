#include "effect/effect.h"
#include "effect/effecthandler.h"
#include "effect/quickeffect.h"
#include "input.h"
#include "input_event.h"
#include "input_event_spy.h"
#include "virtualdesktops.h"
#include "window.h"
#include "workspace.h"
#include <QDBusConnection>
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
            item["hiddenByShowDesktop"] = window->isHiddenByShowDesktop();
            windows.append(item);
        }
        data["windows"] = windows;
        return QString::fromUtf8(QJsonDocument(data).toJson(QJsonDocument::Compact));
    }

    void swipe(int fingers, double x, double y, bool cancelled)
    {
        const auto time = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch());
        KWin::PointerSwipeGestureBeginEvent begin{fingers, time};
        KWin::input()->processSpies(&KWin::InputEventSpy::swipeGestureBegin, &begin);
        KWin::input()->processFilters(&KWin::InputEventFilter::swipeGestureBegin, &begin);
        for (int i = 0; i < 10; ++i) {
            KWin::PointerSwipeGestureUpdateEvent update{QPointF(x / 10, y / 10), time + std::chrono::milliseconds(i + 1)};
            KWin::input()->processSpies(&KWin::InputEventSpy::swipeGestureUpdate, &update);
            KWin::input()->processFilters(&KWin::InputEventFilter::swipeGestureUpdate, &update);
        }
        if (cancelled) {
            KWin::PointerSwipeGestureCancelEvent end{time + std::chrono::milliseconds(11)};
            KWin::input()->processSpies(&KWin::InputEventSpy::swipeGestureCancelled, &end);
            KWin::input()->processFilters(&KWin::InputEventFilter::swipeGestureCancelled, &end);
        } else {
            KWin::PointerSwipeGestureEndEvent end{time + std::chrono::milliseconds(11)};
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

    bool invalidateOverviewDelegate()
    {
        auto *quick = dynamic_cast<KWin::QuickSceneEffect *>(KWin::effects->findEffect(QStringLiteral("overview")));
        if (!quick || !quick->delegate() || quick->isRunning())
            return false;
        quick->delegate()->setData("invalid QML for readiness guard test", QUrl());
        return !quick->delegate()->isReady();
    }
};

KWIN_EFFECT_FACTORY_SUPPORTED_ENABLED(SwipeTestDriver, "metadata.json",
    return qEnvironmentVariable("KWIN_GESTURES_INTEGRATION_TEST") == QStringLiteral("1");,
    return false;)

#include "driver.moc"
