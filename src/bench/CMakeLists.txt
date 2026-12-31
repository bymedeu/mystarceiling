find_package(benchmark 1.10.0 EXACT CONFIG REQUIRED)
find_package(tomlplusplus CONFIG REQUIRED)
find_package(nlohmann_json 3.12.0 EXACT CONFIG REQUIRED)
find_package(ZLIB REQUIRED)

set(msc_identity_dir "${CMAKE_CURRENT_BINARY_DIR}/identity")
file(MAKE_DIRECTORY "${msc_identity_dir}")
file(GENERATE OUTPUT "${msc_identity_dir}/settings-$<CONFIG>-$<COMPILE_LANGUAGE>.cmake" CONTENT
"set(MSC_ID_COMPILER [==[${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}]==])
set(MSC_ID_BUILD_TYPE [==[$<CONFIG>]==])
set(MSC_ID_FLAGS [==[${CMAKE_CXX_FLAGS} $<$<CONFIG:Release>:${CMAKE_CXX_FLAGS_RELEASE}>$<$<CONFIG:Debug>:${CMAKE_CXX_FLAGS_DEBUG}>$<$<CONFIG:RelWithDebInfo>:${CMAKE_CXX_FLAGS_RELWITHDEBINFO}> $<JOIN:$<TARGET_PROPERTY:mystarceiling_bench_support,COMPILE_OPTIONS>, >]==])
set(MSC_ID_CORE_OPTIONS [==[$<JOIN:$<TARGET_PROPERTY:mystarceiling_core,COMPILE_OPTIONS>, >]==])
set(MSC_ID_RENDER_OPTIONS [==[$<JOIN:$<TARGET_PROPERTY:mystarceiling_renderer_gl,COMPILE_OPTIONS>, >]==])
set(MSC_ID_CXX_STANDARD [==[${CMAKE_CXX_STANDARD}]==])
set(MSC_ID_CXX_EXTENSIONS [==[${CMAKE_CXX_EXTENSIONS}]==])
set(MSC_ID_SANITIZERS [==[${MSC_ENABLE_SANITIZERS}]==])
" TARGET mystarceiling_bench_support)
add_custom_target(msc_bench_identity
    COMMAND ${CMAKE_COMMAND}
        "-DMSC_ID_SOURCE=${PROJECT_SOURCE_DIR}"
        "-DMSC_ID_SETTINGS=${msc_identity_dir}/settings-$<CONFIG>-CXX.cmake"
        "-DMSC_ID_HEADER=${msc_identity_dir}/bench_build_identity.hh"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/identity.cmake"
    BYPRODUCTS "${msc_identity_dir}/bench_build_identity.hh"
    VERBATIM)

add_library(mystarceiling_bench_support STATIC
    options.cc flag_validation.cc fixtures.cc gpu.cc gpu_passes.cc cpu_cases.cc gpu_cases.cc
    report.cc console.cc publish.cc identity.cc invocation.cc progress.cc progress_model.cc selection.cc)
target_sources(mystarceiling_bench_support PRIVATE
    gpu_kernels.cc gpu_kernels_sources.cc gpu_kernels_reference.cc gpu_kernels_cases.cc
    gpu_lighting.cc
    render_workloads.cc render_workloads_budget.cc
    startup.cc startup_clock.cc startup_budget.cc startup_counters.cc
    startup_packing.cc startup_buffer.cc startup_validation.cc
    runtime.cc comparison.cc comparison_case.cc workload.cc workload_config.cc model.cc model_fit.cc model_json.cc legend.cc)
target_sources(mystarceiling_bench_support PRIVATE
    owned_budget.cc owned_cases.cc owned_comparison.cc
    owned_comparison_contract.cc owned_comparison_evidence.cc owned_comparison_metrics.cc
    owned_comparison_workers.cc owned_comparison_memory.cc owned_fixture.cc owned_fixture_stream.cc
    owned_fixture_validation.cc owned_memory.cc owned_memory_proc.cc
    owned_memory_sampler.cc owned_process.cc owned_process_environment.cc
    owned_process_ipc.cc owned_process_protocol.cc owned_process_validation.cc
    owned_replay.cc owned_replay_metadata.cc owned_replay_validation.cc
    owned_report.cc owned_report_summary.cc owned_report_footprint.cc)
add_dependencies(mystarceiling_bench_support msc_bench_identity)
target_include_directories(mystarceiling_bench_support
    PUBLIC "${PROJECT_SOURCE_DIR}/src" "${PROJECT_SOURCE_DIR}/src/render"
    PRIVATE "${msc_identity_dir}")
target_compile_definitions(mystarceiling_bench_support PUBLIC GLFW_INCLUDE_NONE)
target_link_libraries(mystarceiling_bench_support
    PUBLIC benchmark::benchmark mystarceiling_core mystarceiling_renderer_gl
        glfw msc_glad nlohmann_json::nlohmann_json
    PRIVATE mystarceiling_launch tomlplusplus::tomlplusplus ZLIB::ZLIB)

add_executable(mystarceiling_bench main.cc)
set_target_properties(mystarceiling_bench PROPERTIES OUTPUT_NAME msc_bench)
target_link_libraries(mystarceiling_bench PRIVATE mystarceiling_bench_support)
