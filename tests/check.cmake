# Checks bridge scan and sync: exact stdout, stderr and exit code.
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

set(first_sync "first sync: no last-sync record, so deletions cannot be detected yet\n")
set(usage "usage: bridge scan [--permissions] [--ignore PATTERN] [--ignore-file FILE] LEFT RIGHT\n       bridge sync [--preview] [--record-undo] [--two-way [--delete | --keep-conflicts]] [--permissions] [--ignore PATTERN] [--ignore-file FILE] SOURCE DEST\n       bridge undo [--preview] SOURCE DEST\n       bridge log [--limit COUNT] DEST\n       bridge --help\n       bridge --version\n")
set(help "bridge 1.0.0: keep two folders the same\n\n${usage}\ncommands:\n  scan LEFT RIGHT   list the paths that differ between LEFT and RIGHT\n  sync SOURCE DEST  copy new and changed files from SOURCE to DEST\n  sync --record-undo SOURCE DEST  retain protected recovery for this sync\n  sync --two-way LEFT RIGHT  sync both ways; add --delete to move recorded deletions to private trash\n  sync --two-way --keep-conflicts LEFT RIGHT  preserve conflicts without applying sync changes\n  sync --preview SOURCE DEST\n                    show what sync would do, changing nothing\n  sync records each sync in DEST/.bridge/last-sync.txt, so the\n                    next sync can tell which side changed or deleted a path\n  undo [--preview] SOURCE DEST  reverse the latest explicitly recorded sync\n  log DEST          show the newest private sync log entries\n\npermission options:\n  --permissions   include ordinary file modes when supported\n\nignore options (repeat before the folder names):\n  --ignore PATTERN  skip a path pattern in both folders\n  --ignore-file FILE  read one skip pattern per line\n")

expect(no_args 0 "${help}" "")
expect(help 0 "${help}" "" --help)
expect(short_help 0 "${help}" "" -h)
expect(version 0 "bridge 1.0.0\n" "" --version)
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

# A top-level .bridge folder is reserved for Bridge state and is not
# scanned on either side; a nested .bridge folder is ordinary data.
file(MAKE_DIRECTORY "${TMP}/reserved_a/.bridge" "${TMP}/reserved_b/.bridge" "${TMP}/reserved_a/sub/.bridge" "${TMP}/reserved_b/sub")
put(reserved_a/.bridge/state.txt "left state")
put(reserved_b/.bridge/state.txt "right state")
put(reserved_a/keep.txt "keep")
put(reserved_b/keep.txt "keep")
put(reserved_a/sub/.bridge/inner.txt "nested")
expect(reserved_state_folder 1 "left-only     sub/.bridge/\nleft-only     sub/.bridge/inner.txt\n2 differences: 2 only in left, 0 only in right, 0 changed, 0 type changed\n" "" scan reserved_a reserved_b)
expect(reserved_state_not_copied 0 "${first_sync}mkdir         sub/.bridge/\ncopy          sub/.bridge/inner.txt\nsynced: 1 copied, 0 updated, 1 folder created\n" "" sync reserved_a reserved_b)
file(READ "${TMP}/reserved_b/.bridge/state.txt" reserved_state)
if(NOT reserved_state STREQUAL "right state")
  message(FATAL_ERROR "reserved_state_untouched: dest state was changed")
endif()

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

# Bad roots and bad options.
put(not_a_folder.txt "x")
expect(missing_left 3 "" "bridge: left folder 'missing' does not exist\n" scan missing same_b)
expect(missing_right 3 "" "bridge: right folder 'missing' does not exist\n" scan same_a missing)
expect(file_as_left 3 "" "bridge: left path 'not_a_folder.txt' is not a folder\n" scan not_a_folder.txt same_b)
expect(file_as_right 3 "" "bridge: right path 'not_a_folder.txt' is not a folder\n" scan same_a not_a_folder.txt)
expect(unknown_option 2 "" "bridge: unknown option '--deep' for scan (use -- before a folder name starting with '-')\n${usage}" scan --deep same_b)

# "--" lets a folder name start with a dash.
file(MAKE_DIRECTORY "${TMP}/-dash_a" "${TMP}/-dash_b")
put(-dash_a/f.txt "f")
put(-dash_b/f.txt "f")
expect(dash_folder 0 "no differences\n" "" scan -- -dash_a -dash_b)
expect(dash_folder_without_dashes 2 "" "bridge: unknown option '-dash_a' for scan (use -- before a folder name starting with '-')\n${usage}" scan -dash_a -dash_b)

# Folder names with spaces.
file(MAKE_DIRECTORY "${TMP}/spaced a" "${TMP}/spaced b")
put("spaced a/my file.txt" "1")
put("spaced b/my file.txt" "2")
expect(spaced_names 1 "changed       my file.txt\n1 difference: 0 only in left, 0 only in right, 1 changed, 0 type changed\n" "" scan "spaced a" "spaced b")

# Bytes are compared as they are: CRLF and LF differ, and so do files that
# hold NUL or bytes that are not UTF-8.
file(MAKE_DIRECTORY "${TMP}/bytes_a" "${TMP}/bytes_b")
file(WRITE "${TMP}/bytes_a/crlf.txt" "a\r\nb\n")
file(WRITE "${TMP}/bytes_b/crlf.txt" "a\nb\n")
# CMake strings cannot hold a NUL byte, so copy checked-in binary files.
configure_file("${SRC}/tests/data/bin_ff.dat" "${TMP}/bytes_a/bin.dat" COPYONLY)
configure_file("${SRC}/tests/data/bin_fe.dat" "${TMP}/bytes_b/bin.dat" COPYONLY)
configure_file("${SRC}/tests/data/bin_ff.dat" "${TMP}/bytes_a/bin_same.dat" COPYONLY)
configure_file("${SRC}/tests/data/bin_ff.dat" "${TMP}/bytes_b/bin_same.dat" COPYONLY)
expect(raw_bytes 1 "changed       bin.dat\nchanged       crlf.txt\n2 differences: 0 only in left, 0 only in right, 2 changed, 0 type changed\n" "" scan bytes_a bytes_b)

# An empty file and a missing file are different.
file(MAKE_DIRECTORY "${TMP}/blank_a" "${TMP}/blank_b")
put(blank_a/empty.txt "")
expect(empty_vs_missing 1 "left-only     empty.txt\n1 difference: 1 only in left, 0 only in right, 0 changed, 0 type changed\n" "" scan blank_a blank_b)

# Output is sorted by bytes, so upper case comes before lower case, and a
# folder sorts by its name next to files.
file(MAKE_DIRECTORY "${TMP}/sort_a/Beta" "${TMP}/sort_b")
put(sort_a/alpha.txt "a")
put(sort_a/Beta/b.txt "b")
put(sort_a/Zed.txt "z")
put(sort_a/_under.txt "u")
expect(sorted_output 1 "left-only     Beta/\nleft-only     Beta/b.txt\nleft-only     Zed.txt\nleft-only     _under.txt\nleft-only     alpha.txt\n5 differences: 5 only in left, 0 only in right, 0 changed, 0 type changed\n" "" scan sort_a sort_b)

# Deep trees are walked to the bottom.
file(MAKE_DIRECTORY "${TMP}/deep_a/a/b/c/d" "${TMP}/deep_b/a/b/c/d")
put(deep_a/a/b/c/d/leaf.txt "1")
put(deep_b/a/b/c/d/leaf.txt "2")
expect(deep_tree 1 "changed       a/b/c/d/leaf.txt\n1 difference: 0 only in left, 0 only in right, 1 changed, 0 type changed\n" "" scan deep_a deep_b)

# Links and unreadable files, on systems where they can be made.
if(NOT WIN32)
  file(MAKE_DIRECTORY "${TMP}/link_a/real" "${TMP}/link_b/real")
  put(link_a/real/f.txt "same")
  put(link_b/real/f.txt "same")
  file(CREATE_LINK real "${TMP}/link_a/alias" SYMBOLIC)
  file(MAKE_DIRECTORY "${TMP}/broken_b")
  file(CREATE_LINK nowhere "${TMP}/broken_b/broken" SYMBOLIC)
  expect(link_to_folder 1 "left-only     alias/\nleft-only     alias/f.txt\n2 differences: 2 only in left, 0 only in right, 0 changed, 0 type changed\n" "" scan link_a link_b)
  expect(broken_link 3 "" "bridge: cannot read right: broken\nbridge: scan stopped because some paths could not be read\n" scan link_a broken_b)
endif()

# ---------------------------------------------------------------- sync

