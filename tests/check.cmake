# Checks bridge scan: exact stdout, stderr and exit code.
file(REMOVE_RECURSE "${TMP}")
file(MAKE_DIRECTORY "${TMP}")
set(checks 0)

function(expect label code want_out want_err)
  execute_process(COMMAND ${CMAKE_COMMAND} -E env RELIC_LEAK_CHECK=1 "${EXE}" ${ARGN}
    WORKING_DIRECTORY "${TMP}" OUTPUT_VARIABLE out ERROR_VARIABLE err RESULT_VARIABLE got)
  string(REPLACE "\r\n" "\n" out "${out}")
  string(REPLACE "\r\n" "\n" err "${err}")
  if(NOT "${got}" STREQUAL "${code}" OR NOT "${out}" STREQUAL "${want_out}" OR NOT "${err}" STREQUAL "${want_err}")
    message(FATAL_ERROR "${label}: wanted exit ${code}, got ${got}\nstdout wanted:\n${want_out}stdout got:\n${out}stderr wanted:\n${want_err}stderr got:\n${err}")
  endif()
  math(EXPR checks "${checks}+1")
  set(checks ${checks} PARENT_SCOPE)
endfunction()

set(usage "usage: bridge scan LEFT RIGHT\n       bridge --help\n       bridge --version\n")
set(help "bridge 0.1.0: show how two folders differ\n\n${usage}\ncommands:\n  scan LEFT RIGHT   list the paths that differ between LEFT and RIGHT\n")

expect(no_args 0 "${help}" "")
expect(help 0 "${help}" "" --help)
expect(short_help 0 "${help}" "" -h)
expect(version 0 "bridge 0.1.0\n" "" --version)
expect(unknown_command 2 "" "bridge: unknown command 'frob'\n${usage}" frob)
expect(scan_no_folders 2 "" "bridge: scan needs two folders, LEFT and RIGHT\n${usage}" scan)
expect(scan_one_folder 2 "" "bridge: scan needs two folders, LEFT and RIGHT\n${usage}" scan a)
expect(scan_three_folders 2 "" "bridge: scan needs two folders, LEFT and RIGHT\n${usage}" scan a b c)

message(STATUS "bridge checks passed: ${checks}")
