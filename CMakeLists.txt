cmake_minimum_required(VERSION 3.21)
project(inknpixels LANGUAGES CXX)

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
file(GLOB inknpixels_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM inknpixels_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(inknpixels_core STATIC ${inknpixels_sources})
target_include_directories(inknpixels_core PUBLIC src)
target_link_libraries(inknpixels_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus Qt6::Xml Qt6::PrintSupport Qt6::Widgets Qt6::Multimedia ZLIB::ZLIB)
target_compile_options(inknpixels_core PUBLIC -Wall -Wextra)

add_executable(inknpixels src/main.cpp src/resources.qrc)
target_link_libraries(inknpixels PRIVATE inknpixels_core)

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(inknpixels_tests tests/inknpixels_tests.cpp src/resources.qrc)
target_link_libraries(inknpixels_tests PRIVATE inknpixels_core Qt6::Test)
add_test(NAME inknpixels_tests COMMAND inknpixels_tests)
set_tests_properties(inknpixels_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS inknpixels RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/inknpixels.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/inknpixels.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/inknpixels)
