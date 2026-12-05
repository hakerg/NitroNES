file(REMOVE_RECURSE "${PROFILE_DIR}")
execute_process(
    COMMAND "${TRAINER}" --frames 300 --runs 1 --warmup 30
    RESULT_VARIABLE result
    OUTPUT_QUIET)
if (NOT result EQUAL 0)
    message(FATAL_ERROR "PGO: trening ${TRAINER} nie powiodl sie (${result})")
endif()

string(REPLACE "/" "#" trained "${TRAINED_OBJECT}.gcda")
string(REPLACE "/" "#" profiled "${PROFILED_OBJECT}.gcda")
file(GLOB_RECURSE profiles "${PROFILE_DIR}/*${trained}")
if (NOT profiles)
    message(FATAL_ERROR "PGO: brak profilu ${trained} w ${PROFILE_DIR}")
endif()
foreach (profile IN LISTS profiles)
    get_filename_component(dir "${profile}" DIRECTORY)
    file(RENAME "${profile}" "${dir}/${profiled}")
endforeach()
