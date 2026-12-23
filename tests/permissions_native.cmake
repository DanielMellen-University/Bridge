file(MAKE_DIRECTORY "${TMP}/dir")
file(WRITE "${TMP}/dir/file" "test bytes")
if(PLATFORM STREQUAL "posix")
  file(REMOVE "${TMP}/link" "${TMP}/dangling")
  file(CREATE_LINK dir "${TMP}/link" SYMBOLIC)
  file(CREATE_LINK absent "${TMP}/dangling" SYMBOLIC)
endif()
execute_process(
  COMMAND "${CMAKE_COMMAND}" -E env RELIC_LEAK_CHECK=1 "${EXE}" "${PLATFORM}" "${TMP}"
  RESULT_VARIABLE code OUTPUT_VARIABLE out ERROR_VARIABLE err)
if(NOT code STREQUAL "0" OR NOT out STREQUAL "" OR NOT err STREQUAL "")
  message(FATAL_ERROR "permission binding failed (${code}): ${out}${err}")
endif()
