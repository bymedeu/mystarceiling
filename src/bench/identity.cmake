include("${MSC_ID_SETTINGS}")
# Git enumerates both tracked and new first-party inputs, honoring ignored builds.
# Hash the contents and relative paths, not timestamps or private absolute paths.
execute_process(COMMAND git ls-files --cached --others --exclude-standard
    WORKING_DIRECTORY "${MSC_ID_SOURCE}" OUTPUT_VARIABLE input_listing
    RESULT_VARIABLE git_status OUTPUT_STRIP_TRAILING_WHITESPACE)
if(NOT git_status EQUAL 0)
    message(FATAL_ERROR "Cannot enumerate benchmark build inputs")
endif()
string(REPLACE "\n" ";" input_files "${input_listing}")
list(SORT input_files)
set(manifest "")
foreach(input IN LISTS input_files)
    if(input MATCHES "^(include/|src/|tests/|profiles/|cmake/|CMakeLists\\.txt$|conan(file\\.txt|\\.lock)$)"
       AND NOT input MATCHES "(^|/)(build[^/]*|CMakeFiles|identity)/"
       AND EXISTS "${MSC_ID_SOURCE}/${input}" AND NOT IS_DIRECTORY "${MSC_ID_SOURCE}/${input}")
        file(SHA256 "${MSC_ID_SOURCE}/${input}" digest)
        string(APPEND manifest "${input}:${digest}\n")
    endif()
endforeach()
string(SHA256 MSC_ID_SOURCE_SHA "${manifest}")
execute_process(COMMAND git rev-parse HEAD WORKING_DIRECTORY "${MSC_ID_SOURCE}"
    OUTPUT_VARIABLE MSC_ID_REVISION OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND git status --porcelain --untracked-files=normal
    WORKING_DIRECTORY "${MSC_ID_SOURCE}" OUTPUT_VARIABLE tree_status COMMAND_ERROR_IS_FATAL ANY)
if(tree_status STREQUAL "")
    set(MSC_ID_DIRTY "false")
else()
    set(MSC_ID_DIRTY "true")
endif()
string(SHA256 MSC_ID_BUILD_SHA "${MSC_ID_SOURCE_SHA};${MSC_ID_COMPILER};${MSC_ID_BUILD_TYPE};${MSC_ID_FLAGS};${MSC_ID_CORE_OPTIONS};${MSC_ID_RENDER_OPTIONS};${MSC_ID_CXX_STANDARD};${MSC_ID_CXX_EXTENSIONS};${MSC_ID_SANITIZERS}")
configure_file("${CMAKE_CURRENT_LIST_DIR}/identity.hh.in" "${MSC_ID_HEADER}" @ONLY)
