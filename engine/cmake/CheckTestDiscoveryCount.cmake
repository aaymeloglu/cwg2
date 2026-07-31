# Guards against a real failure mode: Catch2's catch_discover_tests (via
# CatchAddTests.cmake) captures the test binary's `--list-tests` output as one
# big string and re-escapes it into a CMake list by hand. That hand-rolled
# escaping silently breaks once the cumulative captured text goes
# bracket-unbalanced (e.g. a TEST_CASE name using a half-open interval like
# "[a, b)" with a '[' that's never closed by a ']') -- every test name after
# the break point gets welded into a single bogus CTest entry, and `ctest`
# quietly runs (and reports pass/fail for) far fewer tests than actually exist.
# See engine/tests/combat_morale_test.cpp's predictBreakOutcome rout/retreat-band
# test, whose name used to trigger exactly this.
#
# This script re-derives both counts straight from disk/process output (no
# caching) and fails the build the moment they diverge, so a future offending
# test name is caught at build time instead of silently under-running in CI.
#
# Expected variables:
#   TEST_EXECUTABLE - path to the built test binary
#   BUILD_DIR       - the CMake build directory ctest reads from

if(NOT EXISTS "${TEST_EXECUTABLE}")
  message(FATAL_ERROR "CheckTestDiscoveryCount: test executable '${TEST_EXECUTABLE}' does not exist")
endif()

execute_process(
  COMMAND "${TEST_EXECUTABLE}" --list-tests --verbosity quiet
  OUTPUT_VARIABLE binary_list_output
  RESULT_VARIABLE binary_list_result
)
if(NOT binary_list_result EQUAL 0)
  message(FATAL_ERROR "CheckTestDiscoveryCount: '${TEST_EXECUTABLE} --list-tests' failed (${binary_list_result})")
endif()

# Count non-empty lines: one Catch2 test case per line in --verbosity quiet
# mode. Escape any literal ';' in a test name BEFORE turning newlines into the
# list separator -- same order CatchAddTests.cmake uses -- so a name that
# legitimately contains ';' (there are several) isn't miscounted as two tests.
string(REPLACE ";" "\;" binary_list_output "${binary_list_output}")
string(REPLACE "\n" ";" binary_lines "${binary_list_output}")
set(binary_count 0)
foreach(line ${binary_lines})
  if(NOT line STREQUAL "")
    math(EXPR binary_count "${binary_count}+1")
  endif()
endforeach()

execute_process(
  COMMAND ${CMAKE_CTEST_COMMAND} --test-dir "${BUILD_DIR}" -N
  OUTPUT_VARIABLE ctest_list_output
  RESULT_VARIABLE ctest_list_result
)
if(NOT ctest_list_result EQUAL 0)
  message(FATAL_ERROR "CheckTestDiscoveryCount: 'ctest -N' failed (${ctest_list_result})")
endif()

string(REGEX MATCH "Total Tests: ([0-9]+)" _ "${ctest_list_output}")
if(NOT CMAKE_MATCH_1)
  message(FATAL_ERROR "CheckTestDiscoveryCount: could not parse ctest's 'Total Tests:' line from:\n${ctest_list_output}")
endif()
set(ctest_count "${CMAKE_MATCH_1}")

if(NOT binary_count EQUAL ctest_count)
  message(FATAL_ERROR
    "CheckTestDiscoveryCount: ctest discovered ${ctest_count} test(s) but the "
    "binary itself reports ${binary_count}. This means catch_discover_tests "
    "silently merged two or more test names into one CTest entry -- almost "
    "always because a TEST_CASE (or SECTION) name is bracket-unbalanced "
    "(e.g. a stray '[' or ']', such as a half-open interval like \"[a, b)\"). "
    "Find the offending name (bisect engine/build/*_tests.cmake, or grep test "
    "names for mismatched [ / ] counts) and rewrite it without the unmatched "
    "bracket."
  )
endif()

message(STATUS "CheckTestDiscoveryCount: OK -- ${binary_count} tests, ctest agrees (${ctest_count})")
