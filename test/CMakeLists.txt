# MMgr - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
# SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
#
# Sets up Unity and the harness, then passes off. Every suite declares itself in its own directory.
# Adding one is a new directory plus a line in its parent, and nothing central has to be retained in
# step - the same rule src/ follows.
#
#   unit/<module>/test_<name>/   one per translation unit, mirroring src/<module>/
#   integration/test_<name>/     cross translation unit, and combination logic
#   interop/test_<name>/         this library against another implementation
#   environment/test_<env>/      one per entry in MMGR_ENVIRONMENTS, asserting that environment's
#                                widths, and built in that one only
#
# The one structural feature worth naming is the environment loop inside mmgr_add_suite: a suite is
# built and registered once per environment, against that environment's own library targets. A
# defect that only shows at a 16-bit word fails a run here.

include(FetchContent)

FetchContent_Declare(
    unity
    GIT_REPOSITORY https://github.com/ThrowTheSwitch/Unity.git
    GIT_TAG        v2.6.1
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(unity)

set(MMGR_UNITY_RB "${unity_SOURCE_DIR}/auto/generate_test_runner.rb")

find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(MMGR_HARNESS "${CMAKE_CURRENT_SOURCE_DIR}/harness.py")
set(MMGR_TEST_ROOT "${CMAKE_CURRENT_SOURCE_DIR}")

include(MMgrSuite)

set_property(GLOBAL PROPERTY MMGR_SUITES_BUILT "")
set_property(GLOBAL PROPERTY MMGR_SUITES_SKIPPED "")

add_subdirectory(unit)
add_subdirectory(accuracy)
add_subdirectory(environment)
add_subdirectory(integration)
add_subdirectory(interop)
add_subdirectory(stress)
add_subdirectory(fuzz)

# The settings check: two translation units with no definition of a tunable, and the header of
# support/settings on their include path. Each reaches MMgr through one of the two headers that read
# mmgr_settings.h. The build stops where either header does not read it.
add_library(mmgr_settings_header OBJECT
    "${CMAKE_CURRENT_SOURCE_DIR}/support/settings/settings_by_mmgr.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/support/settings/settings_by_config.c")
target_include_directories(mmgr_settings_header PRIVATE
    "${PROJECT_SOURCE_DIR}/include" "${PROJECT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}/support/settings")
target_link_libraries(mmgr_settings_header PRIVATE embedded_types::embedded_types)

# The call checks: the compiler must stop each wrong call of support/call_checks with the message of its pointer, and
# must take the correct calls at every level. A test runs the compiler alone, and links and runs nothing.
#
# The tests take the flags of the build without those of a coverage build. The header coverage_inline.h removes
# always_inline from EMBED_INLINE, and the compiler then does not see at the call which pointer is not set.
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    string(REGEX REPLACE "-include +[^ ]*coverage_inline\\.h\"?|--coverage" "" MMGR_CALL_CHECKS_FLAGS "${CMAKE_C_FLAGS}")
    separate_arguments(MMGR_CALL_CHECKS_FLAGS UNIX_COMMAND "${MMGR_CALL_CHECKS_FLAGS}")
    set(MMGR_CALL_CHECKS_COMMAND "${CMAKE_C_COMPILER}" ${MMGR_CALL_CHECKS_FLAGS} -std=c11
        "-I${PROJECT_SOURCE_DIR}/include" "-I${PROJECT_SOURCE_DIR}/src"
        "-I$<JOIN:$<TARGET_PROPERTY:embedded_types::embedded_types,INTERFACE_INCLUDE_DIRECTORIES>,$<SEMICOLON>-I>"
        -S "${CMAKE_CURRENT_SOURCE_DIR}/support/call_checks/call_checks.c" -o -)
    foreach(level O0 Og O1 Os O2 O3)
        add_test(NAME call_checks_correct_${level}
            COMMAND ${MMGR_CALL_CHECKS_COMMAND} -${level} -DCALL_CASE=0 COMMAND_EXPAND_LISTS)
    endforeach()
    set(MMGR_CALL_CHECKS_MEMBERS src src other dst src dst other src other)
    # clang at O1 finds a pointer left out only where the call needs one pointer alone
    set(MMGR_CALL_CHECKS_LEVELS Os O2 O3)
    if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
        list(APPEND MMGR_CALL_CHECKS_LEVELS O1)
    endif()
    # clang from version 20 on names the src that a caller left out with no optimizer. Cases 1, 2 and 8 leave it out
    if(CMAKE_C_COMPILER_ID STREQUAL "Clang" AND CMAKE_C_COMPILER_VERSION VERSION_GREATER_EQUAL 20)
        foreach(case 1 2 8)
            add_test(NAME call_checks_names_${case}_O0
                COMMAND ${MMGR_CALL_CHECKS_COMMAND} -O0 -DCALL_CASE=${case} COMMAND_EXPAND_LISTS)
            set_tests_properties(call_checks_names_${case}_O0 PROPERTIES
                PASS_REGULAR_EXPRESSION "field 'src' requires explicit initialization")
        endforeach()
    endif()
    foreach(level ${MMGR_CALL_CHECKS_LEVELS})
        set(case 0)
        foreach(member ${MMGR_CALL_CHECKS_MEMBERS})
            math(EXPR case "${case} + 1")
            add_test(NAME call_checks_stops_${case}_${level}
                COMMAND ${MMGR_CALL_CHECKS_COMMAND} -${level} -DCALL_CASE=${case} COMMAND_EXPAND_LISTS)
            set_tests_properties(call_checks_stops_${case}_${level} PROPERTIES
                PASS_REGULAR_EXPRESSION "error: call to .*\\.${member} is not set")
        endforeach()
    endforeach()
endif()

# Every technical document checked against ASD-STE100 with test/ste_ratchet.tsv, in every suite run as in the hook
add_test(NAME ste COMMAND "${Python3_EXECUTABLE}" "${MMGR_HARNESS}" ste WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}")
set_tests_properties(ste PROPERTIES LABELS "docs")

get_property(MMGR_BUILT GLOBAL PROPERTY MMGR_SUITES_BUILT)
get_property(MMGR_SKIPPED GLOBAL PROPERTY MMGR_SUITES_SKIPPED)

list(LENGTH MMGR_BUILT MMGR_BUILT_COUNT)
if(MMGR_BUILT_COUNT EQUAL 0)
    message(WARNING "MMgr: no test suites were built")
endif()
message(STATUS "MMgr: ${MMGR_BUILT_COUNT} test targets")

if(MMGR_SKIPPED)
    list(LENGTH MMGR_SKIPPED MMGR_SKIPPED_COUNT)
    message(STATUS "MMgr: ${MMGR_SKIPPED_COUNT} suites NOT built, each with the reason:")
    foreach(s ${MMGR_SKIPPED})
        message(STATUS "MMgr:   ${s}")
    endforeach()
endif()
