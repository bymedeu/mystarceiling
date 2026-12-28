find_package(GTest CONFIG REQUIRED)
add_executable(mystarceiling_bench_tests
    options_tests.cc fixtures_tests.cc report_tests.cc progress_tests.cc selection_tests.cc gpu_passes_tests.cc)
target_sources(mystarceiling_bench_tests PRIVATE
    workload_tests.cc model_tests.cc legend_tests.cc runtime_tests.cc comparison_tests.cc
    shader_selection_tests.cc gpu_kernels_tests.cc render_workloads_tests.cc
    startup_tests.cc gpu_lighting_tests.cc ../render/appearance_trial_instances_tests.cc
    owned_fixture_tests.cc owned_replay_tests.cc owned_memory_tests.cc owned_process_tests.cc
    owned_report_tests.cc)
target_link_libraries(mystarceiling_bench_tests PRIVATE
    mystarceiling_bench_support GTest::gtest_main)
add_executable(mystarceiling_owned_process_worker owned_process_worker.cc)
target_link_libraries(mystarceiling_owned_process_worker PRIVATE mystarceiling_bench_support)
target_compile_definitions(mystarceiling_bench_tests PRIVATE
    MSC_OWNED_TEST_WORKER="$<TARGET_FILE:mystarceiling_owned_process_worker>")
add_dependencies(mystarceiling_bench_tests mystarceiling_owned_process_worker)
include(GoogleTest)
gtest_discover_tests(mystarceiling_bench_tests TEST_FILTER "-BenchGpu.*:BenchGpuPasses.*:BenchGpuKernels.*:BenchRenderWorkloadsGL.*:BenchStartupGL.*:BenchGpuLighting.*:BenchGpuLightingGL.*:BenchOwnedReplayGL.*")
add_test(NAME BenchCliContract COMMAND ${CMAKE_COMMAND}
    "-DMSC_BENCH_EXECUTABLE=$<TARGET_FILE:mystarceiling_bench>"
    "-DMSC_BENCH_SCRATCH=${CMAKE_CURRENT_BINARY_DIR}/cli-contract"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/cli_contract.cmake")
set_tests_properties(BenchCliContract PROPERTIES TIMEOUT 60)
if(UNIX AND Python_EXECUTABLE)
    add_executable(msc_bench_progress_probe progress_probe.cc)
    target_link_libraries(msc_bench_progress_probe PRIVATE mystarceiling_bench_support)
    add_test(NAME BenchConsolePty COMMAND "${Python_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/console_pty.py"
        "$<TARGET_FILE:mystarceiling_bench>" "$<TARGET_FILE:msc_bench_progress_probe>")
    set_tests_properties(BenchConsolePty PROPERTIES TIMEOUT 60)
endif()
if(MSC_ENABLE_OPENGL_TESTS)
    target_sources(mystarceiling_bench_tests PRIVATE gpu_tests.cc gpu_kernels_gl_tests.cc gpu_lighting_gl_tests.cc
        render_workloads_gl_tests.cc startup_gl_tests.cc owned_replay_gl_tests.cc)
    if(UNIX AND Python_EXECUTABLE)
        add_test(NAME BenchOwnedCliContract COMMAND "${Python_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/owned_cli_contract.py"
            "$<TARGET_FILE:mystarceiling_bench>")
        set_tests_properties(BenchOwnedCliContract PROPERTIES
            LABELS opengl TIMEOUT 180 SKIP_RETURN_CODE 77)
        if(MSC_ENABLE_SANITIZERS AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|i.86)$")
            set_tests_properties(BenchOwnedCliContract PROPERTIES
                ENVIRONMENT "GALLIUM_OVERRIDE_CPU_CAPS=nosse")
        endif()
    endif()
    set(msc_bench_gl_properties LABELS opengl)
    if(MSC_ENABLE_SANITIZERS AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|i.86)$")
        list(APPEND msc_bench_gl_properties ENVIRONMENT "GALLIUM_OVERRIDE_CPU_CAPS=nosse")
    endif()
    gtest_discover_tests(mystarceiling_bench_tests TEST_FILTER "BenchGpu.*:BenchGpuPasses.*:BenchGpuKernels.*:BenchRenderWorkloadsGL.*:BenchStartupGL.*:BenchGpuLighting.*:BenchGpuLightingGL.*:BenchOwnedReplayGL.*"
        PROPERTIES ${msc_bench_gl_properties})
endif()
