#include "libgestures/desktopcontroller.h"
#include "libgestures/yaml_convert.h"
#include <QtTest>

using namespace libgestures;

class FakeDesktop : public DesktopController
{
public:
    DesktopState current = DesktopState::Workspace;
    std::vector<DesktopOperation> operations;
    DesktopState state() const override { return current; }

protected:
    void perform(DesktopOperation operation) override
    {
        operations.push_back(operation);
        switch (operation) {
        case DesktopOperation::ShowDesktop: current = DesktopState::ShowingDesktop; break;
        case DesktopOperation::RestoreWindows: current = DesktopState::Workspace; break;
        case DesktopOperation::OpenOverview: current = DesktopState::Overview; break;
        case DesktopOperation::CloseOverview: current = DesktopState::Workspace; break;
        case DesktopOperation::None: QFAIL("A no-op must not be dispatched");
        }
    }
};

class TestDesktopSwipe : public QObject
{
    Q_OBJECT
    FakeDesktop *desktop = nullptr;

    static std::shared_ptr<GestureRecognizer> recognizer()
    {
        return YAML::Load(R"(
gestures:
  - type: swipe
    fingers: 3
    direction: up
    threshold: 20
    actions: [ { desktop_swipe: up } ]
  - type: swipe
    fingers: 3
    direction: down
    threshold: 20
    actions: [ { desktop_swipe: down } ]
)").as<std::shared_ptr<GestureRecognizer>>();
    }

    static void swipe(const std::shared_ptr<GestureRecognizer> &recognizer, qreal y, bool cancel = false, uint8_t fingers = 3)
    {
        recognizer->swipeGestureBegin(fingers);
        bool premature = false;
        recognizer->swipeGestureUpdate(QPointF(0, y), premature);
        QVERIFY(!premature);
        if (cancel)
            recognizer->swipeGestureCancel();
        else
            recognizer->swipeGestureEnd();
    }

private Q_SLOTS:
    void init()
    {
        desktop = new FakeDesktop;
        DesktopController::setImplementation(desktop);
    }
    void cleanup() { DesktopController::setImplementation(new DesktopController); }

    void windowsSequenceSelectsExactlyOneOperationPerSwipe()
    {
        auto r = recognizer();
        swipe(r, 40); // Show desktop.
        QCOMPARE(desktop->current, DesktopState::ShowingDesktop);
        swipe(r, -40); // Restore only, not Overview as well.
        QCOMPARE(desktop->current, DesktopState::Workspace);
        swipe(r, -40);
        QCOMPARE(desktop->current, DesktopState::Overview);
        swipe(r, 40); // Exit Overview only, not Show Desktop as well.
        QCOMPARE(desktop->current, DesktopState::Workspace);
        QCOMPARE(desktop->operations, (std::vector<DesktopOperation>{ DesktopOperation::ShowDesktop,
            DesktopOperation::RestoreWindows, DesktopOperation::OpenOverview, DesktopOperation::CloseOverview }));
    }

    void externalChangesAndConfigReloadDoNotDependOnHistory()
    {
        auto r = recognizer();
        desktop->current = DesktopState::ShowingDesktop; // Keyboard/panel action, no previous swipe.
        swipe(r, -40);
        QCOMPARE(desktop->operations.back(), DesktopOperation::RestoreWindows);
        desktop->current = DesktopState::Overview;
        r = recognizer(); // Reload loses recognizer memory; compositor state survives.
        swipe(r, 40);
        QCOMPARE(desktop->operations.back(), DesktopOperation::CloseOverview);
    }

    void stateIsReadWhenTheGestureFinishes()
    {
        auto r = recognizer();
        r->swipeGestureBegin(3);
        bool premature = false;
        r->swipeGestureUpdate(QPointF(0, -40), premature);
        QVERIFY(desktop->operations.empty());
        desktop->current = DesktopState::ShowingDesktop;
        r->swipeGestureEnd();
        QCOMPARE(desktop->operations, std::vector<DesktopOperation>{ DesktopOperation::RestoreWindows });
    }

    void cancelledShortAndDifferentFingerSwipesDoNothing()
    {
        auto r = recognizer();
        swipe(r, 40, true);
        swipe(r, 5);
        swipe(r, 40, false, 4);
        QVERIFY(desktop->operations.empty());
        QCOMPARE(desktop->current, DesktopState::Workspace);
    }

