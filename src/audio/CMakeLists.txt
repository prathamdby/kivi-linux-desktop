file(GLOB sources CONFIGURE_DEPENDS *.cpp *.h)
target_sources(kivi_core PRIVATE ${sources})
target_sources(kivi_resources PRIVATE audio.qrc)
# The effect alone, built a second time as the module PipeWire loads.
target_sources(kivi_muffle PRIVATE muffle_plugin.cpp)
set_target_properties(kivi_muffle PROPERTIES LIBRARY_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR})
