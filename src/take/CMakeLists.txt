file(GLOB sources CONFIGURE_DEPENDS *.cpp *.h)
target_sources(kivi_core PRIVATE ${sources})
file(GLOB sources CONFIGURE_DEPENDS heykivi/*.cpp heykivi/*.h)
target_sources(kivi_core PRIVATE ${sources})
