file(GLOB sources CONFIGURE_DEPENDS *.cpp *.h)
target_sources(kivi_core PRIVATE ${sources})
add_subdirectory(signup)
