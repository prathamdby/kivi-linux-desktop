target_sources(kivi_core PRIVATE cli.cpp)
target_sources(kivi PRIVATE main.cpp)
set_target_properties(kivi PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${PROJECT_BINARY_DIR})
