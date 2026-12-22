# Build-time wrapper invoking edgecase_bin2c with portable stdout capture (VERBATIM-safe).
execute_process(
    COMMAND "${BIN2C}" -u8 "${INPUT}" "${SYMBOL}"
    OUTPUT_FILE "${OUTPUT}"
    RESULT_VARIABLE _rc
)
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "edgecase_bin2c failed (exit ${_rc}) while embedding ${INPUT}")
endif()
