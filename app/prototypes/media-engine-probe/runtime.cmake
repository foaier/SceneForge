add_executable(SceneForgeRuntimeProbe runtimemain.cpp processmetrics.cpp processmetrics.h
    filechecks.cpp audiochecks.cpp)
target_include_directories(SceneForgeRuntimeProbe SYSTEM PRIVATE "${MLT_SOURCE}/src"
    "${MLT_SOURCE}/src/mlt++" "${MLT_BUILD}/src/framework")
target_link_libraries(SceneForgeRuntimeProbe PRIVATE probe_mlt++ probe_mlt Qt6::Core psapi)
target_compile_options(SceneForgeRuntimeProbe PRIVATE -Wall -Wextra -Wpedantic -Werror)
