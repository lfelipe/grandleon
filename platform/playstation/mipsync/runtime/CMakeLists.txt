cmake_minimum_required(VERSION 3.21)
project(grandleon_mipsync_ps1 LANGUAGES C CXX ASM)

foreach(required IN ITEMS GRANDLEON_SOURCE_ROOT GRANDLEON_LIBSTDCXX_TREE
        GRANDLEON_PSN00B_ARCHIVE_ROOT PSN00BSDK_ROOT PLAYSTATION_NUGGET)
    if(NOT DEFINED ${required})
        message(FATAL_ERROR "${required} is required")
    endif()
endforeach()
if(NOT EXISTS "${GRANDLEON_LIBSTDCXX_TREE}")
    message(FATAL_ERROR "GCC 12.3 tree.cc is missing")
endif()

set(grandleon_nugget_sources
    "${PLAYSTATION_NUGGET}/common/crt0/crt0cxx.s"
    "${PLAYSTATION_NUGGET}/common/crt0/cxxglue.c"
    "${PLAYSTATION_NUGGET}/common/crt0/memory-c.c"
    "${PLAYSTATION_NUGGET}/common/crt0/memory-s.s"
    "${PLAYSTATION_NUGGET}/common/syscalls/printf.s"
)
add_library(grandleon_mipsync_nugget STATIC ${grandleon_nugget_sources})
target_include_directories(grandleon_mipsync_nugget PRIVATE "${PLAYSTATION_NUGGET}")

add_executable(grandleon_mipsync
    main.c scene_adapter.c game_bridge.cpp grandleon_audio.c generated/audio_data.c
    "${GRANDLEON_SOURCE_ROOT}/engine/core/src/random.cpp"
    "${GRANDLEON_SOURCE_ROOT}/engine/core/src/version.cpp"
    "${GRANDLEON_SOURCE_ROOT}/engine/campaign/src/graph.cpp"
    "${GRANDLEON_SOURCE_ROOT}/engine/campaign/src/identity.cpp"
    "${GRANDLEON_SOURCE_ROOT}/engine/campaign/src/outcome.cpp"
    "${GRANDLEON_SOURCE_ROOT}/engine/campaign/src/save.cpp"
    "${GRANDLEON_SOURCE_ROOT}/engine/campaign/src/state.cpp"
    "${GRANDLEON_SOURCE_ROOT}/engine/campaign_runtime/src/battle_experience.cpp"
    "${GRANDLEON_SOURCE_ROOT}/engine/simulation/src/encounter.cpp"
    "${GRANDLEON_SOURCE_ROOT}/engine/tactics/src/policy.cpp"
    "${GRANDLEON_SOURCE_ROOT}/platform/storage/src/slot_storage.cpp"
    "${GRANDLEON_SOURCE_ROOT}/platform/storage/src/byte_window_storage.cpp"
    "${GRANDLEON_SOURCE_ROOT}/platform/playstation/src/psx_card.cpp"
    "${GRANDLEON_SOURCE_ROOT}/platform/playstation/src/psx_runtime.cpp"
    "${GRANDLEON_SOURCE_ROOT}/platform/playstation/src/psx_arith.c"
    "${GRANDLEON_LIBSTDCXX_TREE}"
    runtime/fixedp.c runtime/mipsync_gte.c runtime/lookat.c runtime/lighting.c
    runtime/color_grading.c runtime/gpu_transfer.c runtime/gpu_readback.c
    runtime/render.c runtime/textures.c
    generated/scene_data.c generated/mesh_data.c generated/textures_data.c
    generated/simulation_data.cpp
)
set_target_properties(grandleon_mipsync PROPERTIES OUTPUT_NAME grandleon_mipsync SUFFIX ".elf")
option(GRANDLEON_MIPSYNC_FLOOR_PROJECTION_SHARING "Share projections across floor texture seams" ON)
if(NOT GRANDLEON_MIPSYNC_FLOOR_PROJECTION_SHARING)
    set_property(SOURCE generated/mesh_data.c APPEND PROPERTY COMPILE_DEFINITIONS
        GRANDLEON_MIPSYNC_NO_FLOOR_PROJECTION_SHARING=1)
