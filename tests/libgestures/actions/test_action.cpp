#include <QSignalSpy>
#include "test_action.h"

namespace libgestures
{

class TestableAction : public GestureAction
{
public:
    TestableAction() = default;
};

void TestAction::init()
{
    WindowInfoProvider::setImplementation(new MockWindowInfoProvider(WindowInfo("Firefox", "firefox", "firefox", WindowStates())));
    m_satisfiedCondition = std::make_shared<Condition>();
    m_satisfiedCondition->setWindowClass(QRegularExpression("firefox"));
    m_unsatisfiedCondition = std::make_shared<Condition>();
    m_unsatisfiedCondition->setWindowClass(QRegularExpression("does-not-match"));
    m_action = std::make_shared<TestableAction>();
    m_action->setOn(On::Update);
}

void TestAction::satisfiesConditions_data()
{
    QTest::addColumn<std::vector<bool>>("matches");
    QTest::addColumn<bool>("result");

    QTest::newRow("none") << std::vector<bool>{} << true;
    QTest::newRow("one satisfied") << std::vector<bool>{true} << true;
    QTest::newRow("one unsatisfied") << std::vector<bool>{false} << false;
    QTest::newRow("one unsatisfied one satisfied") << std::vector<bool>{false, true} << true;
}

void TestAction::satisfiesConditions()
{
    QFETCH(std::vector<bool>, matches);
    QFETCH(bool, result);

    for (bool matched : matches) {
        m_action->addCondition(matched ? m_satisfiedCondition : m_unsatisfiedCondition);
    }

    QCOMPARE(m_action->satisfiesConditions(), result);
}

void TestAction::beginActionExecutesOnBeginOnly()
{
    m_action->setOn(On::Begin);
    QSignalSpy spy(m_action.get(), &GestureAction::executed);
    Q_EMIT m_action->gestureStarted();
    Q_EMIT m_action->gestureUpdated(10, QPointF());
    Q_EMIT m_action->gestureEnded();
    QCOMPARE(spy.count(), 1);
}

void TestAction::endActionExecutesAfterUpdates()
{
    m_action->setOn(On::End);
    QSignalSpy spy(m_action.get(), &GestureAction::executed);
    Q_EMIT m_action->gestureStarted();
    Q_EMIT m_action->gestureUpdated(10, QPointF());
    QCOMPARE(spy.count(), 0);
    Q_EMIT m_action->gestureEnded();
    QCOMPARE(spy.count(), 1);
}

void TestAction::cancelEventsRespectConfiguredLifecycle()
{
    QSignalSpy spy(m_action.get(), &GestureAction::executed);
    m_action->setOn(On::End);
    Q_EMIT m_action->gestureCancelled();
    QCOMPARE(spy.count(), 0);
    m_action->setOn(On::Cancel);
    Q_EMIT m_action->gestureCancelled();
    QCOMPARE(spy.count(), 1);
    m_action->setOn(On::EndOrCancel);
    Q_EMIT m_action->gestureEnded();
    Q_EMIT m_action->gestureCancelled();
    QCOMPARE(spy.count(), 3);
}

void TestAction::actionThresholdIsResetBetweenGestures()
{
    m_action->setOn(On::End);
    m_action->setThresholds(10, 0);
    QSignalSpy spy(m_action.get(), &GestureAction::executed);
    for (int i = 0; i < 2; ++i) {
        Q_EMIT m_action->gestureStarted();
        Q_EMIT m_action->gestureUpdated(6, QPointF());
        Q_EMIT m_action->gestureEnded();
    }
    QCOMPARE(spy.count(), 0);
    Q_EMIT m_action->gestureStarted();
    Q_EMIT m_action->gestureUpdated(10, QPointF());
    Q_EMIT m_action->gestureEnded();
    QCOMPARE(spy.count(), 1);
}

void TestAction::blockingStartsAfterExecutionAndResetsAtBegin()
{
    m_action->setOn(On::End);
    m_action->setBlockOtherActions(true);
    QVERIFY(!m_action->blocksOtherActions());
    Q_EMIT m_action->gestureEnded();
    QVERIFY(m_action->blocksOtherActions());
    Q_EMIT m_action->gestureStarted();
    QVERIFY(!m_action->blocksOtherActions());
}

void TestAction::onGestureUpdated_endAction_doesntExecuteAction()
{
    m_action->setOn(On::End);
    const QSignalSpy spy(m_action.get(), &GestureAction::executed);
    Q_EMIT m_action->gestureUpdated(1, QPointF());
    QCOMPARE(spy.count(), 0);
}

void TestAction::onGestureUpdated_repeating_data()
{
    QTest::addColumn<int>("interval");
    QTest::addColumn<int>("delta1");
    QTest::addColumn<int>("delta2");
    QTest::addColumn<int>("actionExecutions");

    QTest::newRow("interval equal to delta") << 10 << 10 << 0 << 1;
    QTest::newRow("interval greater than delta") << 10 << 9 << 0 << 0;
    QTest::newRow("interval lesser than delta") << 10 << 11 << 0 << 1;
    QTest::newRow("negative interval positive delta") << -10 << 10 << 0 << 0;
    QTest::newRow("positive interval negative delta") << 10 << -10 << 0 << 0;
    QTest::newRow("multiple executions") << 10 << 55 << 0 << 5;
    QTest::newRow("two deltas") << 10 << 5 << 5 << 1;
    QTest::newRow("direction changed 1") << 10 << 20 << -40 << 2;
    QTest::newRow("direction changed 2") << -10 << -40 << 80 << 4;
}

void TestAction::onGestureUpdated_repeating()
{
    QFETCH(int, interval);
    QFETCH(int, delta1);
    QFETCH(int, delta2);
    QFETCH(int, actionExecutions);

    m_action->setRepeatInterval(interval);
    const QSignalSpy spy(m_action.get(), &GestureAction::executed);

    Q_EMIT m_action->gestureUpdated(delta1, QPointF());
    Q_EMIT m_action->gestureUpdated(delta2, QPointF());

    QCOMPARE(spy.count(), actionExecutions);
}

}

QTEST_GUILESS_MAIN(libgestures::TestAction)
#include "test_action.moc"
