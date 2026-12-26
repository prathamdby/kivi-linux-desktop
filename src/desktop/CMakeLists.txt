file(GLOB_RECURSE sources CONFIGURE_DEPENDS *.cpp *.h)
target_sources(kivi_core PRIVATE ${sources})

enable_language(C)
find_package(PkgConfig REQUIRED)
pkg_check_modules(KIVI_DESKTOP REQUIRED IMPORTED_TARGET GLOBAL
  wayland-client xcb xcb-xtest xcb-shape xcb-keysyms xcb-ewmh xcb-icccm xcb-xfixes xkbcommon xproto)
target_link_libraries(kivi_core PUBLIC PkgConfig::KIVI_DESKTOP)

find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)
pkg_get_variable(WAYLAND_PROTOCOLS_DIR wayland-protocols pkgdatadir)
set(protocol_dir ${CMAKE_CURRENT_BINARY_DIR}/protocols)
file(MAKE_DIRECTORY ${protocol_dir})
add_library(kivi_protocols STATIC)
foreach(xml
    ${WAYLAND_PROTOCOLS_DIR}/staging/ext-data-control/ext-data-control-v1.xml
    ${CMAKE_CURRENT_SOURCE_DIR}/protocols/wlr-data-control-unstable-v1.xml
    ${CMAKE_CURRENT_SOURCE_DIR}/protocols/wlr-foreign-toplevel-management-unstable-v1.xml
    ${CMAKE_CURRENT_SOURCE_DIR}/protocols/wlr-virtual-pointer-unstable-v1.xml)
  get_filename_component(name ${xml} NAME_WE)
  add_custom_command(
    OUTPUT ${protocol_dir}/${name}-client.h ${protocol_dir}/${name}.c
    COMMAND ${WAYLAND_SCANNER} client-header ${xml} ${protocol_dir}/${name}-client.h
    COMMAND ${WAYLAND_SCANNER} private-code ${xml} ${protocol_dir}/${name}.c
    DEPENDS ${xml}
    VERBATIM)
  target_sources(kivi_protocols PRIVATE ${protocol_dir}/${name}.c ${protocol_dir}/${name}-client.h)
endforeach()
target_include_directories(kivi_protocols PUBLIC ${protocol_dir})
target_link_libraries(kivi_protocols PUBLIC PkgConfig::KIVI_DESKTOP)
target_link_libraries(kivi_core PUBLIC kivi_protocols)