endif()
option(GRANDLEON_MIPSYNC_FRAME_TELEMETRY "Emit the blocking frame-budget report for console probes" OFF)
target_compile_definitions(grandleon_mipsync PRIVATE
    GRANDLEON_MIPSYNC_FRAME_TELEMETRY=$<BOOL:${GRANDLEON_MIPSYNC_FRAME_TELEMETRY}>)
option(GRANDLEON_MIPSYNC_HISTORY_TRIAL "Enable the battle history reader trial" OFF)
if(GRANDLEON_MIPSYNC_HISTORY_TRIAL)
    if(NOT GRANDLEON_MIPSYNC_CAMPAIGN)
        message(FATAL_ERROR "The battle history trial requires the PlayStation campaign runtime.")
    endif()
    target_compile_definitions(grandleon_mipsync PRIVATE GRANDLEON_MIPSYNC_HISTORY_TRIAL=1)
endif()
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/generated/simulation_data.cpp"
    GRANDLEON_STAGE_MERCHANT REGEX "definition[.]battle_merchant=" LIMIT_COUNT 1)
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/generated/simulation_data.cpp"
    GRANDLEON_STAGE_SIGHT REGEX "definition[.]allied_sight_radius=" LIMIT_COUNT 1)
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/generated/grandleon_simulation.hpp"
    GRANDLEON_CAMPAIGN_SIGHT REGEX "grandleon_generated_sight_fingerprint =" LIMIT_COUNT 1)
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/generated/grandleon_simulation.hpp"
    GRANDLEON_CAMPAIGN_WORN REGEX "grandleon_generated_worn_fingerprint =" LIMIT_COUNT 1)
if(GRANDLEON_CAMPAIGN_WORN)
    if(NOT GRANDLEON_MIPSYNC_CAMPAIGN)
        message(FATAL_ERROR "PlayStation weapon condition requires the campaign runtime.")
    endif()
    target_compile_definitions(grandleon_mipsync PRIVATE GRANDLEON_WEAPON_CONDITION=1)
endif()
if(GRANDLEON_CAMPAIGN_SIGHT AND GRANDLEON_MIPSYNC_CAMPAIGN)
    target_compile_definitions(grandleon_mipsync PRIVATE GRANDLEON_MIPSYNC_SIGHT_SAVE=1)
endif()
if((GRANDLEON_STAGE_MERCHANT OR GRANDLEON_CAMPAIGN_SIGHT OR GRANDLEON_CAMPAIGN_WORN) AND GRANDLEON_MIPSYNC_CAMPAIGN)
    target_sources(grandleon_mipsync PRIVATE "${GRANDLEON_SOURCE_ROOT}/platform/client/src/merchant_journal.cpp")
endif()
if((GRANDLEON_STAGE_MERCHANT OR GRANDLEON_STAGE_SIGHT OR GRANDLEON_CAMPAIGN_WORN) AND GRANDLEON_MIPSYNC_CAMPAIGN)
    target_sources(grandleon_mipsync PRIVATE "${GRANDLEON_SOURCE_ROOT}/platform/client/src/battle_journal.cpp")
    target_compile_definitions(grandleon_mipsync PRIVATE GRANDLEON_MIPSYNC_BATTLE_JOURNAL=1)
endif()
if(GRANDLEON_STAGE_MERCHANT AND GRANDLEON_MIPSYNC_CAMPAIGN)
    target_compile_definitions(grandleon_mipsync PRIVATE GRANDLEON_MIPSYNC_MERCHANT=1)
endif()
if(GRANDLEON_STAGE_SIGHT)
    if(NOT GRANDLEON_MIPSYNC_CAMPAIGN)
        message(FATAL_ERROR "PlayStation allied sight requires the campaign runtime.")
    endif()
    target_compile_definitions(grandleon_mipsync PRIVATE GRANDLEON_MIPSYNC_SIGHT=1)
