find_package(Qt6 ${QT_MIN_VERSION} REQUIRED COMPONENTS Widgets)
find_package(KWin REQUIRED)
if(KWin_VERSION VERSION_LESS 6.5)
    message(FATAL_ERROR "The synthetic swipe integration driver requires KWin 6.5 or later")
endif()

add_library(kwin_gestures_test_driver MODULE driver.cpp)
target_link_libraries(kwin_gestures_test_driver PRIVATE KWin::kwin Qt6::DBus)
qt_add_executable(testSwipeWindows windows.cpp)
target_link_libraries(testSwipeWindows PRIVATE Qt6::Widgets)
# Deliberately no install rule and no automatic ctest registration: the runner
# starts a private compositor and requires an explicit invocation.
