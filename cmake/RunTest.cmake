# Runs one test executable in a fresh directory (see cmake/Tests.cmake).
# -DTEST_EXE=<path> -DTEST_WORK_DIR=<dir> [-DTEST_DI=<wav>]
set(args)
if(DEFINED TEST_DI)
    if(NOT EXISTS "${TEST_DI}")
        message("BUZZRIG_TEST_SKIPPED: DI file not found: ${TEST_DI}")
        return()
    endif()
    list(APPEND args "${TEST_DI}")
endif()

file(REMOVE_RECURSE "${TEST_WORK_DIR}")
file(MAKE_DIRECTORY "${TEST_WORK_DIR}/home/Library/Caches" "${TEST_WORK_DIR}/tmp")
execute_process(COMMAND "${TEST_EXE}" ${args} WORKING_DIRECTORY "${TEST_WORK_DIR}" RESULT_VARIABLE result)
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "${TEST_EXE} failed: ${result}")
endif()
