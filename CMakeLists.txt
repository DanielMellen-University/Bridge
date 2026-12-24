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

if(UNIX)
  include(CheckCSourceCompiles)
  check_c_source_compiles([=[
#define _POSIX_C_SOURCE 200809L
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
int main(void) {
    int (*open_relative)(int, const char *, int, ...) = openat;
    int (*stat_relative)(int, const char *, struct stat *, int) = fstatat;
    int (*mkdir_relative)(int, const char *, mode_t) = mkdirat;
    int (*mode_by_fd)(int, mode_t) = fchmod;
    DIR *(*list_by_fd)(int) = fdopendir;
    const int flags = O_NOFOLLOW | O_DIRECTORY | O_CLOEXEC | AT_SYMLINK_NOFOLLOW;
    return flags && open_relative && stat_relative && mkdir_relative && mode_by_fd && list_by_fd ? 0 : 1;
}
]=] BRIDGE_POSIX_MODES_AVAILABLE)
endif()

relic_add_program(bridge src/main.relic)

add_test(NAME bridge_cli
  COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:bridge>
    -DTMP=${CMAKE_CURRENT_BINARY_DIR}/checks -DSRC=${CMAKE_CURRENT_SOURCE_DIR}
    -DPOSIX_MODES=${BRIDGE_POSIX_MODES_AVAILABLE}
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/check.cmake)

