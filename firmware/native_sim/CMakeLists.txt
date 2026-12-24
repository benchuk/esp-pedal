cmake_minimum_required(VERSION 3.16)
project(esp_pedal_native_sim C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

set(FW_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")
set(SDK_DIR "${FW_ROOT}/sdk")
set(METERS_DIR "${FW_ROOT}/meters")
set(EFFECTS_DIR "${FW_ROOT}/effects")
set(MAC_SIM_SRC "${FW_ROOT}/mac_sim/src")

# Allow standalone bundle layout where ep_sim_engine.c lives in engine/
if(EXISTS "${FW_ROOT}/engine/ep_sim_engine.c")
    set(ENGINE_DIR "${FW_ROOT}/engine")
else()
    set(ENGINE_DIR "${MAC_SIM_SRC}")
endif()

set(CORE_WARN -Wall -Wextra -Wpedantic)
set(SIM_WARN  -Wall -Wextra -Wpedantic -Werror)

# ---------- Portable C11 Effect Objects (same sources as ESP32-S3) ----------
set(FX_NAMES over_drive fuzz octave_fuzz echo flanger optical_vibe)
set(FX_FILES
    "overdrive:fx_overdrive.c"
    "fuzz:fx_fuzz.c"
    "octave_fuzz:fx_octave_fuzz.c"
    "echo:fx_echo.c"
    "flanger:fx_flanger.c"
    "optical_vibe:fx_optical_vibe.c"
    "vox_morph:fx_vox_morph.c"
    "asym_drive:fx_asym_drive.c"
    "mid_drive:fx_mid_drive.c"
    "analog_chorus:fx_analog_chorus.c"
    "tremolo:fx_tremolo.c"
    "spatial_4d:fx_spatial_4d.c"
    "poly_overtone:fx_poly_overtone.c"
    "dynamic_wah:fx_dynamic_wah.c"
    "phase_shifter:fx_phase_shifter.c"
    "vibrato:fx_vibrato.c"
    "rotary:fx_rotary.c"
)

set(FX_OBJ_LIBS "")
foreach(entry ${FX_FILES})
    string(REPLACE ":" ";" parts "${entry}")
    list(GET parts 0 fx_name)
    list(GET parts 1 fx_file)
    set(tgt "ep_fx_obj_${fx_name}")
    add_library(${tgt} OBJECT "${EFFECTS_DIR}/${fx_file}")
    target_include_directories(${tgt} PRIVATE "${SDK_DIR}" "${METERS_DIR}")
    target_compile_definitions(${tgt} PRIVATE "ep_effect_descriptor=ep_fx_${fx_name}")
    target_compile_options(${tgt} PRIVATE ${CORE_WARN})
    list(APPEND FX_OBJ_LIBS $<TARGET_OBJECTS:${tgt}>)
endforeach()

# ---------- Portable DSP Core Static Library ----------
find_package(Threads REQUIRED)

add_library(esp_pedal_core STATIC
    ${FX_OBJ_LIBS}
    "${METERS_DIR}/dsp_meters.c"
    "${ENGINE_DIR}/ep_sim_engine.c"
)
target_include_directories(esp_pedal_core PUBLIC "${SDK_DIR}" "${METERS_DIR}" "${ENGINE_DIR}")
target_compile_definitions(esp_pedal_core PRIVATE _DEFAULT_SOURCE)
target_compile_options(esp_pedal_core PRIVATE ${CORE_WARN})
target_link_libraries(esp_pedal_core PUBLIC Threads::Threads m)

# ---------- SDL2 & Zlib ----------
find_package(ZLIB REQUIRED)
find_package(SDL2 QUIET)
if(NOT SDL2_FOUND)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(SDL2 REQUIRED sdl2)
endif()

# ---------- Native Desktop Simulator Executable ----------
add_executable(esp-pedal-sim
    src/sim_main.c
    src/ep_gfx.c
    src/ep_lcd_apps.c
    src/wav_loader.c
)
target_include_directories(esp-pedal-sim PRIVATE src "${SDK_DIR}" "${METERS_DIR}" "${ENGINE_DIR}")
target_compile_definitions(esp-pedal-sim PRIVATE _POSIX_C_SOURCE=200809L)
if(APPLE)
    target_compile_definitions(esp-pedal-sim PRIVATE _DARWIN_C_SOURCE)
endif()
target_compile_options(esp-pedal-sim PRIVATE ${SIM_WARN})
target_link_libraries(esp-pedal-sim PRIVATE esp_pedal_core ZLIB::ZLIB Threads::Threads m)

if(TARGET SDL2::SDL2)
    target_link_libraries(esp-pedal-sim PRIVATE SDL2::SDL2)
else()
    target_include_directories(esp-pedal-sim PRIVATE ${SDL2_INCLUDE_DIRS})
    target_link_libraries(esp-pedal-sim PRIVATE ${SDL2_LIBRARIES})
endif()