# Check that a file under TMP has exactly the wanted text.
function(expect_text label path want)
  if(NOT EXISTS "${TMP}/${path}")
    message(FATAL_ERROR "${label}: ${path} is missing")
  endif()
  file(READ "${TMP}/${path}" got)
  if(NOT "${got}" STREQUAL "${want}")
    message(FATAL_ERROR "${label}: ${path} is '${got}', wanted '${want}'")
  endif()
  math(EXPR checks "${checks}+1")
  set(checks ${checks} PARENT_SCOPE)
endfunction()

function(expect_missing label path)
  if(EXISTS "${TMP}/${path}")
    message(FATAL_ERROR "${label}: ${path} should not exist")
  endif()
  math(EXPR checks "${checks}+1")
  set(checks ${checks} PARENT_SCOPE)
endfunction()

function(expect_dir label path)
  if(NOT IS_DIRECTORY "${TMP}/${path}")
    message(FATAL_ERROR "${label}: ${path} is not a folder")
  endif()
  math(EXPR checks "${checks}+1")
  set(checks ${checks} PARENT_SCOPE)
endfunction()

# Check that two files under TMP have the same bytes.
function(expect_same_bytes label a b)
  execute_process(COMMAND ${CMAKE_COMMAND} -E compare_files "${TMP}/${a}" "${TMP}/${b}" RESULT_VARIABLE same)
  if(NOT same EQUAL 0)
    message(FATAL_ERROR "${label}: ${a} and ${b} differ")
  endif()
  math(EXPR checks "${checks}+1")
  set(checks ${checks} PARENT_SCOPE)
endfunction()

# Identical folders: nothing to do.
expect(sync_identical 0 "${first_sync}nothing to copy\n" "" sync same_a same_b)
expect(sync_both_empty 0 "${first_sync}nothing to copy\n" "" sync empty_a empty_b)
expect(sync_same_folder_twice 0 "${first_sync}nothing to copy\n" "" sync same_a same_a)
expect(sync_trailing_slash 0 "nothing to copy\n" "" sync same_a/ same_b/)

# New files and changed files are copied, new nested folders are made,
# empty folders are made, and a file only in dest stays.
file(MAKE_DIRECTORY "${TMP}/ow_s/a/b" "${TMP}/ow_s/empty" "${TMP}/ow_d/a")
put(ow_s/new.txt "new\n")
put(ow_s/a/b/c.txt "deep\n")
put(ow_s/a/ch.txt "source\n")
put(ow_d/a/ch.txt "dest version\n")
put(ow_d/keep.txt "keep\n")
put(ow_s/blank.txt "")
configure_file("${SRC}/tests/data/bin_ff.dat" "${TMP}/ow_s/bin.dat" COPYONLY)
expect(sync_one_way 0 "${first_sync}mkdir         a/b/\ncopy          a/b/c.txt\nupdate        a/ch.txt\ncopy          bin.dat\ncopy          blank.txt\nmkdir         empty/\ncopy          new.txt\nsynced: 4 copied, 1 updated, 2 folders created\n" "" sync ow_s ow_d)
expect_text(sync_one_way ow_d/new.txt "new\n")
expect_text(sync_one_way ow_d/a/b/c.txt "deep\n")
expect_text(sync_one_way ow_d/a/ch.txt "source\n")
expect_text(sync_one_way ow_d/keep.txt "keep\n")
expect_text(sync_one_way ow_d/blank.txt "")
expect_dir(sync_one_way ow_d/empty)
expect_same_bytes(sync_one_way ow_s/bin.dat ow_d/bin.dat)
expect_text(sync_one_way ow_s/a/ch.txt "source\n")

# Running it again changes nothing.
expect(sync_again 0 "nothing to copy\n" "" sync ow_s ow_d)
expect(sync_left_dest_only 1 "right-only    keep.txt\n1 difference: 0 only in left, 1 only in right, 0 changed, 0 type changed\n" "" scan ow_s ow_d)

# A missing dest folder is created, with parents.
file(MAKE_DIRECTORY "${TMP}/md_s/sub")
put(md_s/sub/f.txt "f\n")
expect(sync_missing_dest 0 "${first_sync}mkdir         sub/\ncopy          sub/f.txt\nsynced: 1 copied, 0 updated, 1 folder created\n" "" sync md_s backups/md_d)
expect_text(sync_missing_dest backups/md_d/sub/f.txt "f\n")
file(MAKE_DIRECTORY "${TMP}/md_empty")
expect(sync_missing_dest_empty_source 0 "${first_sync}nothing to copy\n" "" sync md_empty md_new)
expect_dir(sync_missing_dest_empty_source md_new)

# Only updates.
file(MAKE_DIRECTORY "${TMP}/up_s" "${TMP}/up_d")
put(up_s/one.txt "1")
put(up_d/one.txt "2")
expect(sync_update_only 0 "${first_sync}update        one.txt\nsynced: 0 copied, 1 updated, 0 folders created\n" "" sync up_s up_d)
expect_text(sync_update_only up_d/one.txt "1")

# Binary files: a changed binary file with NUL bytes is replaced whole,
# including when the new one is shorter.
file(MAKE_DIRECTORY "${TMP}/bin_s" "${TMP}/bin_d")
configure_file("${SRC}/tests/data/bin_fe.dat" "${TMP}/bin_s/b.dat" COPYONLY)
configure_file("${SRC}/tests/data/bin_ff.dat" "${TMP}/bin_d/b.dat" COPYONLY)
put(bin_d/long.dat "0123456789")
configure_file("${SRC}/tests/data/bin_ff.dat" "${TMP}/bin_s/long.dat" COPYONLY)
expect(sync_binary 0 "${first_sync}update        b.dat\nupdate        long.dat\nsynced: 0 copied, 2 updated, 0 folders created\n" "" sync bin_s bin_d)
expect_same_bytes(sync_binary bin_s/b.dat bin_d/b.dat)
expect_same_bytes(sync_binary bin_s/long.dat bin_d/long.dat)

# Type conflicts stop the sync before anything is copied.
file(MAKE_DIRECTORY "${TMP}/tc_s/x" "${TMP}/tc_d")
put(tc_s/x/in.txt "in\n")
put(tc_s/other.txt "other\n")
put(tc_d/x "file\n")
expect(sync_folder_over_file 1 "" "bridge: conflict at x: a file on one side and a folder on the other\nbridge: sync stopped and copied nothing\nbridge: last-sync record was not updated\n" sync tc_s tc_d)
expect_text(sync_folder_over_file tc_d/x "file\n")
expect_missing(sync_folder_over_file tc_d/other.txt)

file(MAKE_DIRECTORY "${TMP}/tf_d/x/y" "${TMP}/tf_s")
put(tf_s/x "file\n")
put(tf_d/x/y/z.txt "z\n")
expect(sync_file_over_folder 1 "" "bridge: conflict at x: a file on one side and a folder on the other\nbridge: sync stopped and copied nothing\nbridge: last-sync record was not updated\n" sync tf_s tf_d)
expect_text(sync_file_over_folder tf_d/x/y/z.txt "z\n")

file(MAKE_DIRECTORY "${TMP}/tm_s/p/q" "${TMP}/tm_d/p" "${TMP}/tm_s/r")
put(tm_s/a.txt "a")
put(tm_d/p/q "q")
put(tm_d/r "r")
expect(sync_two_conflicts 1 "" "bridge: conflict at p/q: a file on one side and a folder on the other\nbridge: conflict at r: a file on one side and a folder on the other\nbridge: sync stopped and copied nothing\nbridge: last-sync record was not updated\n" sync tm_s tm_d)
expect_missing(sync_two_conflicts tm_d/a.txt)

# Bad roots.
put(sync_file.txt "x")
expect(sync_missing_source 3 "" "bridge: source folder 'missing' does not exist\n" sync missing ow_d)
expect(sync_source_is_file 3 "" "bridge: source path 'sync_file.txt' is not a folder\n" sync sync_file.txt ow_d)
expect(sync_dest_is_file 3 "" "bridge: dest path 'sync_file.txt' is not a folder\n" sync ow_s sync_file.txt)
expect_missing(sync_missing_source no_such_dest)

# Usage errors.
expect(sync_no_folders 2 "" "bridge: sync needs two folders, SOURCE and DEST\n${usage}" sync)
expect(sync_one_folder 2 "" "bridge: sync needs two folders, SOURCE and DEST\n${usage}" sync ow_s)
expect(sync_three_folders 2 "" "bridge: sync needs two folders, SOURCE and DEST\n${usage}" sync ow_s ow_d ow_d)
expect(sync_unknown_option 2 "" "bridge: unknown option '--dry' for sync (use -- before a folder name starting with '-')\n${usage}" sync --dry ow_d)

