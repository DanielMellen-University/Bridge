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

# Folder pairs are built here so the checks do not depend on checked-in trees.
function(put path contents)
  file(WRITE "${TMP}/${path}" "${contents}")
endfunction()

# Identical trees.
file(MAKE_DIRECTORY "${TMP}/same_a/sub" "${TMP}/same_b/sub")
put(same_a/one.txt "one\n")
put(same_b/one.txt "one\n")
put(same_a/sub/two.bin "two")
put(same_b/sub/two.bin "two")
expect(identical 0 "no differences\n" "" scan same_a same_b)
expect(identical_trailing_slash 0 "no differences\n" "" scan same_a/ same_b/)
expect(same_folder_twice 0 "no differences\n" "" scan same_a same_a)

# Empty folders on both sides.
file(MAKE_DIRECTORY "${TMP}/empty_a" "${TMP}/empty_b")
expect(both_empty 0 "no differences\n" "" scan empty_a empty_b)

# One difference of each kind.
file(MAKE_DIRECTORY "${TMP}/diff_a/only_dir" "${TMP}/diff_a/kind" "${TMP}/diff_b/kind/inner" "${TMP}/diff_b/new_dir")
put(diff_a/only_dir/x.txt "x")
put(diff_a/left.txt "left")
put(diff_b/right.txt "right")
put(diff_a/changed.txt "before")
put(diff_b/changed.txt "after!")
put(diff_a/same_size.txt "abc")
put(diff_b/same_size.txt "abd")
put(diff_a/kind_file.txt "k")
file(MAKE_DIRECTORY "${TMP}/diff_b/kind_file.txt")
put(diff_b/kind/inner/y.txt "y")

set(diff_out "changed       changed.txt\nright-only    kind/inner/\nright-only    kind/inner/y.txt\ntype-changed  kind_file.txt\nleft-only     left.txt\nright-only    new_dir/\nleft-only     only_dir/\nleft-only     only_dir/x.txt\nright-only    right.txt\nchanged       same_size.txt\n10 differences: 3 only in left, 4 only in right, 2 changed, 1 type changed\n")
expect(differences 1 "${diff_out}" "" scan diff_a diff_b)

# Swapping the sides swaps left-only and right-only.
set(swapped_out "changed       changed.txt\nleft-only     kind/inner/\nleft-only     kind/inner/y.txt\ntype-changed  kind_file.txt\nright-only    left.txt\nleft-only     new_dir/\nright-only    only_dir/\nright-only    only_dir/x.txt\nleft-only     right.txt\nchanged       same_size.txt\n10 differences: 4 only in left, 3 only in right, 2 changed, 1 type changed\n")
expect(differences_swapped 1 "${swapped_out}" "" scan diff_b diff_a)

message(STATUS "bridge checks passed: ${checks}")
