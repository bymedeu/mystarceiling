add_subdirectory(core)
add_subdirectory(catalogue)
add_subdirectory(render)
target_sources(mystarceiling_renderer_gl PRIVATE render/appearance_trial_instances.cc)
add_subdirectory(cli)

if(MSC_ENABLE_BENCHMARKS)
    add_subdirectory(bench)
endif()