    void guardedStatesDoNotChange()
    {
        auto r = recognizer();
        for (const auto state : { DesktopState::Grid, DesktopState::Transition, DesktopState::OtherEffect,
                                 DesktopState::Locked, DesktopState::Unavailable }) {
            desktop->current = state;
            swipe(r, -40);
            swipe(r, 40);
            QCOMPARE(desktop->current, state);
        }
        QVERIFY(desktop->operations.empty());
    }

    void repeatedRequestsDoNotToggle()
    {
        auto r = recognizer();
        swipe(r, -40);
        swipe(r, -40);
        QCOMPARE(desktop->operations.size(), size_t(1));
        desktop->current = DesktopState::Workspace;
        swipe(r, 40);
        swipe(r, 40);
        QCOMPARE(desktop->operations.size(), size_t(2));
        QCOMPARE(desktop->current, DesktopState::ShowingDesktop);
    }

    void invalidConfigurationIsRejected_data()
    {
        QTest::addColumn<QString>("yaml");
        QTest::newRow("horizontal") << "desktop_swipe: left";
        QTest::newRow("begin") << "desktop_swipe: up\non: begin";
        QTest::newRow("update") << "desktop_swipe: up\non: update";
        QTest::newRow("cancel") << "desktop_swipe: down\non: cancel";
        QTest::newRow("repeat") << "desktop_swipe: down\ninterval: 10";
    }
    void invalidConfigurationIsRejected()
    {
        QFETCH(QString, yaml);
        QVERIFY_EXCEPTION_THROWN(YAML::Load(yaml.toStdString()).as<std::shared_ptr<GestureAction>>(), YAML::Exception);
    }

    void incompatibleGestureIsRejected_data()
    {
        QTest::addColumn<QString>("yaml");
        QTest::newRow("hold") << "type: hold\nfingers: 3\nactions: [{ desktop_swipe: up }]";
        QTest::newRow("opposite direction") << "type: swipe\nfingers: 3\ndirection: down\nactions: [{ desktop_swipe: up }]";
        QTest::newRow("multiple actions") << "type: swipe\nfingers: 3\ndirection: up\nactions: [{ desktop_swipe: up }, { command: true }]";
    }
    void incompatibleGestureIsRejected()
    {
        QFETCH(QString, yaml);
        QVERIFY_EXCEPTION_THROWN(YAML::Load(yaml.toStdString()).as<std::shared_ptr<Gesture>>(), YAML::Exception);
    }

    void overlappingBindingsAreRejected_data()
    {
        QTest::addColumn<QString>("other");
        QTest::newRow("duplicate") << "{type: swipe, fingers: 3, direction: up, actions: [{desktop_swipe: up}]}";
        QTest::newRow("legacy shortcut") << "{type: swipe, fingers: 3, direction: up, actions: [{plasma_shortcut: 'kwin,Overview'}]}";
        QTest::newRow("any direction") << "{type: swipe, fingers: 3, direction: any, actions: []}";
        QTest::newRow("vertical alias") << "{type: swipe, fingers: 3, direction: up_down, actions: []}";
        QTest::newRow("finger range") << "{type: swipe, fingers: 2-4, direction: up, actions: []}";
        QTest::newRow("condition is not exclusion proof") << "{type: swipe, fingers: 3, direction: up, conditions: [{window_class: firefox}], actions: []}";
        QTest::newRow("speed is not exclusion proof") << "{type: swipe, fingers: 3, direction: up, speed: fast, actions: []}";
    }
    void overlappingBindingsAreRejected()
    {
        QFETCH(QString, other);
        const auto desktop = YAML::Load("{type: swipe, fingers: 3, direction: up, actions: [{desktop_swipe: up}]}");
        for (bool reverse : {false, true}) {
            YAML::Node config;
            config["gestures"].push_back(reverse ? YAML::Load(other.toStdString()) : YAML::Clone(desktop));
            config["gestures"].push_back(reverse ? YAML::Clone(desktop) : YAML::Load(other.toStdString()));
            QVERIFY_EXCEPTION_THROWN(config.as<std::shared_ptr<GestureRecognizer>>(), YAML::Exception);
        }
    }