else()
    target_compile_definitions(grandleon_mipsync PRIVATE GRANDLEON_SIMULATION_WITHOUT_ALLIED_SIGHT=1)
endif()
target_compile_features(grandleon_mipsync PRIVATE cxx_std_17)
target_compile_options(grandleon_mipsync PRIVATE -Os -flto)
if(GRANDLEON_MIPSYNC_FAST_WORLD_VISIBILITY)
    target_compile_definitions(grandleon_mipsync PRIVATE PS1_RENDER_FAST_WORLD_VISIBILITY=1)
endif()
if(GRANDLEON_MIPSYNC_FAST_CACHED_FLAT_MESH)
    target_compile_definitions(grandleon_mipsync PRIVATE PS1_RENDER_FAST_CACHED_FLAT_MESH=1)
endif()
if(GRANDLEON_MIPSYNC_PACKED_CACHED_FACES)
    target_compile_definitions(grandleon_mipsync PRIVATE PS1_RENDER_PACKED_CACHED_FACES=1)
endif()
# Optimize the complete stage together without changing its rendered detail.
target_link_options(grandleon_mipsync PRIVATE -flto)
# Backend-generated MIPS-I arithmetic calls appear after LTO's reachability
# pass. Keep their implementations as native objects so they remain available.
set_source_files_properties(
    "${GRANDLEON_SOURCE_ROOT}/platform/playstation/src/psx_arith.c"
    PROPERTIES COMPILE_OPTIONS "-fno-lto")
# Turn resolution and campaign/menu code run outside the renderer's hot loops.
# Avoid duplicating inlined C++ helpers into every stage; retain the renderer's
# full gameplay/audio/stack RAM reserves.
get_target_property(grandleon_stage_sources grandleon_mipsync SOURCES)
foreach(stage_source IN LISTS grandleon_stage_sources)
    if(stage_source MATCHES "\\.cpp$")
        set_source_files_properties("${stage_source}" PROPERTIES COMPILE_OPTIONS "-Os;-flto")
    endif()
endforeach()
target_include_directories(grandleon_mipsync PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}"
    "$<$<COMPILE_LANGUAGE:C>:${PSN00BSDK_ROOT}/include/libpsn00b>"
    "${GRANDLEON_SOURCE_ROOT}/engine/core/include"
    "${GRANDLEON_SOURCE_ROOT}/engine/campaign/include"
    "${GRANDLEON_SOURCE_ROOT}/engine/campaign_runtime/include"
    "${GRANDLEON_SOURCE_ROOT}/engine/package_runtime/include"
    "${GRANDLEON_SOURCE_ROOT}/engine/package_format/include"
    "${GRANDLEON_SOURCE_ROOT}/engine/simulation/include"
    "${GRANDLEON_SOURCE_ROOT}/engine/tactics/include"
    "${GRANDLEON_SOURCE_ROOT}/platform/view/include"
    "${GRANDLEON_SOURCE_ROOT}/platform/client/include"
    "${GRANDLEON_SOURCE_ROOT}/platform/storage/include"
    "${GRANDLEON_SOURCE_ROOT}/platform/playstation/src"
)
if(GRANDLEON_MIPSYNC_CAMPAIGN)
    # The generator emits immutable mesh descriptors, vertices, triangle indices and aliases.
    target_compile_definitions(grandleon_mipsync PRIVATE
        GRANDLEON_MIPSYNC_CAMPAIGN=1
        PS1_RENDER_KEEP_IMMUTABLE_VISIBILITY_TOPOLOGY=1
        PS1_RENDER_REUSE_DISABLED_ENTITY_CACHE=1)
endif()
if(GRANDLEON_MIPSYNC_CAMPAIGN_PROBE)
    target_compile_definitions(grandleon_mipsync PRIVATE
        GRANDLEON_MIPSYNC_CAMPAIGN_PROBE=1)
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/generated/scene-metrics.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/generated/grandleon_scene.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/generated/grandleon_simulation.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/generated/simulation_data.cpp")
# Campaign labels come from the generated entity table and stay fixed during play.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/generated/grandleon_scene.h"
    GRANDLEON_STAGE_FIXED_NAMES REGEX "^#define GRANDLEON_STATIC_NAMES_WITHOUT_SHELLS 1$")
