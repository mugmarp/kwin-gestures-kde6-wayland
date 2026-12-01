#pragma once

#include "libgestures/condition.h"
#include "mockwindowinfoprovider.h"
#include <QTest>

namespace libgestures
{

static const QString s_windowCaption = "Firefox";
static const QString s_windowClass = "firefox";

class TestCondition : public QObject
{
    Q_OBJECT
private slots:
    void init();

    void isSatisfied_noActiveWindow_returnsFalse();
    void isSatisfied_noSubConditions_returnsTrue();
    void isSatisfied_negatedAndNoSubConditions_returnsTrue();

    void isWindowClassRegexSubConditionSatisfied_subConditionNotSet_returnsTrue();
    void isWindowClassRegexSubConditionSatisfied_negatedAndSubConditionNotSet_returnsTrue();
    void isWindowClassRegexSubConditionSatisfied_data();
    void isWindowClassRegexSubConditionSatisfied();

    void isWindowStateSubConditionSatisfied_subConditionNotSet_returnsTrue();
    void isWindowStateSubConditionSatisfied_negatedAndSubConditionNotSet_returnsTrue();
    void isWindowStateSubConditionSatisfied_data();
    void isWindowStateSubConditionSatisfied();
private:
    const WindowInfo m_normalWindow{s_windowCaption, s_windowClass, s_windowClass, WindowStates()};
    std::shared_ptr<Condition> m_condition;

};

}