#pragma once

#include "libgestures/desktopcontroller.h"
#include <QObject>

class KWinDesktopController : public QObject, public libgestures::DesktopController
{
public:
    libgestures::DesktopState state() const override;
    void requestSwipe(libgestures::SwipeDirection direction) override;

protected:
    void perform(libgestures::DesktopOperation operation) override;
};
