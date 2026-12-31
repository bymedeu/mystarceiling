cmake_minimum_required(VERSION 3.25)

project(MyStarCeiling
        VERSION 0.0.1
        LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 26)
set(CMAKE_CXX_STANDARD_REQUIRED True)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(MSC_ENABLE_SANITIZERS "Enable first-party AddressSanitizer and UBSan" OFF)
if(MSC_ENABLE_SANITIZERS AND NOT CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang)$")
    message(FATAL_ERROR "MSC_ENABLE_SANITIZERS requires GCC or Clang")
endif()

if(NOT MSC_ENABLE_SANITIZERS)
    add_custom_target(copy_compile_commands ALL
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_BINARY_DIR}/compile_commands.json
            ${CMAKE_SOURCE_DIR}/compile_commands.json
    )
endif()

option(MSC_ENABLE_TESTS "Enable testing" ON)
option(MSC_ENABLE_BENCHMARKS "Build the developer Google Benchmark executable" OFF)
option(MSC_ENABLE_COVERAGE "Instrument first-party correctness runs for gcovr" OFF)
if(MSC_ENABLE_COVERAGE AND (MSC_ENABLE_SANITIZERS OR NOT CMAKE_CXX_COMPILER_ID STREQUAL "GNU"))
    message(FATAL_ERROR "Coverage requires a separate GCC build without sanitizers")
endif()

add_subdirectory(src)

if(MSC_ENABLE_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# Apply project checks only to first-party targets, never fetched dependencies.
option(MSC_WARNINGS_AS_ERRORS "Treat first-party warnings as errors" OFF)
if(MSC_ENABLE_SANITIZERS)
    set(msc_runtime_directory "${PROJECT_SOURCE_DIR}/bin/sanitizers")
elseif(MSC_ENABLE_COVERAGE)
    set(msc_runtime_directory "${PROJECT_SOURCE_DIR}/bin/coverage")
else()
    set(msc_runtime_directory
        "${PROJECT_SOURCE_DIR}/bin/$<IF:$<BOOL:$<CONFIG>>,$<LOWER_CASE:$<CONFIG>>,debug>")
endif()
foreach(msc_target IN ITEMS mystarceiling_core mystarceiling_catalogue
            mystarceiling_view_scene mystarceiling_launch mystarceiling_cli mystarceiling_renderer_gl
            mystarceiling_tests mystarceiling_opengl_tests
            mystarceiling_bench_support mystarceiling_bench mystarceiling_bench_tests
            msc_bench_progress_probe mystarceiling_owned_process_worker)
    if(TARGET ${msc_target})
        get_target_property(msc_target_type ${msc_target} TYPE)
        if(msc_target_type STREQUAL "EXECUTABLE")
            set_target_properties(${msc_target} PROPERTIES
                RUNTIME_OUTPUT_DIRECTORY "${msc_runtime_directory}")
        endif()
        if(MSC_WARNINGS_AS_ERRORS)
            target_compile_options(${msc_target} PRIVATE
                "$<$<COMPILE_LANG_AND_ID:CXX,GNU,Clang>:-Wall;-Wextra;-Werror>")
        endif()
        if(MSC_ENABLE_SANITIZERS)
            target_compile_options(${msc_target} PRIVATE
                -fsanitize=address,undefined -fno-sanitize-recover=all
                -fno-omit-frame-pointer -g)
            target_link_options(${msc_target} PRIVATE
                -fsanitize=address,undefined -fno-sanitize-recover=all)
        endif()
        if(MSC_ENABLE_COVERAGE)
            target_compile_options(${msc_target} PRIVATE --coverage -O0 -g)
            target_link_options(${msc_target} PRIVATE --coverage)
        endif()
    endif()
endforeach()
