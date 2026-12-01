#pragma once

#include "libgestures/actions/action.h"
#include "../mockwindowinfoprovider.h"
#include <QTest>

namespace libgestures
{

class TestAction : public QObject
{
Q_OBJECT
private slots:
    void init();

    void satisfiesConditions_data();
    void satisfiesConditions();

    void beginActionExecutesOnBeginOnly();
    void endActionExecutesAfterUpdates();
    void cancelEventsRespectConfiguredLifecycle();
    void actionThresholdIsResetBetweenGestures();
    void blockingStartsAfterExecutionAndResetsAtBegin();

    void onGestureUpdated_endAction_doesntExecuteAction();
    void onGestureUpdated_repeating_data();
    void onGestureUpdated_repeating();
private:
    std::shared_ptr<Condition> m_satisfiedCondition;
    std::shared_ptr<Condition> m_unsatisfiedCondition;

    std::shared_ptr<GestureAction> m_action;
};

}
