cmake_minimum_required(VERSION 3.21)
project(kivi VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 DBus WebSockets Sql Test Multimedia Widgets)
find_package(LayerShellQt REQUIRED)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB kivi_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM kivi_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(kivi_core STATIC ${kivi_sources})
target_include_directories(kivi_core PUBLIC src)
target_link_libraries(kivi_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus
  Qt6::WebSockets Qt6::Sql Qt6::Multimedia LayerShellQt::Interface)
target_compile_options(kivi_core PUBLIC -Wall -Wextra)

add_executable(kivi src/main.cpp src/resources.qrc)
target_link_libraries(kivi PRIVATE kivi_core)
target_compile_definitions(kivi PRIVATE KIVI_VERSION="${PROJECT_VERSION}")

# Pure C++ LADSPA effect loaded by the private PipeWire filter chain.
add_library(kivi_muffle MODULE src/muffle_plugin.cpp)
target_compile_options(kivi_muffle PRIVATE -Wall -Wextra)
target_link_libraries(kivi_muffle PRIVATE m)
set_target_properties(kivi_muffle PROPERTIES PREFIX "lib" OUTPUT_NAME "kivi_muffle")

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(kivi_tests tests/kivi_tests.cpp src/resources.qrc)
target_link_libraries(kivi_tests PRIVATE kivi_core Qt6::Test)
# The test file is mostly Qt template instantiations; unoptimized builds cut compile time.
target_compile_options(kivi_tests PRIVATE -O0)
add_test(NAME kivi_tests COMMAND kivi_tests)
set_tests_properties(kivi_tests PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;KIVI_DISABLE_SECRET_SERVICE=1")

# Sends keys to real windows on a headless sway; skipped where that is missing.
add_executable(keys_tests tests/keys_tests.cpp)
target_link_libraries(keys_tests PRIVATE kivi_core Qt6::Test Qt6::Widgets)
target_compile_definitions(keys_tests PRIVATE KIVI_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests")
add_test(NAME keys_tests COMMAND keys_tests)
set_tests_properties(keys_tests PROPERTIES
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
  SKIP_REGULAR_EXPRESSION "SKIP   :")

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS kivi RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(TARGETS kivi_muffle LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/kivi)
install(PROGRAMS share/omarchy-dictation-kivi share/omarchy-install-dictation-kivi
        DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/kivi.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES README.md DESTINATION ${CMAKE_INSTALL_DOCDIR})
foreach(icon_size 16 24 32 48 64 128 256)
  install(FILES share/icons/kivi-${icon_size}.png
          DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${icon_size}x${icon_size}/apps
          RENAME kivi.png)
endforeach()
install(FILES LICENSE NOTICE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/kivi)
install(FILES share/licenses/fonts/OFL-petrona.txt share/licenses/fonts/OFL-spacegrotesk.txt
              share/licenses/fonts/OFL-plusjakartasans.txt
        DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/kivi/fonts)
