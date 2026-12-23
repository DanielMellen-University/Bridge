cmake_minimum_required(VERSION 3.16)
project(bridge LANGUAGES C)

# Relic is pinned to one commit. Use an existing checkout with
# -DRELIC_SOURCE_DIR=path, or let FetchContent clone the pinned commit.
set(BRIDGE_RELIC_COMMIT c0759ada29ecb3720e6f0d2469b5c3791b15d02a)

if(RELIC_SOURCE_DIR)
  add_subdirectory(${RELIC_SOURCE_DIR} relic)
else()
  include(FetchContent)
  FetchContent_Declare(relic
    GIT_REPOSITORY https://github.com/DanielMellen-University/Relic.git
    GIT_TAG ${BRIDGE_RELIC_COMMIT})
  FetchContent_MakeAvailable(relic)
endif()

enable_testing()

relic_add_program(bridge src/main.relic)

add_test(NAME bridge_cli
  COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:bridge>
    -DTMP=${CMAKE_CURRENT_BINARY_DIR}/checks -DSRC=${CMAKE_CURRENT_SOURCE_DIR}
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/check.cmake)

relic_add_program(bridge_ignore_rules tests/ignore_rules.relic
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/ignore.relic")

add_test(NAME bridge_ignore_rules
  COMMAND ${CMAKE_COMMAND} -E env RELIC_LEAK_CHECK=1 $<TARGET_FILE:bridge_ignore_rules>)
