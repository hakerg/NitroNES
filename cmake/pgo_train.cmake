file(REMOVE_RECURSE "${PROFILE_DIR}")
execute_process(
    COMMAND "${TRAINER}" --frames 300 --runs 1 --warmup 30
    RESULT_VARIABLE result
    OUTPUT_QUIET)
if (NOT result EQUAL 0)
    message(FATAL_ERROR "PGO: trening ${TRAINER} nie powiodl sie (${result})")
endif()

file(GLOB_RECURSE profiles "${PROFILE_DIR}/*${TRAINED_OBJECT_DIR}*.gcda")
if (NOT profiles)
    message(FATAL_ERROR "PGO: brak profilu ${TRAINED_OBJECT_DIR} w ${PROFILE_DIR}")
endif()
foreach (profile IN LISTS profiles)
    string(REPLACE "${TRAINED_OBJECT_DIR}" "${PROFILED_OBJECT_DIR}" target "${profile}")
    file(RENAME "${profile}" "${target}")
endforeach()
