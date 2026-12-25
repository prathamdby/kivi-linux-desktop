target_sources(kivi_core PRIVATE cli.cpp)
target_sources(kivi PRIVATE look.cpp main.cpp modules.cpp window.cpp)
set_target_properties(kivi PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR})
