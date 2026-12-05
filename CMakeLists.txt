# CMakeLists.txt: projekt CMake dla elementu NitroNES
cmake_minimum_required (VERSION 3.24)

project ("NitroNES" CXX C)

# --- AUTOMATYCZNE POBIERANIE SDL3 ---
include(FetchContent)

FetchContent_Declare(
  SDL3
  GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
  GIT_TAG        main  # Pobiera najnowszą stabilną wersję SDL3
)

# Wyłączamy budowanie testów i przykładów SDL3, aby projekt kompilował się znacznie szybciej
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)

# Linkowanie statyczne — brak SDL3.dll przy exe
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON  CACHE BOOL "" FORCE)

# Pobierz i dołącz SDL3 do projektu
FetchContent_MakeAvailable(SDL3)

# --- AUTOMATYCZNE POBIERANIE DEAR IMGUI ---
FetchContent_Declare(
  imgui
  GIT_REPOSITORY https://github.com/ocornut/imgui.git
  GIT_TAG        docking
)
FetchContent_MakeAvailable(imgui)

# ------------------------------------
# Rdzen emulatora - osobna jednostka kompilacji optymalizowana profilem (PGO)
# z treningu nes_bench. Obiekty rdzenia sa pierwsze na liscie linkowania,
# zeby linker wybral ich (profilowane) kopie funkcji inline.
# ------------------------------------
option(NITRO_PGO "Optymalizuj rdzen profilem z treningu nes_bench" ON)

add_library(nitro_core OBJECT src/core/NESSystem.cpp)
set_property(TARGET nitro_core PROPERTY CXX_STANDARD 23)
set_property(TARGET nitro_core PROPERTY CXX_STANDARD_REQUIRED ON)
target_include_directories(nitro_core PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(nitro_core PRIVATE -g)

if (NITRO_PGO AND NOT CMAKE_BUILD_TYPE STREQUAL "Debug")
    set(NITRO_PGO_DIR ${CMAKE_BINARY_DIR}/pgo)

    add_library(nitro_core_pgo_gen OBJECT src/core/NESSystem.cpp)
    set_property(TARGET nitro_core_pgo_gen PROPERTY CXX_STANDARD 23)
    target_include_directories(nitro_core_pgo_gen PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_options(nitro_core_pgo_gen PRIVATE -fprofile-generate=${NITRO_PGO_DIR})

    add_executable(nes_bench_pgo_gen $<TARGET_OBJECTS:nitro_core_pgo_gen> test/nes_bench_main.cpp)
    set_property(TARGET nes_bench_pgo_gen PROPERTY CXX_STANDARD 23)
    target_include_directories(nes_bench_pgo_gen PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_options(nes_bench_pgo_gen PRIVATE -fprofile-generate -static-libgcc -static-libstdc++ -static)

    add_custom_command(
        OUTPUT ${NITRO_PGO_DIR}.stamp
        COMMAND ${CMAKE_COMMAND}
            -DTRAINER=$<TARGET_FILE:nes_bench_pgo_gen>
            -DPROFILE_DIR=${NITRO_PGO_DIR}
            -DTRAINED_OBJECT_DIR=nitro_core_pgo_gen.dir
            -DPROFILED_OBJECT_DIR=nitro_core.dir
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/pgo_train.cmake
        COMMAND ${CMAKE_COMMAND} -E touch ${NITRO_PGO_DIR}.stamp
        DEPENDS nes_bench_pgo_gen ${CMAKE_CURRENT_SOURCE_DIR}/cmake/pgo_train.cmake
        COMMENT "PGO: trening rdzenia na nes_bench"
        VERBATIM)
    add_custom_target(nitro_core_profile DEPENDS ${NITRO_PGO_DIR}.stamp)
    add_dependencies(nitro_core nitro_core_profile)
    target_compile_options(nitro_core PRIVATE
        -fprofile-use=${NITRO_PGO_DIR} -fprofile-partial-training -Wno-missing-profile)
endif()

# Dodaj główne źródło pliku wykonywalnego
add_library(NitroNESResources OBJECT resources.rc)
add_executable(NitroNES WIN32 $<TARGET_OBJECTS:nitro_core> "src/NitroNES.cpp" $<TARGET_OBJECTS:NitroNESResources>)
set_property(TARGET NitroNES PROPERTY OUTPUT_NAME "NitroNES")

# Ustawienie standardu C++23
set_property(TARGET NitroNES PROPERTY CXX_STANDARD 23)
set_property(TARGET NitroNES PROPERTY CXX_STANDARD_REQUIRED ON)

# Dodaj pliki źródłowe ImGui oraz backendy (SDL3 + SDL_Renderer) do kompilacji
target_sources(NitroNES PRIVATE
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_demo.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp
    #${imgui_SOURCE_DIR}/backends/imgui_impl_sdlrenderer3.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdlgpu3.cpp
)

# Dodaj ścieżki include, żeby kompilator widział nagłówki <imgui.h> oraz <imgui_impl_...h>
target_include_directories(NitroNES PRIVATE
    ${imgui_SOURCE_DIR}
    ${imgui_SOURCE_DIR}/backends
)

# Połącz z SDL3 statycznie
target_link_libraries(NitroNES PRIVATE SDL3::SDL3-static)
target_link_options(NitroNES PRIVATE -static-libgcc -static-libstdc++ -static $<$<CONFIG:Release>:-Wl,--strip-debug>)

# ------------------------------------
# Testy automatyczne
# ------------------------------------
add_executable(nes_test $<TARGET_OBJECTS:nitro_core> test/nes_test_main.cpp)
set_property(TARGET nes_test PROPERTY CXX_STANDARD 23)
set_property(TARGET nes_test PROPERTY CXX_STANDARD_REQUIRED ON)
target_include_directories(nes_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_options(nes_test PRIVATE -static-libgcc -static-libstdc++ -static)

add_executable(accuracy_coin $<TARGET_OBJECTS:nitro_core> test/accuracy_coin_main.cpp)
set_property(TARGET accuracy_coin PROPERTY CXX_STANDARD 23)
set_property(TARGET accuracy_coin PROPERTY CXX_STANDARD_REQUIRED ON)
target_include_directories(accuracy_coin PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_options(accuracy_coin PRIVATE -static-libgcc -static-libstdc++ -static)

# ------------------------------------
# Narzedzia wydajnosciowe
# ------------------------------------
add_executable(nes_bench $<TARGET_OBJECTS:nitro_core> test/nes_bench_main.cpp)
set_property(TARGET nes_bench PROPERTY CXX_STANDARD 23)
set_property(TARGET nes_bench PROPERTY CXX_STANDARD_REQUIRED ON)
target_include_directories(nes_bench PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(nes_bench PRIVATE -g)
target_link_options(nes_bench PRIVATE -static-libgcc -static-libstdc++ -static)

add_executable(sampler test/sampler_main.cpp)
set_property(TARGET sampler PROPERTY CXX_STANDARD 23)
target_link_libraries(sampler PRIVATE psapi winmm)
target_link_options(sampler PRIVATE -static-libgcc -static-libstdc++ -static)