relic_add_program(bridge_ignore_rules tests/ignore_rules.relic
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/ignore.relic")

add_test(NAME bridge_ignore_rules
  COMMAND ${CMAKE_COMMAND} -E env RELIC_LEAK_CHECK=1 $<TARGET_FILE:bridge_ignore_rules>)

relic_add_program(bridge_last_sync tests/last_sync.relic
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/record.relic"
          "${CMAKE_CURRENT_SOURCE_DIR}/src/scan.relic"
          "${CMAKE_CURRENT_SOURCE_DIR}/src/ignore.relic"
          "${CMAKE_CURRENT_SOURCE_DIR}/src/permissions.relic"
          "${CMAKE_CURRENT_SOURCE_DIR}/src/atomic.relic")

add_test(NAME bridge_last_sync
  COMMAND ${CMAKE_COMMAND} -E env RELIC_LEAK_CHECK=1 $<TARGET_FILE:bridge_last_sync>)

set(BRIDGE_ATOMIC_FILES src/atomic_path.c src/conflict_vault.c src/trash_native.c src/undo_native.c src/log_name.c src/log_append.c src/log_record.c src/log_codec.c)
if(BRIDGE_POSIX_MODES_AVAILABLE)
  list(APPEND BRIDGE_ATOMIC_FILES src/atomic_stage.c src/atomic_posix.c)
elseif(WIN32)
  list(APPEND BRIDGE_ATOMIC_FILES src/atomic_win.c)
else()
  list(APPEND BRIDGE_ATOMIC_FILES src/atomic_stub.c)
endif()

# Redirect lookup only in the selected generated Bridge programs.
# The Relic dependency itself retains all its original symbols.
# Use the platform digest provider, never a weak fallback, for two-way
# conflict decisions. Existing one-way builds need no OpenSSL dependency.
if(NOT WIN32)
  find_package(OpenSSL QUIET COMPONENTS Crypto)
endif()
function(bridge_use_digest target)
  target_sources(${target} PRIVATE src/two_way_digest.c)
  if(WIN32)
    target_link_libraries(${target} PRIVATE bcrypt)
  elseif(TARGET OpenSSL::Crypto)
    target_link_libraries(${target} PRIVATE OpenSSL::Crypto)
    target_compile_definitions(${target} PRIVATE BRIDGE_USE_EVP=1)
  endif()
endfunction()

function(bridge_use_permission_host target)
  bridge_use_digest(${target})
  target_sources(${target} PRIVATE src/permissions_host.c src/atomic_bindings.c src/log_bindings.c src/two_way_host.c src/trash_recovery.c src/undo_host.c
    src/log_clock.c ${BRIDGE_ATOMIC_FILES})
  if(WIN32)
    target_link_libraries(${target} PRIVATE advapi32)
  endif()
  target_compile_definitions(${target} PRIVATE rl_builtin=bridge_builtin)
  if(BRIDGE_POSIX_MODES_AVAILABLE)
    target_compile_definitions(${target} PRIVATE BRIDGE_POSIX_MODES=1)
  endif()
endfunction()

bridge_use_permission_host(bridge)

relic_add_program(bridge_permissions_native tests/permissions_native.relic
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/permissions.relic"
          "${CMAKE_CURRENT_SOURCE_DIR}/src/scan.relic"
          "${CMAKE_CURRENT_SOURCE_DIR}/src/ignore.relic"
          "${CMAKE_CURRENT_SOURCE_DIR}/src/compare.relic"
          "${CMAKE_CURRENT_SOURCE_DIR}/src/report.relic"
          "${CMAKE_CURRENT_SOURCE_DIR}/src/plan.relic"
          "${CMAKE_CURRENT_SOURCE_DIR}/src/apply.relic"
          "${CMAKE_CURRENT_SOURCE_DIR}/src/atomic.relic")
bridge_use_permission_host(bridge_permissions_native)
target_compile_definitions(bridge_permissions_native PRIVATE BRIDGE_TEST_MODE_DENIAL=1)
set(bridge_permissions_platform unsupported)
if(BRIDGE_POSIX_MODES_AVAILABLE)
  set(bridge_permissions_platform posix)
endif()
add_test(NAME bridge_permissions_native
  COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:bridge_permissions_native>
    -DPLATFORM=${bridge_permissions_platform}
    -DTMP=${CMAKE_CURRENT_BINARY_DIR}/permission-native
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/permissions_native.cmake)

add_executable(bridge_atomic_path tests/atomic_path.c src/atomic_path.c)
target_include_directories(bridge_atomic_path PRIVATE src)
add_test(NAME bridge_atomic_path COMMAND bridge_atomic_path)

if(BRIDGE_POSIX_MODES_AVAILABLE)
  add_executable(bridge_atomic_stage tests/atomic_stage.c src/atomic_stage.c src/atomic_path.c)
  target_include_directories(bridge_atomic_stage PRIVATE src)
  target_compile_definitions(bridge_atomic_stage PRIVATE BRIDGE_POSIX_MODES=1)
  add_test(NAME bridge_atomic_stage COMMAND bridge_atomic_stage)
endif()

if(BRIDGE_POSIX_MODES_AVAILABLE OR WIN32)
  add_executable(bridge_atomic_file tests/atomic_file.c ${BRIDGE_ATOMIC_FILES})
  target_include_directories(bridge_atomic_file PRIVATE src)
  if(BRIDGE_POSIX_MODES_AVAILABLE)
    target_compile_definitions(bridge_atomic_file PRIVATE BRIDGE_POSIX_MODES=1)
  else()
    target_link_libraries(bridge_atomic_file PRIVATE advapi32)
  endif()
  add_test(NAME bridge_atomic_file
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:bridge_atomic_file>
      -DTMP=${CMAKE_CURRENT_BINARY_DIR}/atomic-file
      -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/atomic_file.cmake)
endif()

if(BRIDGE_POSIX_MODES_AVAILABLE OR WIN32)
  # This separately linked fixture shares the actual CLI and can stop
  # immediately at known write points. The shipped executable cannot.
  relic_add_program(bridge_interrupt_fixture src/main.relic)
  bridge_use_permission_host(bridge_interrupt_fixture)
  target_compile_definitions(bridge_interrupt_fixture PRIVATE BRIDGE_TEST_ATOMIC_ABORT=1)
  add_test(NAME bridge_atomic_interrupt
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:bridge>
      -DINTERRUPT=$<TARGET_FILE:bridge_interrupt_fixture>
      -DTMP=${CMAKE_CURRENT_BINARY_DIR}/atomic-interrupt
      -DPOSIX_MODES=${BRIDGE_POSIX_MODES_AVAILABLE}
      -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/atomic_interrupt.cmake)
endif()

if(WIN32)
  add_executable(bridge_atomic_windows_security tests/atomic_security_win.c ${BRIDGE_ATOMIC_FILES})
  target_include_directories(bridge_atomic_windows_security PRIVATE src)
  target_link_libraries(bridge_atomic_windows_security PRIVATE advapi32)
  add_test(NAME bridge_atomic_windows_security
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:bridge_atomic_windows_security>
      -DTMP=${CMAKE_CURRENT_BINARY_DIR}/atomic-windows-security
      -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/atomic_file.cmake)
endif()

add_executable(bridge_log_codec tests/log_codec.c src/log_codec.c)
target_include_directories(bridge_log_codec PRIVATE src)
add_test(NAME bridge_log_codec COMMAND bridge_log_codec)

add_executable(bridge_log_name tests/log_name.c src/log_name.c)
target_include_directories(bridge_log_name PRIVATE src)
add_test(NAME bridge_log_name COMMAND bridge_log_name)

add_executable(bridge_log_record tests/log_record.c src/log_record.c src/log_name.c src/log_codec.c)
target_include_directories(bridge_log_record PRIVATE src)
add_test(NAME bridge_log_record COMMAND bridge_log_record)

add_executable(bridge_log_clock tests/log_clock.c src/log_clock.c src/log_name.c)
target_include_directories(bridge_log_clock PRIVATE src)
add_test(NAME bridge_log_clock COMMAND bridge_log_clock)

if(BRIDGE_POSIX_MODES_AVAILABLE)
  add_executable(bridge_log_disk_posix tests/log_disk_posix.c ${BRIDGE_ATOMIC_FILES})
  target_include_directories(bridge_log_disk_posix PRIVATE src)
  target_compile_definitions(bridge_log_disk_posix PRIVATE BRIDGE_POSIX_MODES=1)
  add_test(NAME bridge_log_disk_posix
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:bridge_log_disk_posix>
      -DTMP=${CMAKE_CURRENT_BINARY_DIR}/journal-posix
      -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/atomic_file.cmake)
endif()

if(WIN32)
  add_executable(bridge_log_disk_windows tests/log_disk_win.c ${BRIDGE_ATOMIC_FILES})
  target_include_directories(bridge_log_disk_windows PRIVATE src)
  target_compile_definitions(bridge_log_disk_windows PRIVATE BRIDGE_TEST_LOG_OWNER_CHECK=1)
  target_link_libraries(bridge_log_disk_windows PRIVATE advapi32)
  add_test(NAME bridge_log_disk_windows
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:bridge_log_disk_windows>
      -DTMP=${CMAKE_CURRENT_BINARY_DIR}/journal-windows
      -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/atomic_file.cmake)
endif()

if(BRIDGE_POSIX_MODES_AVAILABLE OR WIN32)
  add_test(NAME bridge_sync_log_cli
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:bridge>
      -DINTERRUPT=$<TARGET_FILE:bridge_interrupt_fixture>
      -DTMP=${CMAKE_CURRENT_BINARY_DIR}/journal-cli
      -DPOSIX_MODES=${BRIDGE_POSIX_MODES_AVAILABLE}
      -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/log_cli.cmake)
endif()

relic_add_program(bridge_two_way_plan tests/two_way_plan.relic
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/two_way_plan.relic")
add_test(NAME bridge_two_way_plan
  COMMAND ${CMAKE_COMMAND} -E env RELIC_LEAK_CHECK=1 $<TARGET_FILE:bridge_two_way_plan>)

relic_add_program(bridge_two_way_record tests/two_way_record.relic
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/two_way_record.relic"
          "${CMAKE_CURRENT_SOURCE_DIR}/src/two_way_plan.relic"
          "${CMAKE_CURRENT_SOURCE_DIR}/src/record.relic"
          "${CMAKE_CURRENT_SOURCE_DIR}/src/scan.relic")
add_test(NAME bridge_two_way_record
  COMMAND ${CMAKE_COMMAND} -E env RELIC_LEAK_CHECK=1 $<TARGET_FILE:bridge_two_way_record>)

add_executable(bridge_two_way_digest tests/two_way_digest.c)
target_include_directories(bridge_two_way_digest PRIVATE src)
bridge_use_digest(bridge_two_way_digest)
add_test(NAME bridge_two_way_digest COMMAND bridge_two_way_digest)

if(BRIDGE_POSIX_MODES_AVAILABLE OR WIN32)
  add_executable(bridge_two_way_roots tests/two_way_roots.c ${BRIDGE_ATOMIC_FILES})
  target_include_directories(bridge_two_way_roots PRIVATE src)
  if(BRIDGE_POSIX_MODES_AVAILABLE)
    target_compile_definitions(bridge_two_way_roots PRIVATE BRIDGE_POSIX_MODES=1)
  else()
    target_link_libraries(bridge_two_way_roots PRIVATE advapi32)
  endif()
  add_test(NAME bridge_two_way_roots
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:bridge_two_way_roots>
    -DTMP=${CMAKE_CURRENT_BINARY_DIR}/two-way-native
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/two_way_roots.cmake)
endif()

if(WIN32 OR (BRIDGE_POSIX_MODES_AVAILABLE AND TARGET OpenSSL::Crypto))
  add_test(NAME bridge_two_way_cli
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:bridge>
    -DTMP=${CMAKE_CURRENT_BINARY_DIR}/two-way-cli -DSRC=${CMAKE_CURRENT_SOURCE_DIR}
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/two_way_cli.cmake)
endif()

if(WIN32 OR (BRIDGE_POSIX_MODES_AVAILABLE AND TARGET OpenSSL::Crypto))
  add_test(NAME bridge_two_way_interrupt
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:bridge>
    -DINTERRUPT=$<TARGET_FILE:bridge_interrupt_fixture>
    -DTMP=${CMAKE_CURRENT_BINARY_DIR}/two-way-interrupt
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/two_way_interrupt.cmake)
endif()

relic_add_program(bridge_two_way_conflict tests/two_way_conflict.relic
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/two_way_conflict.relic"
          "${CMAKE_CURRENT_SOURCE_DIR}/src/two_way_plan.relic"
          "${CMAKE_CURRENT_SOURCE_DIR}/src/two_way_record.relic")
add_test(NAME bridge_two_way_conflict
  COMMAND ${CMAKE_COMMAND} -E env RELIC_LEAK_CHECK=1 $<TARGET_FILE:bridge_two_way_conflict>)

add_executable(bridge_conflict_vault tests/conflict_vault.c src/conflict_vault.c)
target_include_directories(bridge_conflict_vault PRIVATE src)
add_test(NAME bridge_conflict_vault COMMAND bridge_conflict_vault)

if(BRIDGE_POSIX_MODES_AVAILABLE OR WIN32)
  add_executable(bridge_conflict_vault_native tests/conflict_vault_native.c ${BRIDGE_ATOMIC_FILES})
  target_include_directories(bridge_conflict_vault_native PRIVATE src)
  if(BRIDGE_POSIX_MODES_AVAILABLE)
    target_compile_definitions(bridge_conflict_vault_native PRIVATE BRIDGE_POSIX_MODES=1)
  else()
    target_link_libraries(bridge_conflict_vault_native PRIVATE advapi32)
  endif()
  add_test(NAME bridge_conflict_vault_native
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:bridge_conflict_vault_native>
    -DTMP=${CMAKE_CURRENT_BINARY_DIR}/conflict-vault-native
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/conflict_vault_native.cmake)
endif()

if(WIN32 OR (BRIDGE_POSIX_MODES_AVAILABLE AND TARGET OpenSSL::Crypto))
  add_test(NAME bridge_conflict_cli
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:bridge>
    -DTMP=${CMAKE_CURRENT_BINARY_DIR}/conflict-cli -DSRC=${CMAKE_CURRENT_SOURCE_DIR}
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/conflict_cli.cmake)
endif()

if(WIN32 OR (BRIDGE_POSIX_MODES_AVAILABLE AND TARGET OpenSSL::Crypto))
  add_test(NAME bridge_conflict_interrupt
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:bridge>
    -DINTERRUPT=$<TARGET_FILE:bridge_interrupt_fixture>
    -DTMP=${CMAKE_CURRENT_BINARY_DIR}/conflict-copy-interrupt
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/conflict_interrupt.cmake)
endif()

relic_add_program(bridge_trash_plan tests/trash_plan.relic
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/trash_receipt.relic"
          "${CMAKE_CURRENT_SOURCE_DIR}/src/two_way_record.relic")
add_test(NAME bridge_trash_plan
  COMMAND ${CMAKE_COMMAND} -E env RELIC_LEAK_CHECK=1 $<TARGET_FILE:bridge_trash_plan>)

add_executable(bridge_trash_native tests/trash_native.c src/trash_native.c src/log_name.c)
target_include_directories(bridge_trash_native PRIVATE src)
add_test(NAME bridge_trash_native COMMAND bridge_trash_native)

if(BRIDGE_POSIX_MODES_AVAILABLE OR WIN32)
  add_executable(bridge_trash_vault_native tests/trash_vault_native.c src/trash_recovery.c ${BRIDGE_ATOMIC_FILES})
  bridge_use_digest(bridge_trash_vault_native)
  target_include_directories(bridge_trash_vault_native PRIVATE src)
  if(BRIDGE_POSIX_MODES_AVAILABLE)
    target_compile_definitions(bridge_trash_vault_native PRIVATE BRIDGE_POSIX_MODES=1)
  else()
    target_link_libraries(bridge_trash_vault_native PRIVATE advapi32)
  endif()
  add_test(NAME bridge_trash_vault_native
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:bridge_trash_vault_native>
    -DTMP=${CMAKE_CURRENT_BINARY_DIR}/trash-vault-native
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/trash_vault_native.cmake)
endif()

if(WIN32 OR (BRIDGE_POSIX_MODES_AVAILABLE AND TARGET OpenSSL::Crypto))
  add_test(NAME bridge_trash_cli
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:bridge>
    -DTMP=${CMAKE_CURRENT_BINARY_DIR}/trash-cli -DSRC=${CMAKE_CURRENT_SOURCE_DIR}
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/trash_cli.cmake)
endif()

if(WIN32 OR (BRIDGE_POSIX_MODES_AVAILABLE AND TARGET OpenSSL::Crypto))
  add_test(NAME bridge_trash_interrupt
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:bridge>
    -DINTERRUPT=$<TARGET_FILE:bridge_interrupt_fixture>
    -DTMP=${CMAKE_CURRENT_BINARY_DIR}/trash-interrupt
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/trash_interrupt.cmake)
endif()

relic_add_program(bridge_undo_plan tests/undo_plan.relic
  DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/undo_images.relic"
          "${CMAKE_CURRENT_SOURCE_DIR}/src/two_way_plan.relic"
          "${CMAKE_CURRENT_SOURCE_DIR}/src/two_way_record.relic")
add_test(NAME bridge_undo_plan
  COMMAND ${CMAKE_COMMAND} -E env RELIC_LEAK_CHECK=1 $<TARGET_FILE:bridge_undo_plan>)

add_executable(bridge_undo_native tests/undo_native.c src/undo_native.c src/log_name.c)
target_include_directories(bridge_undo_native PRIVATE src)
add_test(NAME bridge_undo_native COMMAND bridge_undo_native)

if(BRIDGE_POSIX_MODES_AVAILABLE OR WIN32)
  add_executable(bridge_undo_vault_native tests/undo_vault_native.c ${BRIDGE_ATOMIC_FILES})
  target_include_directories(bridge_undo_vault_native PRIVATE src)
  if(BRIDGE_POSIX_MODES_AVAILABLE)
    target_compile_definitions(bridge_undo_vault_native PRIVATE BRIDGE_POSIX_MODES=1)
  else()
    target_link_libraries(bridge_undo_vault_native PRIVATE advapi32)
  endif()
  add_test(NAME bridge_undo_vault_native
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:bridge_undo_vault_native>
    -DTMP=${CMAKE_CURRENT_BINARY_DIR}/undo-vault-native
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/undo_vault_native.cmake)
endif()

if(WIN32 OR (BRIDGE_POSIX_MODES_AVAILABLE AND TARGET OpenSSL::Crypto))
  add_test(NAME bridge_undo_cli
    COMMAND ${CMAKE_COMMAND} -DEXE=$<TARGET_FILE:bridge>
    -DTMP=${CMAKE_CURRENT_BINARY_DIR}/undo-cli
    -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/undo_cli.cmake)
endif()
