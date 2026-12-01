#pragma once

#include "gestures/swipedirection.h"
#include <memory>

namespace libgestures
{

enum class DesktopState { Workspace, ShowingDesktop, Overview, Grid, Transition, OtherEffect, Locked, Unavailable };
enum class DesktopOperation { None, ShowDesktop, RestoreWindows, OpenOverview, CloseOverview };

/** Read compositor state at execution time, independently of swipe history. */
class DesktopController
{
public:
    virtual ~DesktopController() = default;
    virtual DesktopState state() const { return DesktopState::Unavailable; }
    virtual void requestSwipe(SwipeDirection direction);

    static DesktopOperation operationForSwipe(DesktopState state, SwipeDirection direction);
    static DesktopController *implementation() { return s_implementation.get(); }
    static void setImplementation(DesktopController *implementation);

protected:
    virtual void perform(DesktopOperation) { }

private:
    static std::unique_ptr<DesktopController> s_implementation;
};

}
