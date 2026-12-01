#include "desktopcontroller.h"

namespace libgestures
{

std::unique_ptr<DesktopController> DesktopController::s_implementation = std::make_unique<DesktopController>();

void DesktopController::setImplementation(DesktopController *implementation)
{
    s_implementation.reset(implementation);
}

DesktopOperation DesktopController::operationForSwipe(DesktopState state, SwipeDirection direction)
{
    if (direction == SwipeDirection::Up) {
        if (state == DesktopState::ShowingDesktop)
            return DesktopOperation::RestoreWindows;
        if (state == DesktopState::Workspace)
            return DesktopOperation::OpenOverview;
    } else if (direction == SwipeDirection::Down) {
        if (state == DesktopState::Overview)
            return DesktopOperation::CloseOverview;
        if (state == DesktopState::Workspace)
            return DesktopOperation::ShowDesktop;
    }
    // Repeated requests, grid view and unsafe/unknown states do not toggle anything.
    return DesktopOperation::None;
}

void DesktopController::requestSwipe(SwipeDirection direction)
{
    const auto operation = operationForSwipe(state(), direction);
    if (operation != DesktopOperation::None)
        perform(operation);
}

}
