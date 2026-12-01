#include "test_gesture.h"
#include <QSignalSpy>

namespace libgestures
{

void TestGesture::thresholdReached_data()
{
    QTest::addColumn<qreal>("minimum");
    QTest::addColumn<qreal>("maximum");
    QTest::addColumn<qreal>("delta");
    QTest::addColumn<bool>("result");
    QTest::newRow("exact") << qreal(10) << qreal(0) << qreal(10) << true;
    QTest::newRow("greater") << qreal(10) << qreal(0) << qreal(11) << true;
    QTest::newRow("below") << qreal(10) << qreal(0) << qreal(9) << false;
    QTest::newRow("negative movement") << qreal(10) << qreal(0) << qreal(-10) << true;
    QTest::newRow("within range") << qreal(10) << qreal(20) << qreal(15) << true;
    QTest::newRow("over maximum") << qreal(10) << qreal(20) << qreal(21) << false;
    QTest::newRow("unrestricted") << qreal(0) << qreal(0) << qreal(0) << true;
}

void TestGesture::thresholdReached()
{
    QFETCH(qreal, minimum);
    QFETCH(qreal, maximum);
    QFETCH(qreal, delta);
    QFETCH(bool, result);
    auto gesture = std::make_shared<Gesture>();
    gesture->setThresholds(minimum, maximum);
    const QSignalSpy started(gesture.get(), &Gesture::started);
    bool ended = false;
    Q_EMIT gesture->updated(delta, QPointF(), ended);
    QCOMPARE(started.count(), result ? 1 : 0);
}

}

QTEST_GUILESS_MAIN(libgestures::TestGesture)
#include "test_gesture.moc"