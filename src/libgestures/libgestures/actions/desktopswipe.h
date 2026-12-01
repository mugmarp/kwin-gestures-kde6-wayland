#pragma once

#include "action.h"
#include "libgestures/desktopcontroller.h"

namespace libgestures
{

class DesktopSwipeGestureAction : public GestureAction
{
public:
    explicit DesktopSwipeGestureAction(SwipeDirection direction) : m_direction(direction) { }
    bool tryExecute() override;

private:
    SwipeDirection m_direction;
};

}
