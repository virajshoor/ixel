cmake_minimum_required(VERSION 3.21)
project(ixel LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 DBus Test Xml PrintSupport Widgets Multimedia)
find_package(ZLIB REQUIRED)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB ixel_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM ixel_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(ixel_core STATIC ${ixel_sources})
target_include_directories(ixel_core PUBLIC src)
target_link_libraries(ixel_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus Qt6::Xml Qt6::PrintSupport Qt6::Widgets Qt6::Multimedia ZLIB::ZLIB)
target_compile_options(ixel_core PUBLIC -Wall -Wextra)

add_executable(ixel src/main.cpp src/resources.qrc)
target_link_libraries(ixel PRIVATE ixel_core)

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(ixel_tests tests/ixel_tests.cpp src/resources.qrc)
target_link_libraries(ixel_tests PRIVATE ixel_core Qt6::Test)
add_test(NAME ixel_tests COMMAND ixel_tests)
set_tests_properties(ixel_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS ixel RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/ixel.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/ixel.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/ixel)