    void nonoverlappingAndLegacyBindingsStillLoad()
    {
        const auto config = YAML::Load(R"(
gestures:
  - {type: swipe, fingers: 3, direction: up, actions: [{desktop_swipe: up}]}
  - {type: swipe, fingers: 3, direction: down, actions: [{desktop_swipe: down}]}
  - {type: swipe, fingers: 4, direction: up, actions: []}
  - {type: swipe, fingers: 3, direction: left_right, actions: []}
  - {type: swipe, fingers: 3, direction: left, actions: []}
)");
        QCOMPARE(config.as<std::shared_ptr<GestureRecognizer>>()->gestures().size(), size_t(5));
    }

    void initialJitterDoesNotDiscardVerticalSwipe_data()
    {
        QTest::addColumn<QPointF>("prelude");
        QTest::newRow("zero") << QPointF(0, 0);
        QTest::newRow("right jitter") << QPointF(.5, 0);
        QTest::newRow("left jitter") << QPointF(-.5, 0);
        QTest::newRow("opposite vertical jitter") << QPointF(0, .5);
        QTest::newRow("diagonal jitter") << QPointF(1, 1);
    }
    void initialJitterDoesNotDiscardVerticalSwipe()
    {
        QFETCH(QPointF, prelude);
        auto r = recognizer();
        r->swipeGestureBegin(3);
        bool ended = false;
        QVERIFY(r->swipeGestureUpdate(prelude, ended));
        QVERIFY(desktop->operations.empty());
        r->swipeGestureUpdate(QPointF(0, -40), ended);
        r->swipeGestureEnd();
        QCOMPARE(desktop->operations, std::vector<DesktopOperation>{DesktopOperation::OpenOverview});
    }

    void smallUpdatesAccumulateAndCancellationResetsCandidates()
    {
        auto r = recognizer();
        bool ended = false;
        r->swipeGestureBegin(3);
        for (int i = 0; i < 20; ++i)
            r->swipeGestureUpdate(QPointF(0, -1), ended);
        QVERIFY(desktop->operations.empty());
        r->swipeGestureEnd();
        QCOMPARE(desktop->operations.size(), size_t(1));
        desktop->current = DesktopState::Workspace;
        r->swipeGestureBegin(3);
        r->swipeGestureUpdate(QPointF(.5, 0), ended);
        r->swipeGestureCancel();
        r->swipeGestureBegin(3);
        r->swipeGestureUpdate(QPointF(0, 40), ended);
        r->swipeGestureEnd();
        QCOMPARE(desktop->operations.back(), DesktopOperation::ShowDesktop);
    }

    void jitterAloneNeverStartsDesktopAction()
    {
        auto r = recognizer();
        bool ended = false;
        r->swipeGestureBegin(3);
        for (int i = 0; i < 30; ++i) {
            r->swipeGestureUpdate(QPointF(.5, -.5), ended);
            r->swipeGestureUpdate(QPointF(-.5, .5), ended);
        }
        r->swipeGestureEnd();
        QVERIFY(desktop->operations.empty());
    }

    void newBeginDiscardsAnUnfinishedSwipe_data()
    {
        QTest::addColumn<int>("fingers");
        QTest::addColumn<double>("delta");
        QTest::newRow("short three-finger") << 3 << 1.0;
        QTest::newRow("short four-finger") << 4 << 1.0;
        QTest::newRow("long four-finger") << 4 << 40.0;
    }
    void newBeginDiscardsAnUnfinishedSwipe()
    {
        QFETCH(int, fingers);
        QFETCH(double, delta);
        auto r = recognizer();
        bool ended = false;
        r->swipeGestureBegin(3);
        r->swipeGestureUpdate(QPointF(0, 40), ended);
        // The previous end/cancel was swallowed upstream, e.g. while locking.
        r->swipeGestureBegin(fingers);
        r->swipeGestureUpdate(QPointF(0, delta), ended);
        r->swipeGestureEnd();
        QVERIFY(desktop->operations.empty());
        swipe(r, -40);
        QCOMPARE(desktop->operations, std::vector<DesktopOperation>{DesktopOperation::OpenOverview});
    }
};

QTEST_GUILESS_MAIN(TestDesktopSwipe)
#include "desktop_swipe.moc"
