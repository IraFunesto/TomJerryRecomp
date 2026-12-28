cmake_minimum_required(VERSION 3.20)
set(PSXRECOMP_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/psxrecomp" CACHE PATH
    "Path to psxrecomp")
if(NOT EXISTS "${PSXRECOMP_ROOT}/runtime/runtime.cmake")
    message(FATAL_ERROR
        "PSXRecomp runtime is missing: ${PSXRECOMP_ROOT}/runtime/runtime.cmake\n"
        "This project expects the psxrecomp framework checkout at ${PSXRECOMP_ROOT}.\n"
        "Run: git submodule update --init --recursive\n"
        "If psxrecomp/ is not a submodule, set -DPSXRECOMP_ROOT=<path-to-psxrecomp>.")
endif()

project(TomJerryRecomp LANGUAGES C CXX)

# --- Opt-in product surfaces (OFF by default in the framework) -------------
# Scaffold prompts / flags fill these. Without recomp-ui, PSX_RECOMP_UI is OFF.
# Setup-host CI requires WIZARD_CMAKE_BLOCK / ENABLE_SETUP_WIZARD (FORCE_SETUP_HOST
# alone does not open first-run / Generate & rebuild).
# recomp-ui submodule present (PSX_RECOMP_UI defaults ON).
# Netplay (2-player title). Also required to compile at all: the runtime's
# main.cpp includes recomp_net/host_relay.h unconditionally, and that include
# path only exists with PSX_NETPLAY=ON (the framework default is OFF).
if(EXISTS "${PSXRECOMP_ROOT}/lib/recomp-net/CMakeLists.txt")
    set(PSX_NETPLAY ON CACHE BOOL "Link recomp-net delay-sync netplay" FORCE)
endif()
set(PSX_SETUP_WIZARD ON CACHE BOOL
    "Advertise first-run setup wizard + Generate & rebuild in recomp-ui" FORCE)
include("${PSXRECOMP_ROOT}/runtime/runtime.cmake")

# This project's own mod catalog. The FRAMEWORK stages it -- together with its
# builtin psx.* packages -- into <exe-dir>/mods/bundled, and refuses to
# configure if a catalog exists here but is not declared. Never copy it by
# hand: five titles did, and framework 4cc04be3's rename of the staged
# directory broke all five silently (bead beads-eio.3.101).
set(PSX_PRELOADED_MODS "${CMAKE_CURRENT_SOURCE_DIR}/mods/preloaded")
if(NOT IS_DIRECTORY "${PSX_PRELOADED_MODS}")
    set(PSX_PRELOADED_MODS "NONE")
endif()

# The game as plain C (tools/port): made beside the usual generated code, from
# the player's own disc; the usual code stays the default.
option(TJ_PORT "Build the ported game code of build-port-gen/port" OFF)
set(_TJ_FULL_GLOB "generated/SLES_031.81_full_*.c")
set(_TJ_PORT_ARGS "")
if(TJ_PORT)
    set(_TJ_PORT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/build-port-gen/port")
    set(_TJ_FULL_GLOB "${_TJ_PORT_DIR}/SLES_031.81_full_*.c")
    set(_TJ_PORT_ARGS GAME_OVERLAY_STATIC_C "${_TJ_PORT_DIR}/overlays_static.c")
endif()

psxrecomp_add_game_runtime(psx-runtime
    ${_TJ_PORT_ARGS}
    PRELOADED_MODS_DIR "${PSX_PRELOADED_MODS}"
    # ENABLE_NETPLAY_IF_PRESENT
    # NETPLAY_LOBBY_URL "ws://netplay.retcomm.net:8765"
    ENABLE_SETUP_WIZARD
    WINDOW_TITLE "TomJerry Recompiled"
    DEFAULT_GAME_CONFIG_PATH "game.toml"
    MAX_PLAYERS 4
    LAUNCHER_BOXART "${CMAKE_CURRENT_SOURCE_DIR}/launcher_assets/img/boxart.tga"
    APP_ICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/psxrecomp.ico"
    GEN_MARKER "generated/SLES_031.81_dispatch.c"
    GEN_FULL_GLOB "${_TJ_FULL_GLOB}"
    # Loads come from the extracted files (plugins/tomjerry_disc_files.c):
    # the CD speed-ups are not needed, and Fast Loading would also speed the
    # game up while the music streams.
    EXCLUDE_BUILTIN_MODS
        psx.enhancement.cd-speed
        psx.enhancement.fast-loading
    CODEGEN_SETUP_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/codegen_setup.c"
)

# Stage runtime configs next to the exe for direct build/ launches. Only copy
# files that exist — never fail POST_BUILD when game_options.toml is absent.
foreach(_PSX_RUNTIME_CONFIG game.toml game_options.toml)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/${_PSX_RUNTIME_CONFIG}")
        add_custom_command(TARGET psx-runtime POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/${_PSX_RUNTIME_CONFIG}"
                "$<TARGET_FILE_DIR:psx-runtime>/${_PSX_RUNTIME_CONFIG}"
            COMMENT "Staging ${_PSX_RUNTIME_CONFIG}"
            VERBATIM)
    endif()
endforeach()

if(TJ_PORT)
    target_sources(psx-runtime PRIVATE
        "${_TJ_PORT_DIR}/port_fns.c"
        "${PSXRECOMP_ROOT}/runtime/src/psx_port.c")
    target_compile_definitions(psx-runtime PRIVATE PSX_PORT=1)
    target_include_directories(psx-runtime PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/generated")
endif()

# Game-owned trusted plugin: widescreen mod for Tom and Jerry.
target_sources(psx-runtime PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/plugins/mod_tomjerry_widescreen.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/plugins/tomjerry_disc_files.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/plugins/tomjerry_levels.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/plugins/tomjerry_unlock.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/plugins/tomjerry_settings.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/plugins/tomjerry_native.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/plugins/tomjerry_pad.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/plugins/tomjerry_book.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/plugins/tomjerry_cast.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/plugins/tomjerry_four.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/plugins/tomjerry_over.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/plugins/tomjerry_buttons.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/plugins/tomjerry_kennel.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/plugins/tomjerry_quick.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/plugins/tomjerry_ready.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/plugins/tomjerry_watch.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/plugins/tomjerry_emote.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/plugins/tomjerry_outside.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/plugins/tomjerry_wide.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/plugins/tomjerry_show.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/plugins/tomjerry_memory.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/plugins/tomjerry_60fps.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/plugins/tomjerry_online.c")
file(GLOB _TJ_PLUGINS "${CMAKE_CURRENT_SOURCE_DIR}/plugins/*.c")
set_source_files_properties(${_TJ_PLUGINS} PROPERTIES
    COMPILE_OPTIONS "-include;${CMAKE_CURRENT_SOURCE_DIR}/plugins/tomjerry_fast.h")