if(GRANDLEON_MIPSYNC_CAMPAIGN AND GRANDLEON_STAGE_FIXED_NAMES)
    target_compile_definitions(grandleon_mipsync PRIVATE PS1_RENDER_NAMED_SHELL_OT_BIAS=0)
endif()
# The exporter assembles both supported player modes into this stage. Keep
# patrol storage and code out of stages where neither mode authors a route.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/generated/simulation_data.cpp"
    GRANDLEON_STAGE_PATROL REGEX "value[.]patrol_route=" LIMIT_COUNT 1)
if(NOT GRANDLEON_STAGE_PATROL)
    target_compile_definitions(grandleon_mipsync PRIVATE GRANDLEON_SIMULATION_WITHOUT_PATROLS=1)
endif()
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/generated/scene-metrics.json" GRANDLEON_SCENE_METRICS)
string(JSON GRANDLEON_STATIC_VERTEX_POOL GET "${GRANDLEON_SCENE_METRICS}" cache vertex_limit)
string(JSON GRANDLEON_STATIC_TRI_POOL GET "${GRANDLEON_SCENE_METRICS}" cache triangle_limit)
string(JSON GRANDLEON_STATIC_MESH_POOL GET "${GRANDLEON_SCENE_METRICS}" cache mesh_vertex_limit)
string(JSON GRANDLEON_BOARD_WIDTH GET "${GRANDLEON_SCENE_METRICS}" map width)
string(JSON GRANDLEON_BOARD_HEIGHT GET "${GRANDLEON_SCENE_METRICS}" map height)
math(EXPR GRANDLEON_BOARD_CELL_CAPACITY "${GRANDLEON_BOARD_WIDTH} * ${GRANDLEON_BOARD_HEIGHT}")
string(JSON GRANDLEON_WORLD_ENTITY_CAPACITY GET "${GRANDLEON_SCENE_METRICS}" entities)
# Mipsync indexes scene entries, including disabled pages, up to its list
# capacity. Size those lists for the complete scene, not only visible meshes.
# The optional exact packet snapshot has its own bounded reservation.
set(GRANDLEON_RENDER_ENTITY_CAPACITY ${GRANDLEON_WORLD_ENTITY_CAPACITY})
if(GRANDLEON_WORLD_ENTITY_CAPACITY GREATER 80)
    set(GRANDLEON_WORLD_ENTITY_CAPACITY 80)
endif()
if(GRANDLEON_STATIC_VERTEX_POOL LESS 1280 OR GRANDLEON_STATIC_VERTEX_POOL GREATER 4352
   OR GRANDLEON_STATIC_TRI_POOL LESS 1280 OR GRANDLEON_STATIC_TRI_POOL GREATER 4096
   OR NOT GRANDLEON_STATIC_MESH_POOL MATCHES "^1024$")
    message(FATAL_ERROR "Generated static geometry pools exceed their bounds")
endif()
set(GRANDLEON_MIPSYNC_VISIBILITY_ENTRIES 32 CACHE STRING "Mesh visibility topology entries")
if(NOT GRANDLEON_MIPSYNC_VISIBILITY_ENTRIES MATCHES "^(32|48)$")
    message(FATAL_ERROR "Unsupported PlayStation visibility table size")
endif()
if(GRANDLEON_MIPSYNC_VISIBILITY_ENTRIES EQUAL 48)
    set_property(SOURCE runtime/render.c APPEND PROPERTY COMPILE_DEFINITIONS
        PS1_VISIBILITY_TOPOLOGY_CACHE_MAX=48)
