add_library(nitro_core OBJECT NESSystem.cpp)
set_property(TARGET nitro_core PROPERTY CXX_STANDARD 23)
set_property(TARGET nitro_core PROPERTY CXX_STANDARD_REQUIRED ON)
target_include_directories(nitro_core PRIVATE ${PROJECT_SOURCE_DIR})
target_compile_options(nitro_core PRIVATE -g)

if (NITRO_PGO_DIR)
    set_source_files_properties(NESSystem.cpp PROPERTIES OBJECT_DEPENDS ${NITRO_PGO_DIR}.stamp)
    add_dependencies(nitro_core nitro_core_profile)
    target_compile_options(nitro_core PRIVATE
        -fprofile-use=${NITRO_PGO_DIR} -fprofile-partial-training -Wno-missing-profile)
endif()