# "--" lets a folder name start with a dash.
file(MAKE_DIRECTORY "${TMP}/-ds" "${TMP}/-dd")
put(-ds/f.txt "f\n")
expect(sync_dash_folder 0 "${first_sync}copy          f.txt\nsynced: 1 copied, 0 updated, 0 folders created\n" "" sync -- -ds -dd)
expect_text(sync_dash_folder -dd/f.txt "f\n")
expect(sync_dash_folder_without_dashes 2 "" "bridge: unknown option '-ds' for sync (use -- before a folder name starting with '-')\n${usage}" sync -ds -dd)

# Folder names with spaces.
file(MAKE_DIRECTORY "${TMP}/sp s" "${TMP}/sp d")
put("sp s/my file.txt" "1\n")
expect(sync_spaced_names 0 "${first_sync}copy          my file.txt\nsynced: 1 copied, 0 updated, 0 folders created\n" "" sync "sp s" "sp d")
expect_text(sync_spaced_names "sp d/my file.txt" "1\n")

# Broken links and folders that cannot be written, where they can be made.
if(NOT WIN32)
  file(MAKE_DIRECTORY "${TMP}/bl_s" "${TMP}/bl_d")
  file(CREATE_LINK nowhere "${TMP}/bl_s/broken" SYMBOLIC)
  expect(sync_broken_link 3 "" "bridge: cannot read source: broken\nbridge: sync stopped because some paths could not be read\n" sync bl_s bl_d)

  execute_process(COMMAND id -u OUTPUT_VARIABLE uid OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(NOT uid STREQUAL "0")
    file(MAKE_DIRECTORY "${TMP}/ro_s" "${TMP}/ro_d")
    put(ro_s/a.txt "a\n")
    put(ro_s/b.txt "b\n")
    file(CHMOD "${TMP}/ro_d" PERMISSIONS OWNER_READ OWNER_EXECUTE)
    expect(sync_unwritable_dest 3 "${first_sync}copy          a.txt\ncopy          b.txt\nsynced: 2 copied, 0 updated, 0 folders created\n" "bridge: cannot write dest: a.txt\nbridge: cannot write dest: b.txt\nbridge: sync did not finish; last-sync record was not updated\n" sync ro_s ro_d)
    file(CHMOD "${TMP}/ro_d" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
    expect_missing(sync_unwritable_dest ro_d/a.txt)
    expect_missing(sync_unwritable_dest_no_record ro_d/.bridge/last-sync.txt)

    file(MAKE_DIRECTORY "${TMP}/ur_s")
    put(ur_s/secret.txt "s\n")
    file(CHMOD "${TMP}/ur_s/secret.txt" PERMISSIONS OWNER_WRITE)
    expect(sync_unreadable_source 3 "" "bridge: cannot read source: secret.txt\nbridge: sync stopped because some paths could not be read\n" sync ur_s bl_d)
  endif()
endif()


# ---------------------------------------------------------------- preview

file(MAKE_DIRECTORY "${TMP}/pv_s/sub" "${TMP}/pv_d")
put(pv_s/new.txt "new\n")
put(pv_s/sub/deep.txt "deep\n")
put(pv_s/ch.txt "source\n")
put(pv_d/ch.txt "dest\n")
put(pv_d/keep.txt "keep\n")
expect(preview_changes 0 "${first_sync}update        ch.txt\ncopy          new.txt\nmkdir         sub/\ncopy          sub/deep.txt\npreview: 2 to copy, 1 to update, 1 folder to create (nothing changed)\n" "" sync --preview pv_s pv_d)
expect_missing(preview_changes pv_d/new.txt)
expect_missing(preview_changes pv_d/sub)
expect_text(preview_changes pv_d/ch.txt "dest\n")
expect_text(preview_changes pv_d/keep.txt "keep\n")


# Preview with nothing to do, and the --dry-run spelling.
expect(preview_nothing 0 "preview: nothing to copy (nothing changed)\n" "" sync --preview same_a same_b)
expect(preview_dry_run 0 "preview: nothing to copy (nothing changed)\n" "" sync --dry-run same_a same_b)
expect(preview_empty 0 "preview: nothing to copy (nothing changed)\n" "" sync --preview empty_a empty_b)


# Preview does not create a missing dest folder.
expect(preview_missing_dest 0 "${first_sync}preview: dest folder 'pv_new' would be created\ncopy          ch.txt\ncopy          new.txt\nmkdir         sub/\ncopy          sub/deep.txt\npreview: 3 to copy, 0 to update, 1 folder to create (nothing changed)\n" "" sync --preview pv_s pv_new)
expect_missing(preview_missing_dest pv_new)


# Preview shows conflicts in the plan and exits 1, changing nothing.
expect(preview_conflict 1 "${first_sync}copy          other.txt\nconflict      x\ncopy          x/in.txt\npreview: stopped by 1 conflict (nothing changed)\n" "" sync --preview tc_s tc_d)
expect_missing(preview_conflict tc_d/other.txt)
expect_text(preview_conflict tc_d/x "file\n")


# Preview usage errors and bad roots match sync.
expect(preview_no_folders 2 "" "bridge: sync needs two folders, SOURCE and DEST\n${usage}" sync --preview)
expect(preview_one_folder 2 "" "bridge: sync needs two folders, SOURCE and DEST\n${usage}" sync --preview pv_s)
expect(preview_unknown_option 2 "" "bridge: unknown option '--deep' for sync (use -- before a folder name starting with '-')\n${usage}" sync --preview --deep pv_d)
expect(preview_missing_source 3 "" "bridge: source folder 'missing' does not exist\n" sync --preview missing pv_d)
expect(preview_dest_is_file 3 "" "bridge: dest path 'sync_file.txt' is not a folder\n" sync --preview pv_s sync_file.txt)


# Preview before "--" still allows dash folder names.
expect(preview_dash_folder 0 "preview: nothing to copy (nothing changed)\n" "" sync --preview -- -ds -dd)


# Preview output is the plan sync then carries out.
file(MAKE_DIRECTORY "${TMP}/pm_s" "${TMP}/pm_d")
put(pm_s/a.txt "a\n")
put(pm_s/b.txt "b\n")
put(pm_d/b.txt "old\n")
expect(preview_matches_sync 0 "${first_sync}copy          a.txt\nupdate        b.txt\npreview: 1 to copy, 1 to update, 0 folders to create (nothing changed)\n" "" sync --preview pm_s pm_d)
expect_missing(preview_matches_sync pm_d/a.txt)
expect(preview_then_sync 0 "${first_sync}copy          a.txt\nupdate        b.txt\nsynced: 1 copied, 1 updated, 0 folders created\n" "" sync pm_s pm_d)
expect(preview_after_sync 0 "preview: nothing to copy (nothing changed)\n" "" sync --preview pm_s pm_d)


# A repeated preview flag is accepted, and preview ignores dest-only files.
expect(preview_repeated_flag 0 "preview: nothing to copy (nothing changed)\n" "" sync --preview --preview pm_s pm_d)
put(pm_d/extra.txt "extra\n")
expect(preview_dest_only 0 "new-right     extra.txt\npreview: nothing to copy (nothing changed)\n" "" sync --preview pm_s pm_d)
expect_text(preview_dest_only pm_d/extra.txt "extra\n")


# Preview of a sync into an empty dest lists every file.
file(MAKE_DIRECTORY "${TMP}/pe_d")
expect(preview_into_empty 0 "${first_sync}copy          ch.txt\ncopy          new.txt\nmkdir         sub/\ncopy          sub/deep.txt\npreview: 3 to copy, 0 to update, 1 folder to create (nothing changed)\n" "" sync --preview pv_s pe_d)
expect_missing(preview_into_empty pe_d/ch.txt)


# Preview does not touch the source either.
expect_text(preview_source_untouched pv_s/ch.txt "source\n")
expect(preview_same_folder 0 "${first_sync}preview: nothing to copy (nothing changed)\n" "" sync --preview pv_s pv_s)

# Ignore a literal path on both sides, without hiding other differences.
put(ignore_scan_left/skip.txt "left bytes")
put(ignore_scan_right/skip.txt "right bytes")
put(ignore_scan_left/show.txt "only left")
expect(ignore_scan_literal 1 "left-only     show.txt\n1 difference: 1 only in left, 0 only in right, 0 changed, 0 type changed\n" "" scan --ignore skip.txt ignore_scan_left ignore_scan_right)

# A changed ignored destination file keeps its original bytes.
expect(ignore_sync_literal 0 "${first_sync}copy          show.txt\nsynced: 1 copied, 0 updated, 0 folders created\n" "" sync --ignore skip.txt ignore_scan_left ignore_scan_right)
expect_text(ignore_sync_literal ignore_scan_right/skip.txt "right bytes")
expect_text(ignore_sync_literal ignore_scan_right/show.txt "only left")

# An ignored directory is pruned, not just omitted from output.
put(ignore_tree_s/cache/deep/a.txt "source")
put(ignore_tree_d/cache/deep/a.txt "dest")
put(ignore_tree_s/cache2/b.txt "included")
expect(ignore_tree 0 "${first_sync}mkdir         cache2/\ncopy          cache2/b.txt\nsynced: 1 copied, 0 updated, 1 folder created\n" "" sync --ignore cache ignore_tree_s ignore_tree_d)
expect_text(ignore_tree ignore_tree_d/cache/deep/a.txt "dest")
expect_text(ignore_tree ignore_tree_d/cache2/b.txt "included")

expect(ignore_dot_rule 2 "" "bridge: --ignore: dot path components are not supported\n${usage}" scan --ignore ../x ignore_scan_left ignore_scan_right)
expect(ignore_absolute_drive 2 "" "bridge: --ignore: drive prefixes and colons are not supported\n${usage}" scan --ignore C:/x ignore_scan_left ignore_scan_right)
expect(ignore_empty_rule 2 "" "bridge: --ignore: pattern cannot be empty\n${usage}" scan --ignore / ignore_scan_left ignore_scan_right)

put(ignore_list.txt "skip.txt\n")
expect(ignore_file 0 "no differences\n" "" scan --ignore-file ignore_list.txt ignore_scan_left ignore_scan_right)
expect(ignore_file_missing 3 "" "bridge: cannot read ignore file 'no-ignore-list'\n" sync --ignore-file no-ignore-list ignore_scan_left ignore_target_missing)
expect_missing(ignore_file_missing ignore_target_missing)

put("ignore rules.txt" "# Exclusions\r\n\r\n  skip.txt  \r\n")
expect(ignore_file_crlf 0 "no differences\n" "" scan --ignore-file "ignore rules.txt" ignore_scan_left ignore_scan_right)
put(ignore_bad_list.txt "# comment\n\n../bad\n")
expect(ignore_file_line_number 2 "" "bridge: ignore file 'ignore_bad_list.txt' line 3: dot path components are not supported\n${usage}" scan --ignore-file ignore_bad_list.txt ignore_scan_left ignore_scan_right)

# Repeated options and file rules form a union on both roots.
put(ignore_union_l/a.tmp "left")
put(ignore_union_l/noisy/deep.txt "left")
put(ignore_union_l/omit.md "left")
put(ignore_union_l/keep.md "left")
put(ignore_union_r/omit.md "destination")
put(ignore_union_r/keep.md "left")
put(ignore_union.txt "/noisy/\n")
expect(ignore_union 0 "no differences\n" "" scan --ignore "*.tmp" --ignore-file ignore_union.txt --ignore omit.md ignore_union_l ignore_union_r)

# Options stay before positional operands. "--" still protects folder names.
expect(ignore_before_end_options 0 "no differences\n" "" scan --ignore f.txt -- -dash_a -dash_b)
expect(ignore_option_missing 2 "" "bridge: --ignore needs a pattern for scan\n${usage}" scan --ignore)
expect(ignore_file_option_missing 2 "" "bridge: --ignore-file needs a file path for sync\n${usage}" sync --ignore-file -- -ds -dd)

# A missing option value must never consume a preview flag and write.
put(ignore_missing_value_s/keep.txt "source")
put(--preview "other.txt\n")
expect(ignore_missing_preview 2 "" "bridge: --ignore needs a pattern for sync\n${usage}" sync --ignore --preview ignore_missing_value_s ignore_missing_preview_d)
expect_missing(ignore_missing_preview_no_write ignore_missing_preview_d)
expect(ignore_missing_dry_run 2 "" "bridge: --ignore needs a pattern for sync\n${usage}" sync --ignore --dry-run ignore_missing_value_s ignore_missing_dry_run_d)
expect_missing(ignore_missing_dry_run_no_write ignore_missing_dry_run_d)
expect(ignore_file_missing_preview 2 "" "bridge: --ignore-file needs a file path for sync\n${usage}" sync --ignore-file --preview ignore_missing_value_s ignore_file_missing_preview_d)
expect_missing(ignore_file_missing_preview_no_write ignore_file_missing_preview_d)
expect(ignore_unknown_option_value 2 "" "bridge: --ignore needs a pattern for sync\n${usage}" sync --ignore --not-an-option ignore_missing_value_s ignore_unknown_option_d)
expect_missing(ignore_unknown_option_no_write ignore_unknown_option_d)
expect(ignore_explicit_dashed_file 0 "no differences\n" "" scan --ignore-file ./--preview empty_a empty_b)

# Exclusion happens before probing the child. Broken symlinks are
# skipped without a stat/read failure just like an ignored file.
if(NOT WIN32)
  expect(ignore_broken_link_scan 0 "no differences\n" "" scan --ignore broken empty_a broken_b)
  expect(ignore_broken_link_sync 0 "${first_sync}nothing to copy\n" "" sync --ignore broken bl_s bl_d)
endif()

# One rule applies symmetrically even when one side has a file and
# the other side has a directory at the same relative name.
expect(ignore_type_conflict_scan 1 "left-only     other.txt\n1 difference: 1 only in left, 0 only in right, 0 changed, 0 type changed\n" "" scan --ignore x/ tc_s tc_d)
expect(ignore_type_conflict_sync 0 "${first_sync}copy          other.txt\nsynced: 1 copied, 0 updated, 0 folders created\n" "" sync --ignore x/ tc_s tc_d)
expect_text(ignore_conflicting_destination tc_d/x "file\n")
expect_missing(ignore_directory_never_copied tc_d/x/in.txt)

# Display, compare and apply agree on where stars may cross folders.
put(ignore_wild_s/logs/one.log "skip")
put(ignore_wild_s/logs/deep/two.log "skip")
put(ignore_wild_s/logs/deep/keep.txt "copy")
put(ignore_wild_s/logs/deep/cache/state.bin "skip")
put(ignore_wild_d/logs/deep/cache/state.bin "preserve")
expect(ignore_nested_globs 0 "${first_sync}copy          logs/deep/keep.txt\nsynced: 1 copied, 0 updated, 0 folders created\n" "" sync --ignore "logs/**/*.log" --ignore "cache/" ignore_wild_s ignore_wild_d)
expect_missing(ignore_globstar_zero_depth ignore_wild_d/logs/one.log)
expect_missing(ignore_globstar_nested ignore_wild_d/logs/deep/two.log)
expect_text(ignore_nested_cache_preserved ignore_wild_d/logs/deep/cache/state.bin "preserve")
expect_text(ignore_neighbor_copied ignore_wild_d/logs/deep/keep.txt "copy")

# Preview uses the same rules, in either leading flag order, without writes.
expect(ignore_preview_first 0 "preview: nothing to copy (nothing changed)\n" "" sync --preview --ignore skip.txt ignore_scan_left ignore_scan_right)
expect(ignore_preview_second 0 "preview: nothing to copy (nothing changed)\n" "" sync --ignore skip.txt --dry-run ignore_scan_left ignore_scan_right)
expect_text(ignore_preview_stays_read_only ignore_scan_right/skip.txt "right bytes")

# A source spelling that survives a case-sensitive ignore rule must not
# overwrite a differently cased excluded destination alias or write into
# an aliased excluded folder on a case-insensitive filesystem.
put(ignore_case_s/A-earlier.txt "new")
put(ignore_case_s/LOCKED.txt "replace")
put(ignore_case_s/PROTECTED/fresh.txt "new child")
put(ignore_case_d/locked.txt "keep")
put(ignore_case_d/protected/original.txt "keep child")
if(EXISTS "${TMP}/ignore_case_d/LOCKED.txt")
  set(ignore_case_error "bridge: new destination path 'LOCKED.txt' already exists under filesystem lookup\nbridge: new destination path 'PROTECTED' already exists under filesystem lookup\nbridge: sync stopped and copied nothing\n")
  expect(ignore_case_preview_rejects_alias 1 "" "${ignore_case_error}" sync --preview --ignore locked.txt --ignore protected/ ignore_case_s ignore_case_d)
  expect(ignore_case_sync_rejects_alias 1 "" "${ignore_case_error}" sync --ignore locked.txt --ignore protected/ ignore_case_s ignore_case_d)
  expect_missing(ignore_case_unrelated_not_copied ignore_case_d/A-earlier.txt)
  expect_missing(ignore_case_child_not_copied ignore_case_d/protected/fresh.txt)
else()
  set(ignore_case_distinct_plan "copy          A-earlier.txt\ncopy          LOCKED.txt\nmkdir         PROTECTED/\ncopy          PROTECTED/fresh.txt\n")
  expect(ignore_case_preview_allows_distinct_paths 0 "${first_sync}${ignore_case_distinct_plan}preview: 3 to copy, 0 to update, 1 folder to create (nothing changed)\n" "" sync --preview --ignore locked.txt --ignore protected/ ignore_case_s ignore_case_d)
  expect_missing(ignore_case_preview_no_write ignore_case_d/A-earlier.txt)
  expect(ignore_case_sync_allows_distinct_paths 0 "${first_sync}${ignore_case_distinct_plan}synced: 3 copied, 0 updated, 1 folder created\n" "" sync --ignore locked.txt --ignore protected/ ignore_case_s ignore_case_d)
  expect_text(ignore_case_distinct_file_copied ignore_case_d/LOCKED.txt "replace")
  expect_text(ignore_case_distinct_child_copied ignore_case_d/PROTECTED/fresh.txt "new child")
endif()
expect_text(ignore_case_excluded_file_untouched ignore_case_d/locked.txt "keep")
expect_text(ignore_case_excluded_child_untouched ignore_case_d/protected/original.txt "keep child")

set(permission_skip "bridge: file permissions are not supported on this platform; using content only\n")
put(permissions_left/keep.txt "same bytes")
put(permissions_right/keep.txt "same bytes")
if(POSIX_MODES)
  execute_process(COMMAND chmod 640 "${TMP}/permissions_left/keep.txt" RESULT_VARIABLE mode_left)
  execute_process(COMMAND chmod 750 "${TMP}/permissions_right/keep.txt" RESULT_VARIABLE mode_right)
  if(NOT mode_left STREQUAL "0" OR NOT mode_right STREQUAL "0")
    message(FATAL_ERROR "failed to set ordinary scan fixture modes")
  endif()
  expect(permission_scan 1 "mode          keep.txt (mode 0640 -> 0750)\n1 difference: 0 only in left, 0 only in right, 0 changed, 0 type changed, 1 permission-only\n" "" scan --permissions permissions_left permissions_right)
else()
  expect(permission_scan_skip 0 "no differences\n" "${permission_skip}" scan --permissions permissions_left permissions_right)
endif()
expect(permission_scan_default 0 "no differences\n" "" scan permissions_left permissions_right)

if(POSIX_MODES)
  set(mode_line "chmod         keep.txt (mode 0750 -> 0640)\n")
  expect(permission_preview 0 "${first_sync}${mode_line}preview: 0 to copy, 0 to update, 0 folders to create, 1 mode-only (nothing changed)\n" "" sync --preview --permissions permissions_left permissions_right)
  expect(permission_preview_keeps_mode 1 "mode          keep.txt (mode 0640 -> 0750)\n1 difference: 0 only in left, 0 only in right, 0 changed, 0 type changed, 1 permission-only\n" "" scan --permissions permissions_left permissions_right)
  expect(permission_only_sync 0 "${first_sync}${mode_line}synced: 0 copied, 0 updated, 0 folders created, 1 mode-only\n" "" sync --permissions permissions_left permissions_right)
  expect(permission_only_after_sync 0 "no differences\n" "" scan --permissions permissions_left permissions_right)
  expect_text(permission_only_keeps_content permissions_right/keep.txt "same bytes")
else()
  put(permissions_left/new.txt "content copied without mode support")
  expect(permission_skip_preview 0 "${first_sync}copy          new.txt\npreview: 1 to copy, 0 to update, 0 folders to create (nothing changed)\n" "${permission_skip}" sync --permissions --preview permissions_left permissions_right)
  expect_missing(permission_skip_preview_no_write permissions_right/new.txt)
  expect(permission_skip_sync 0 "${first_sync}copy          new.txt\nsynced: 1 copied, 0 updated, 0 folders created\n" "${permission_skip}" sync --permissions permissions_left permissions_right)
  expect_text(permission_skip_content permissions_right/new.txt "content copied without mode support")
endif()

# A single opt-in sync mirrors modes for created and updated files but
# never reads or changes a lexically ignored path.
if(POSIX_MODES)
  put(permission_combo_s/new.txt "new")
  put(permission_combo_s/update.txt "new bytes")
  put(permission_combo_d/update.txt "old bytes")
  put(permission_combo_s/excluded.txt "excluded source")
  put(permission_combo_d/excluded.txt "keep ignored destination")
  execute_process(COMMAND chmod 641 "${TMP}/permission_combo_s/new.txt" RESULT_VARIABLE new_mode)
  execute_process(COMMAND chmod 750 "${TMP}/permission_combo_s/update.txt" RESULT_VARIABLE updated_mode)
  execute_process(COMMAND chmod 640 "${TMP}/permission_combo_d/update.txt" "${TMP}/permission_combo_d/excluded.txt" RESULT_VARIABLE old_modes)
  if(NOT new_mode STREQUAL "0" OR NOT updated_mode STREQUAL "0" OR NOT old_modes STREQUAL "0")
    message(FATAL_ERROR "could not establish ordinary copy/update fixture modes")
  endif()
  set(permission_combo_plan "copy          new.txt (mode 0641)\nupdate        update.txt (mode 0640 -> 0750)\n")
  expect(permission_combo_preview 0 "${first_sync}${permission_combo_plan}preview: 1 to copy, 1 to update, 0 folders to create (nothing changed)\n" "" sync --permissions --ignore excluded.txt --preview permission_combo_s permission_combo_d)
  expect_missing(permission_combo_preview_no_create permission_combo_d/new.txt)
  expect_text(permission_combo_preview_no_update permission_combo_d/update.txt "old bytes")
  expect(permission_combo_apply 0 "${first_sync}${permission_combo_plan}synced: 1 copied, 1 updated, 0 folders created\n" "" sync --permissions --ignore excluded.txt permission_combo_s permission_combo_d)
  expect(permission_combo_synced 0 "no differences\n" "" scan --permissions --ignore excluded.txt permission_combo_s permission_combo_d)
  expect_text(permission_combo_ignore_untouched permission_combo_d/excluded.txt "keep ignored destination")
endif()

# Linked and multiply-named fixtures may not route a permissions sync
# through another name, or let a preview claim an unsafe plan would run.
if(POSIX_MODES)
  put(permission_unsafe_s/early.txt "ordinary")
  put(permission_unsafe_s/shared.txt "replacement")
  put(permission_unsafe_d/alias-original.txt "protected bytes")
  file(CREATE_LINK "${TMP}/permission_unsafe_d/alias-original.txt" "${TMP}/permission_unsafe_d/shared.txt")
  set(permission_unsafe_error "bridge: permission conflict at shared.txt: destination has hard links or special bits\nbridge: sync stopped and copied nothing\n")
  expect(permission_hardlink_preview 1 "" "${permission_unsafe_error}" sync --permissions --preview permission_unsafe_s permission_unsafe_d)
  expect(permission_hardlink_sync 1 "" "${permission_unsafe_error}" sync --permissions permission_unsafe_s permission_unsafe_d)
  expect_missing(permission_hardlink_all_or_nothing permission_unsafe_d/early.txt)
  expect_text(permission_hardlink_no_overwrite permission_unsafe_d/alias-original.txt "protected bytes")
  file(CREATE_LINK ../permission_unsafe_d "${TMP}/permission_unsafe_s/link" SYMBOLIC)
  expect(permission_source_link_refused 3 "" "bridge: cannot read source: link\nbridge: sync stopped because some paths could not be read\n" sync --permissions permission_unsafe_s permission_never_created)
  expect_missing(permission_source_link_no_write permission_never_created)
  file(CREATE_LINK permission_unsafe_d "${TMP}/permission_dest_link" SYMBOLIC)
  expect(permission_dest_link_refused 3 "" "bridge: dest path 'permission_dest_link' is not a real folder\n" sync --permissions --ignore link permission_unsafe_s permission_dest_link)
endif()

# ------------------------------------------------------- last-sync record

# A damaged record stops sync and preview before anything is copied,
# and says how to recover.
file(MAKE_DIRECTORY "${TMP}/ls_s" "${TMP}/ls_d/.bridge")
put(ls_s/new.txt "new\n")
put(ls_d/keep.txt "keep\n")
put(ls_d/.bridge/last-sync.txt "not a record\n")
set(ls_damaged "bridge: last-sync record 'ls_d/.bridge/last-sync.txt' is damaged: record is truncated\nbridge: nothing was changed; delete that file to treat the next sync as a first sync\n")
expect(record_damaged_sync 3 "" "${ls_damaged}" sync ls_s ls_d)
expect(record_damaged_preview 3 "" "${ls_damaged}" sync --preview ls_s ls_d)
expect_missing(record_damaged_copied_nothing ls_d/new.txt)
expect_text(record_damaged_left_alone ls_d/.bridge/last-sync.txt "not a record\n")

# A state folder occupied by a file, or a record path occupied by a
# folder, is damaged too, not a first sync.
file(MAKE_DIRECTORY "${TMP}/ls_file_d")
put(ls_file_d/.bridge "occupied")
expect(record_folder_is_file 3 "" "bridge: last-sync record 'ls_file_d/.bridge/last-sync.txt' is damaged: '.bridge' in the dest folder is not a folder\nbridge: nothing was changed; delete that file to treat the next sync as a first sync\n" sync ls_s ls_file_d)
file(MAKE_DIRECTORY "${TMP}/ls_dir_d/.bridge/last-sync.txt")
expect(record_is_folder 3 "" "bridge: last-sync record 'ls_dir_d/.bridge/last-sync.txt' is damaged: the record is a folder\nbridge: nothing was changed; delete that file to treat the next sync as a first sync\n" sync ls_s ls_dir_d)

# A well-formed empty record loads and the sync proceeds.
put(ls_d/.bridge/last-sync.txt "bridge-last-sync 1\nchecksum 483e7b28\n")
expect(record_empty_loads 0 "new-right     keep.txt\ncopy          new.txt (new-left)\nsynced: 1 copied, 0 updated, 0 folders created\n" "" sync ls_s ls_d)
expect_text(record_empty_loads ls_d/new.txt "new\n")

# The sync above wrote a record holding both sides' states, including
# the dest-only file as known on the right and absent on the left.
# Fixture files hold CRLF on Windows, so sizes and fingerprints differ.
if(WIN32)
  expect_text(record_written ls_d/.bridge/last-sync.txt "bridge-last-sync 1\n-\tf:6:0634db17\tkeep.txt\nf:5:f67533da\tf:5:f67533da\tnew.txt\nchecksum 0c71e163\n")
else()
  expect_text(record_written ls_d/.bridge/last-sync.txt "bridge-last-sync 1\n-\tf:5:840ab20e\tkeep.txt\nf:4:6daa25f9\tf:4:6daa25f9\tnew.txt\nchecksum b0decbd7\n")
endif()
expect(record_second_sync_quiet 0 "nothing to copy\n" "" sync ls_s ls_d)
expect(record_scan_ignores_record 1 "right-only    keep.txt\n1 difference: 0 only in left, 1 only in right, 0 changed, 0 type changed\n" "" scan ls_s ls_d)

# Preview never writes the record or its folder.
file(MAKE_DIRECTORY "${TMP}/pvrec_s" "${TMP}/pvrec_d")
put(pvrec_s/a.txt "a\n")
expect(record_preview_note 0 "${first_sync}copy          a.txt\npreview: 1 to copy, 0 to update, 0 folders to create (nothing changed)\n" "" sync --preview pvrec_s pvrec_d)
expect_missing(record_preview_writes_nothing pvrec_d/.bridge)
expect(record_preview_then_sync 0 "${first_sync}copy          a.txt\nsynced: 1 copied, 0 updated, 0 folders created\n" "" sync pvrec_s pvrec_d)
expect_dir(record_sync_creates_folder pvrec_d/.bridge)
expect_missing(record_temp_left_behind pvrec_d/.bridge/last-sync.txt.tmp)

# With a record in place, the next sync names which side moved.
file(MAKE_DIRECTORY "${TMP}/det_s" "${TMP}/det_d")
put(det_s/a.txt "a1\n")
put(det_s/b.txt "b1\n")
put(det_s/c.txt "c1\n")
expect(detect_first_sync 0 "${first_sync}copy          a.txt\ncopy          b.txt\ncopy          c.txt\nsynced: 3 copied, 0 updated, 0 folders created\n" "" sync det_s det_d)
expect(detect_no_change 0 "nothing to copy\n" "" sync det_s det_d)

put(det_s/a.txt "a2\n")
expect(detect_changed_left_preview 0 "update        a.txt (changed-left)\npreview: 0 to copy, 1 to update, 0 folders to create (nothing changed)\n" "" sync --preview det_s det_d)
expect_text(detect_preview_changed_nothing det_d/a.txt "a1\n")
expect(detect_changed_left 0 "update        a.txt (changed-left)\nsynced: 0 copied, 1 updated, 0 folders created\n" "" sync det_s det_d)

put(det_d/b.txt "b dest edit\n")
expect(detect_changed_right 0 "update        b.txt (changed-right)\nsynced: 0 copied, 1 updated, 0 folders created\n" "" sync det_s det_d)
expect_text(detect_changed_right_source_wins det_d/b.txt "b1\n")

put(det_s/c.txt "c source\n")
put(det_d/c.txt "c dest\n")
expect(detect_changed_both 0 "update        c.txt (changed-both)\nsynced: 0 copied, 1 updated, 0 folders created\n" "" sync det_s det_d)
expect_text(detect_changed_both_source_wins det_d/c.txt "c source\n")

put(det_s/d.txt "d\n")
put(det_d/e.txt "e\n")
expect(detect_new_each_side 0 "copy          d.txt (new-left)\nnew-right     e.txt\nsynced: 1 copied, 0 updated, 0 folders created\n" "" sync det_s det_d)
expect(detect_new_right_becomes_known 0 "nothing to copy\n" "" sync det_s det_d)

# A source deletion is reported as a deletion, the dest copy is left
# alone for now, and it is not reported as new on the next sync.
file(REMOVE "${TMP}/det_s/a.txt")
expect(detect_deleted_left 0 "deleted-left  a.txt\nnothing to copy\n" "" sync det_s det_d)
expect_text(detect_deleted_left_keeps_dest det_d/a.txt "a2\n")
expect(detect_deleted_left_not_new_again 0 "nothing to copy\n" "" sync det_s det_d)

# A dest deletion is reported as a deletion, not as a new source
# file, and one-way sync restores it from the source.
file(REMOVE "${TMP}/det_d/b.txt")
expect(detect_deleted_right 0 "copy          b.txt (deleted-right)\nsynced: 1 copied, 0 updated, 0 folders created\n" "" sync det_s det_d)
expect_text(detect_deleted_right_restored det_d/b.txt "b1\n")

file(REMOVE "${TMP}/det_s/c.txt" "${TMP}/det_d/c.txt")
expect(detect_deleted_both 0 "deleted-both  c.txt\nnothing to copy\n" "" sync det_s det_d)
expect(detect_deleted_both_forgotten 0 "nothing to copy\n" "" sync det_s det_d)

# A conflict leaves the record exactly as it was, so the next sync
# still classifies against the last successful baseline.
file(MAKE_DIRECTORY "${TMP}/rec_s" "${TMP}/rec_d")
put(rec_s/a.txt "a\n")
expect(record_before_conflict 0 "${first_sync}copy          a.txt\nsynced: 1 copied, 0 updated, 0 folders created\n" "" sync rec_s rec_d)
file(READ "${TMP}/rec_d/.bridge/last-sync.txt" record_before)
file(MAKE_DIRECTORY "${TMP}/rec_s/x")
put(rec_s/x/in.txt "in\n")
put(rec_d/x "file\n")
expect(record_conflict_stops 1 "" "bridge: conflict at x: a file on one side and a folder on the other\nbridge: sync stopped and copied nothing\nbridge: last-sync record was not updated\n" sync rec_s rec_d)
file(READ "${TMP}/rec_d/.bridge/last-sync.txt" record_after)
if(NOT record_after STREQUAL record_before)
  message(FATAL_ERROR "record_conflict_unchanged: record changed across a conflict")
endif()
file(REMOVE "${TMP}/rec_d/x")
expect(record_after_conflict_clears 0 "mkdir         x/ (new-left)\ncopy          x/in.txt (new-left)\nsynced: 1 copied, 0 updated, 1 folder created\n" "" sync rec_s rec_d)

# If the copies land but the record cannot be written, sync says so
# and exits 3; an unchanged record is not rewritten at all, so a
# read-only dest with nothing to copy still succeeds.
if(NOT WIN32)
  execute_process(COMMAND id -u OUTPUT_VARIABLE record_uid OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(NOT record_uid STREQUAL "0")
    file(MAKE_DIRECTORY "${TMP}/rw_s" "${TMP}/rw_d")
    put(rw_s/a.txt "a1\n")
    expect(record_rw_first 0 "${first_sync}copy          a.txt\nsynced: 1 copied, 0 updated, 0 folders created\n" "" sync rw_s rw_d)
    file(READ "${TMP}/rw_d/.bridge/last-sync.txt" rw_record_before)
    file(CHMOD "${TMP}/rw_d/.bridge" PERMISSIONS OWNER_READ OWNER_EXECUTE)
    put(rw_s/a.txt "a2\n")
    expect(record_write_fails 3 "update        a.txt (changed-left)\nsynced: 0 copied, 1 updated, 0 folders created\n" "bridge: synced, but the last-sync record could not be written: cannot write the record in 'rw_d/.bridge'\nbridge: the previous record was kept, so the next sync classifies against the older baseline\n" sync rw_s rw_d)
    expect_text(record_write_fails_copy_landed rw_d/a.txt "a2\n")
    file(READ "${TMP}/rw_d/.bridge/last-sync.txt" rw_record_after)
    if(NOT rw_record_after STREQUAL rw_record_before)
      message(FATAL_ERROR "record_write_fails_keeps_old: record changed despite the failed write")
    endif()
    file(CHMOD "${TMP}/rw_d/.bridge" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
    # The copy landed, so both sides now hold the new bytes against
    # the older record: converged, nothing to copy, record refreshed.
    expect(record_write_recovers 0 "nothing to copy\n" "" sync rw_s rw_d)
    file(CHMOD "${TMP}/rw_d" "${TMP}/rw_d/.bridge" PERMISSIONS OWNER_READ OWNER_EXECUTE)
    expect(record_identical_not_rewritten 0 "nothing to copy\n" "" sync rw_s rw_d)
    file(CHMOD "${TMP}/rw_d" "${TMP}/rw_d/.bridge" PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE)
  endif()
endif()

# Ignore rules apply to the record: ignored paths are not recorded,
# and a recorded path that becomes ignored is dropped, not deleted.
file(MAKE_DIRECTORY "${TMP}/ig_s" "${TMP}/ig_d")
put(ig_s/a.txt "a\n")
put(ig_s/skip.txt "skip\n")
expect(record_ignore_first 0 "${first_sync}copy          a.txt\nsynced: 1 copied, 0 updated, 0 folders created\n" "" sync --ignore skip.txt ig_s ig_d)
file(READ "${TMP}/ig_d/.bridge/last-sync.txt" ig_record)
string(FIND "${ig_record}" "skip.txt" ig_skip_at)
if(NOT ig_skip_at EQUAL -1)
  message(FATAL_ERROR "record_ignore_not_recorded: ignored path is in the record")
endif()
expect(record_ignore_unignored_is_new 0 "copy          skip.txt (new-left)\nsynced: 1 copied, 0 updated, 0 folders created\n" "" sync ig_s ig_d)
file(REMOVE "${TMP}/ig_s/skip.txt")
expect(record_ignore_drops_not_deletes 0 "nothing to copy\n" "" sync --ignore skip.txt ig_s ig_d)
file(READ "${TMP}/ig_d/.bridge/last-sync.txt" ig_record_after)
string(FIND "${ig_record_after}" "skip.txt" ig_skip_after_at)
if(NOT ig_skip_after_at EQUAL -1)
  message(FATAL_ERROR "record_ignore_dropped: ignored path stayed in the record")
endif()
expect(record_ignore_then_unignored 0 "new-right     skip.txt\nnothing to copy\n" "" sync ig_s ig_d)
expect(record_ignore_known_again 0 "nothing to copy\n" "" sync ig_s ig_d)

# Permission mode treats the record like any other path it writes:
# no following links into or out of the state folder.
if(POSIX_MODES)
  file(MAKE_DIRECTORY "${TMP}/pmrec_s" "${TMP}/pmrec_d")
  put(pmrec_s/a.txt "a1\n")
  execute_process(COMMAND chmod 640 "${TMP}/pmrec_s/a.txt")
  expect(record_permissions_first 0 "${first_sync}copy          a.txt (mode 0640)\nsynced: 1 copied, 0 updated, 0 folders created\n" "" sync --permissions pmrec_s pmrec_d)
  expect_dir(record_permissions_folder pmrec_d/.bridge)
  execute_process(COMMAND stat -c %a "${TMP}/pmrec_d/.bridge/last-sync.txt" OUTPUT_VARIABLE record_mode OUTPUT_STRIP_TRAILING_WHITESPACE)
  if(NOT record_mode STREQUAL "644")
    message(FATAL_ERROR "record_permissions_mode: record mode is ${record_mode}, wanted 644")
  endif()
  expect(record_permissions_second 0 "nothing to copy\n" "" sync --permissions pmrec_s pmrec_d)
  put(pmrec_s/a.txt "a2\n")
  execute_process(COMMAND chmod 600 "${TMP}/pmrec_s/a.txt")
  expect(record_permissions_changed 0 "update        a.txt (mode 0640 -> 0600, changed-left)\nsynced: 0 copied, 1 updated, 0 folders created\n" "" sync --permissions pmrec_s pmrec_d)

  file(MAKE_DIRECTORY "${TMP}/pmrec_link_d/.bridge")
  put(pmrec_outside.txt "outside\n")
  file(CREATE_LINK ../../pmrec_outside.txt "${TMP}/pmrec_link_d/.bridge/last-sync.txt" SYMBOLIC)
  expect(record_permissions_link_rejected 3 "" "bridge: last-sync record 'pmrec_link_d/.bridge/last-sync.txt' is damaged: the record is not a regular file\nbridge: nothing was changed; delete that file to treat the next sync as a first sync\n" sync --permissions pmrec_s pmrec_link_d)
  expect_text(record_permissions_outside_untouched pmrec_outside.txt "outside\n")
  expect_missing(record_permissions_link_copied_nothing pmrec_link_d/a.txt)

  file(MAKE_DIRECTORY "${TMP}/pmrec_folder_d" "${TMP}/pmrec_elsewhere")
  file(CREATE_LINK ../pmrec_elsewhere "${TMP}/pmrec_folder_d/.bridge" SYMBOLIC)
  expect(record_permissions_folder_link_rejected 3 "" "bridge: last-sync record 'pmrec_folder_d/.bridge/last-sync.txt' is damaged: '.bridge' in the dest folder is not a real folder\nbridge: nothing was changed; delete that file to treat the next sync as a first sync\n" sync --permissions pmrec_s pmrec_folder_d)
  expect_missing(record_permissions_elsewhere_untouched pmrec_elsewhere/last-sync.txt)
endif()

# Folder deletions classify per path, folders included.
file(MAKE_DIRECTORY "${TMP}/dir_s/sub" "${TMP}/dir_s/empty" "${TMP}/dir_d")
put(dir_s/sub/inner.txt "inner\n")
expect(record_dir_first 0 "${first_sync}mkdir         empty/\nmkdir         sub/\ncopy          sub/inner.txt\nsynced: 1 copied, 0 updated, 2 folders created\n" "" sync dir_s dir_d)
file(REMOVE_RECURSE "${TMP}/dir_s/sub" "${TMP}/dir_s/empty")
expect(record_dir_deleted_left 0 "deleted-left  empty/\ndeleted-left  sub/\ndeleted-left  sub/inner.txt\nnothing to copy\n" "" sync dir_s dir_d)
expect_text(record_dir_deleted_left_keeps_dest dir_d/sub/inner.txt "inner\n")
file(MAKE_DIRECTORY "${TMP}/dir2_s/sub" "${TMP}/dir2_d")
put(dir2_s/sub/inner.txt "inner\n")
expect(record_dir2_first 0 "${first_sync}mkdir         sub/\ncopy          sub/inner.txt\nsynced: 1 copied, 0 updated, 1 folder created\n" "" sync dir2_s dir2_d)
file(REMOVE_RECURSE "${TMP}/dir2_d/sub")
expect(record_dir_deleted_right 0 "mkdir         sub/ (deleted-right)\ncopy          sub/inner.txt (deleted-right)\nsynced: 1 copied, 0 updated, 1 folder created\n" "" sync dir2_s dir2_d)

# A file replaced by a folder on the source side is a changed-left
# conflict, and the record is not advanced past it.
file(MAKE_DIRECTORY "${TMP}/kind_s" "${TMP}/kind_d")
put(kind_s/t.txt "t\n")
expect(record_kind_first 0 "${first_sync}copy          t.txt\nsynced: 1 copied, 0 updated, 0 folders created\n" "" sync kind_s kind_d)
file(REMOVE "${TMP}/kind_s/t.txt")
file(MAKE_DIRECTORY "${TMP}/kind_s/t.txt")
put(kind_s/t.txt/inner.txt "inner\n")
expect(record_kind_preview 1 "conflict      t.txt (changed-left)\ncopy          t.txt/inner.txt (new-left)\npreview: stopped by 1 conflict (nothing changed)\n" "" sync --preview kind_s kind_d)
expect(record_kind_conflict 1 "" "bridge: conflict at t.txt: a file on one side and a folder on the other\nbridge: sync stopped and copied nothing\nbridge: last-sync record was not updated\n" sync kind_s kind_d)

# Paths with spaces survive the record round trip everywhere, and a
# tab in a path does too where the filesystem allows one in a name.
# Windows forbids control characters in file names, tab included, so
# the tab fixture only runs where it can be created.
file(MAKE_DIRECTORY "${TMP}/tab_s" "${TMP}/tab_d")
put("tab_s/my file.txt" "spaced\n")
if(NOT WIN32)
  put("tab_s/a\tb.txt" "tabbed\n")
  expect(record_tab_first 0 "${first_sync}copy          a\tb.txt\ncopy          my file.txt\nsynced: 2 copied, 0 updated, 0 folders created\n" "" sync tab_s tab_d)
  file(READ "${TMP}/tab_d/.bridge/last-sync.txt" tab_record)
  string(FIND "${tab_record}" "a\\tb.txt" tab_escaped_at)
  if(tab_escaped_at EQUAL -1)
    message(FATAL_ERROR "record_tab_escaped: tab path is not escaped in the record")
  endif()
else()
  expect(record_tab_first 0 "${first_sync}copy          my file.txt\nsynced: 1 copied, 0 updated, 0 folders created\n" "" sync tab_s tab_d)
endif()
expect(record_tab_second 0 "nothing to copy\n" "" sync tab_s tab_d)
if(NOT WIN32)
  put("tab_s/a\tb.txt" "tabbed again\n")
  expect(record_tab_changed 0 "update        a\tb.txt (changed-left)\nsynced: 0 copied, 1 updated, 0 folders created\n" "" sync tab_s tab_d)
else()
  put("tab_s/my file.txt" "spaced again\n")
  expect(record_tab_changed 0 "update        my file.txt (changed-left)\nsynced: 0 copied, 1 updated, 0 folders created\n" "" sync tab_s tab_d)
endif()

# Deleting the record is the recovery path: the next sync is a
# first sync again and writes a fresh record.
file(MAKE_DIRECTORY "${TMP}/heal_s" "${TMP}/heal_d")
put(heal_s/a.txt "a1\n")
expect(record_heal_first 0 "${first_sync}copy          a.txt\nsynced: 1 copied, 0 updated, 0 folders created\n" "" sync heal_s heal_d)
file(REMOVE "${TMP}/heal_d/.bridge/last-sync.txt")
expect(record_missing_is_first_sync 0 "${first_sync}nothing to copy\n" "" sync heal_s heal_d)
expect(record_missing_recreated 0 "nothing to copy\n" "" sync heal_s heal_d)

# A tampered record fails its checksum and stops the sync; deleting
# it recovers, at the cost of one first sync without labels.
file(READ "${TMP}/heal_d/.bridge/last-sync.txt" heal_record)
string(REGEX REPLACE "f:[0-9]+:" "f:99:" heal_tampered "${heal_record}")
file(WRITE "${TMP}/heal_d/.bridge/last-sync.txt" "${heal_tampered}")
put(heal_s/a.txt "a2\n")
expect(record_tampered 3 "" "bridge: last-sync record 'heal_d/.bridge/last-sync.txt' is damaged: record checksum does not match its contents\nbridge: nothing was changed; delete that file to treat the next sync as a first sync\n" sync heal_s heal_d)
expect_text(record_tampered_copied_nothing heal_d/a.txt "a1\n")
file(REMOVE "${TMP}/heal_d/.bridge/last-sync.txt")
expect(record_tamper_recovery 0 "${first_sync}update        a.txt\nsynced: 0 copied, 1 updated, 0 folders created\n" "" sync heal_s heal_d)

# A truncated record is damaged, never half-read.
file(WRITE "${TMP}/heal_d/.bridge/last-sync.txt" "bridge-last-sync 1\nf:3:")
expect(record_truncated 3 "" "bridge: last-sync record 'heal_d/.bridge/last-sync.txt' is damaged: record is truncated\nbridge: nothing was changed; delete that file to treat the next sync as a first sync\n" sync --preview heal_s heal_d)

# Empty and same-folder syncs still establish a record.
file(MAKE_DIRECTORY "${TMP}/bare_s")
expect(record_missing_dest_empty 0 "${first_sync}nothing to copy\n" "" sync bare_s bare_d)
expect_text(record_empty_written bare_d/.bridge/last-sync.txt "bridge-last-sync 1\nchecksum 483e7b28\n")
expect(record_empty_second 0 "nothing to copy\n" "" sync bare_s bare_d)
put(bare_s/new.txt "new\n")
expect(record_empty_then_new 0 "copy          new.txt (new-left)\nsynced: 1 copied, 0 updated, 0 folders created\n" "" sync bare_s bare_d)

file(MAKE_DIRECTORY "${TMP}/self_sync")
put(self_sync/a.txt "a1\n")
expect(record_same_folder 0 "${first_sync}nothing to copy\n" "" sync self_sync self_sync)
expect_dir(record_same_folder_state self_sync/.bridge)
expect(record_same_folder_scan 0 "no differences\n" "" scan self_sync self_sync)
put(self_sync/a.txt "a2\n")
expect(record_same_folder_change 0 "nothing to copy\n" "" sync self_sync self_sync)
expect(record_same_folder_settled 0 "nothing to copy\n" "" sync self_sync self_sync)

# Case variants of the reserved folder are reserved too, for
# case-insensitive filesystems where they are the same folder.
file(MAKE_DIRECTORY "${TMP}/case_a/.Bridge" "${TMP}/case_b/.BRIDGE")
put(case_a/.Bridge/state.txt "left")
put(case_b/.BRIDGE/state.txt "right")
put(case_a/keep.txt "keep")
put(case_b/keep.txt "keep")
expect(record_reserved_case_variants 0 "no differences\n" "" scan case_a case_b)
# Syncing into a dest whose state folder is a case variant still
# establishes the record, inside that same folder on a
# case-insensitive filesystem, and leaves its other contents alone.
expect(record_case_variant_first_sync 0 "${first_sync}nothing to copy\n" "" sync case_a case_b)
expect(record_case_variant_second_sync 0 "nothing to copy\n" "" sync case_a case_b)
expect_text(record_case_variant_state_kept case_b/.BRIDGE/state.txt "right")

message(STATUS "bridge checks passed: ${checks}")

# Staging directories left by a killed operation are not sync inputs.
file(MAKE_DIRECTORY "${TMP}/stage_scan_l/sub/.bridge-stage-0123456789abcdef"
                    "${TMP}/stage_scan_r/sub/.BRIDGE-STAGE-ABCDEF0123456789")
put(stage_scan_l/sub/.bridge-stage-0123456789abcdef/new "partial left bytes")
put(stage_scan_r/sub/.BRIDGE-STAGE-ABCDEF0123456789/new "partial right bytes")
expect(stage_names_reserved 0 "no differences\n" "" scan stage_scan_l stage_scan_r)
put(stage_scan_l/sub/.bridge-stage-0123456789abcdeg "real user file")
expect(stage_near_match_scanned 1 "left-only     sub/.bridge-stage-0123456789abcdeg\n1 difference: 1 only in left, 0 only in right, 0 changed, 0 type changed\n" ""
       scan stage_scan_l stage_scan_r)

if(NOT WIN32)
  file(MAKE_DIRECTORY "${TMP}/atomic_link_source" "${TMP}/atomic_link_dest" "${TMP}/atomic_link_outside")
  put(atomic_link_source/file "new")
  put(atomic_link_outside/last-sync.txt "untouched")
  file(CREATE_LINK ../atomic_link_outside "${TMP}/atomic_link_dest/.bridge" SYMBOLIC)
  expect(atomic_state_link_refused 3 "" "bridge: last-sync record 'atomic_link_dest/.bridge/last-sync.txt' is damaged: '.bridge' in the dest folder is not a folder\nbridge: nothing was changed; delete that file to treat the next sync as a first sync\n" sync atomic_link_source atomic_link_dest)
  expect_missing(atomic_state_link_never_copies atomic_link_dest/file)
  expect_text(atomic_state_link_never_touches_other_root atomic_link_outside/last-sync.txt "untouched")
endif()

file(MAKE_DIRECTORY "${TMP}/empty_journal")
expect(log_missing_journal 0 "no sync log entries\n" "" log empty_journal)
expect_missing(log_view_does_not_create_state empty_journal/.bridge)
expect(log_invalid_limit 2 "" "bridge: log --limit needs a count from 1 to 100\n${usage}" log --limit 101 empty_journal)
expect(log_missing_dest 2 "" "bridge: log needs one destination folder, DEST\n${usage}" log)
