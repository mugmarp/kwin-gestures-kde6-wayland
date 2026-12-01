enable_testing()
find_package(Qt6Test ${QT_MIN_VERSION} REQUIRED)

qt_add_executable(testDesktopSwipe desktop_swipe.cpp)
target_link_libraries(testDesktopSwipe PRIVATE libgestures Qt6::Core Qt6::Test Qt6::DBus yaml-cpp)
add_test(NAME desktop_swipe COMMAND testDesktopSwipe)

add_subdirectory(libgestures)
