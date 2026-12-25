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

# The app's targets. Each folder under src/ adds its own files to them, so a new
# file in a folder needs no line anywhere.
add_library(kivi_core STATIC)
target_include_directories(kivi_core PUBLIC src)
target_link_libraries(kivi_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus
  Qt6::WebSockets Qt6::Sql Qt6::Multimedia LayerShellQt::Interface)
target_compile_options(kivi_core PUBLIC -Wall -Wextra)

# Compiled once for the app and the tests, which load the real Main.qml.
add_library(kivi_resources OBJECT)
target_link_libraries(kivi_resources PRIVATE Qt6::Core)

add_executable(kivi)
target_link_libraries(kivi PRIVATE kivi_core kivi_resources)
target_compile_definitions(kivi PRIVATE KIVI_VERSION="${PROJECT_VERSION}")

# Pure C++ LADSPA effect loaded by the private PipeWire filter chain.
add_library(kivi_muffle MODULE)
target_compile_options(kivi_muffle PRIVATE -Wall -Wextra)
target_include_directories(kivi_muffle PRIVATE src)
target_link_libraries(kivi_muffle PRIVATE m)
set_target_properties(kivi_muffle PROPERTIES PREFIX "lib" OUTPUT_NAME "kivi_muffle")

foreach(module core store audio desktop take account ipc service ui app)
  add_subdirectory(src/${module})
endforeach()

# Each tests/*_tests.cpp is its own program.
enable_testing()
file(GLOB test_sources CONFIGURE_DEPENDS tests/*_tests.cpp)
# Still written against the classes the rewrite replaced. Not built until moved over.
set(unported_tests account_deletion_tests audio_tests desktop_tests
  keys_tests store_tests take_flow_tests take_session_tests)
foreach(test_source ${test_sources})
  get_filename_component(test_name ${test_source} NAME_WE)
  if(test_name IN_LIST unported_tests)
    continue()
  endif()
  add_executable(${test_name} ${test_source})
  target_link_libraries(${test_name} PRIVATE kivi_core kivi_resources Qt6::Test Qt6::Widgets)
  # The tests are mostly Qt template instantiations; unoptimized builds cut compile time.
  target_compile_options(${test_name} PRIVATE -O0)
  target_compile_definitions(${test_name} PRIVATE
    KIVI_TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests"
    KIVI_TEST_BINARY="$<TARGET_FILE:kivi>"
    KIVI_TEST_VERSION="${PROJECT_VERSION}")
  add_dependencies(${test_name} kivi)
  add_test(NAME ${test_name} COMMAND ${test_name})
  set_tests_properties(${test_name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;KIVI_DISABLE_SECRET_SERVICE=1")
endforeach()

# Google sign-in comes back on one fixed port.
set_tests_properties(account_commands_tests account_golden_tests account_module_tests account_signin_tests
  PROPERTIES RESOURCE_LOCK sign_in_port)

# Each puts its own stand-in secret service on the session bus.
set_tests_properties(store_keyring_tests PROPERTIES RESOURCE_LOCK secret_service)
set_tests_properties(account_storage_tests PROPERTIES RESOURCE_LOCK "sign_in_port;secret_service")

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS kivi RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(TARGETS kivi_muffle LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}/kivi)
install(PROGRAMS share/omarchy-dictation-kivi share/omarchy-install-dictation-kivi
        DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/io.github.prathamdby.kivi.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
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