endif()
target_compile_definitions(grandleon_mipsync PRIVATE
    GRANDLEON_BOARD_CELL_CAPACITY=${GRANDLEON_BOARD_CELL_CAPACITY}
    GRANDLEON_WORLD_ENTITY_CAPACITY=${GRANDLEON_WORLD_ENTITY_CAPACITY}
    PS1_RENDER_ENTITY_PACKET_HOOKS=1
    PS1_VIEWMODEL_VERTEX_CACHE_MAX=64 PS1_VIEWMODEL_TRI_CACHE_MAX=64
    PS1_RIGID_VERTEX_CACHE_MAX=64 PS1_STATIC_VERTEX_CACHE_MAX=${GRANDLEON_STATIC_MESH_POOL}
    PS1_STATIC_VERTEX_CACHE_TOTAL=${GRANDLEON_STATIC_VERTEX_POOL} PS1_STATIC_TRI_CACHE_TOTAL=${GRANDLEON_STATIC_TRI_POOL}
    PS1_STATIC_ENTITY_CACHE_MAX=64 PS1_STATIC_TOPOLOGY_CACHE_MAX=32
    PS1_UI_PACKET_RESERVE=4096 PS1_OCCLUDER_CACHE_MAX=8
    PS1_OCCLUDER_PROJECTED_VERTEX_MAX=64 PS1_OCCLUDER_PROJECTED_TRI_MAX=64
    PS1_RENDER_ENTITY_LIST_MAX=${GRANDLEON_RENDER_ENTITY_CAPACITY}
)

target_link_libraries(grandleon_mipsync PRIVATE
    grandleon_mipsync_nugget
    "${GRANDLEON_PSN00B_ARCHIVE_ROOT}/libpsxgpu_exe_nogprel.a"
    "${GRANDLEON_PSN00B_ARCHIVE_ROOT}/libpsxetc_exe_nogprel.a"
    "${GRANDLEON_PSN00B_ARCHIVE_ROOT}/libpsxspu_exe_nogprel.a"
    "${GRANDLEON_PSN00B_ARCHIVE_ROOT}/libpsxcd_exe_nogprel.a"
    "${GRANDLEON_PSN00B_ARCHIVE_ROOT}/libpsxapi_exe_nogprel.a"
)
target_link_options(grandleon_mipsync PRIVATE
    "-Wl,-Map=${CMAKE_CURRENT_BINARY_DIR}/grandleon_mipsync.link.map"
    "-Wl,--defsym=_gp=0"
)
set_source_files_properties("${GRANDLEON_LIBSTDCXX_TREE}"
    PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra;-Wno-psabi")

add_custom_command(TARGET grandleon_mipsync POST_BUILD
    COMMAND "${CMAKE_OBJCOPY}" -O binary "$<TARGET_FILE:grandleon_mipsync>"
        "${CMAKE_CURRENT_BINARY_DIR}/grandleon_mipsync.exe"
    COMMAND "${CMAKE_NM}" -n "$<TARGET_FILE:grandleon_mipsync>"
        > "${CMAKE_CURRENT_BINARY_DIR}/grandleon_mipsync.map"
    BYPRODUCTS "${CMAKE_CURRENT_BINARY_DIR}/grandleon_mipsync.exe"
        "${CMAKE_CURRENT_BINARY_DIR}/grandleon_mipsync.map"
    VERBATIM
)

configure_file(iso.xml "${CMAKE_CURRENT_BINARY_DIR}/disc.xml")
find_program(GRANDLEON_MKPSXISO_EXECUTABLE NAMES mkpsxiso
    HINTS "${PSN00BSDK_ROOT}/bin" REQUIRED)
add_custom_command(
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/grandleon-mipsync.bin"
        "${CMAKE_CURRENT_BINARY_DIR}/grandleon-mipsync.cue"
    COMMAND "${GRANDLEON_MKPSXISO_EXECUTABLE}" -y
        -o grandleon-mipsync.bin -c grandleon-mipsync.cue disc.xml
    DEPENDS grandleon_mipsync system.cnf iso.xml
    WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
    VERBATIM
)
add_custom_target(iso ALL DEPENDS "${CMAKE_CURRENT_BINARY_DIR}/grandleon-mipsync.bin"
    "${CMAKE_CURRENT_BINARY_DIR}/grandleon-mipsync.cue")
