#include "desktopswipe.h"

namespace libgestures
{

bool DesktopSwipeGestureAction::tryExecute()
{
    if (!GestureAction::tryExecute())
        return false;
    DesktopController::implementation()->requestSwipe(m_direction);
    return true;
}

}
