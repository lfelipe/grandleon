# SPDX-License-Identifier: MIT

include(FetchContent)

# v10 is versioned independently from Godot and can generate bindings for
# several engine releases.  Pin both the release and the API below: a moving
# branch would make a PC bundle depend on when it happened to be built.
set(GODOTCPP_API_VERSION "${GRANDLEON_GODOT_API_VERSION}" CACHE STRING "" FORCE)
set(GODOTCPP_TARGET "template_release" CACHE STRING "" FORCE)
set(GODOTCPP_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
if(ANDROID AND NOT DEFINED GODOTCPP_BUILD_PROFILE)
    # The bridge extends RefCounted and uses variant types; the application's
    # scenes remain GDScript and do not need thousands of C++ class wrappers.
    set(GODOTCPP_BUILD_PROFILE "${CMAKE_CURRENT_SOURCE_DIR}/native.build_profile.json"
        CACHE FILEPATH "Godot classes needed by the native extension")
endif()
if(ANDROID AND GODOTCPP_BUILD_PROFILE)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${GODOTCPP_BUILD_PROFILE}")
endif()
FetchContent_Declare(
    godot_cpp
    GIT_REPOSITORY https://github.com/godotengine/godot-cpp.git
    GIT_TAG 10.0.0-stable
    GIT_SHALLOW TRUE
    EXCLUDE_FROM_ALL
)
FetchContent_MakeAvailable(godot_cpp)

# These libraries are normally linked into executables.  The Godot front end
# links the same objects into a shared extension, so this opt-in build needs
# position-independent versions without changing the ordinary host/console
# builds.
set_target_properties(
    grandleon_core
    grandleon_simulation
    grandleon_tactics
    grandleon_package_format
    grandleon_package_runtime
    grandleon_client
    grandleon_campaign
    grandleon_campaign_runtime
    grandleon_client_campaign
    grandleon_storage
    grandleon_storage_filesystem
    grandleon_game_content
    PROPERTIES POSITION_INDEPENDENT_CODE ON
)

add_library(grandleon_godot SHARED
    src/grandleon_session.cpp
    src/project_compiler.cpp
    src/register_types.cpp
    src/sprite_tint.cpp
)
target_include_directories(
    grandleon_godot PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include"
)
target_link_libraries(
    grandleon_godot
    PRIVATE
        grandleon::client
        grandleon::client_campaign
        grandleon::storage_filesystem
        grandleon::package_runtime
        grandleon::game_content
        grandleon::view
        godot-cpp
)
# Project warnings still apply to the bridge itself.  Treat the pinned binding
# headers as third-party system headers so their warning policy does not become
# this repository's `-Werror` policy.
get_target_property(
    GRANDLEON_GODOTCPP_INCLUDES godot-cpp INTERFACE_INCLUDE_DIRECTORIES
)
target_include_directories(
    grandleon_godot SYSTEM PRIVATE ${GRANDLEON_GODOTCPP_INCLUDES}
)
target_compile_features(grandleon_godot PRIVATE cxx_std_17)
target_compile_options(grandleon_godot PRIVATE ${GRANDLEON_WARNING_FLAGS})
# The application release and the portable rules/package contract have
# independent versions. Catalogues compare against the former.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_SOURCE_DIR}/RELEASE_VERSION")
file(READ "${CMAKE_SOURCE_DIR}/RELEASE_VERSION" GRANDLEON_PLAYER_VERSION)
string(STRIP "${GRANDLEON_PLAYER_VERSION}" GRANDLEON_PLAYER_VERSION)
if(NOT GRANDLEON_PLAYER_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "RELEASE_VERSION must contain a semantic release version")
endif()
target_compile_definitions(grandleon_godot PRIVATE
    GRANDLEON_PLAYER_VERSION="${GRANDLEON_PLAYER_VERSION}")

# Assertion strings and source locations in godot-cpp otherwise preserve the
# absolute checkout path in the shared object.  A portable PC bundle must
# not disclose the workstation it was built on, and reproducible relative
# names are more useful in a crash report anyway.
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    foreach(GRANDLEON_GODOT_PATH_SAFE_TARGET IN ITEMS
        grandleon_core
        grandleon_simulation
        grandleon_tactics
        grandleon_package_format
        grandleon_package_runtime
        grandleon_client
        grandleon_campaign
        grandleon_campaign_runtime
        grandleon_client_campaign
        grandleon_storage
        grandleon_storage_filesystem
        grandleon_game_content
        godot-cpp
        grandleon_godot
    )
        target_compile_options(
            ${GRANDLEON_GODOT_PATH_SAFE_TARGET}
            PRIVATE
                "-ffile-prefix-map=${CMAKE_SOURCE_DIR}=."
                "-ffile-prefix-map=${CMAKE_BINARY_DIR}=./build"
        )
    endforeach()
endif()
if(WIN32)
    set(GRANDLEON_GODOT_LIBRARY_PREFIX "")
else()
    set(GRANDLEON_GODOT_LIBRARY_PREFIX "lib")
endif()

set(GRANDLEON_GODOT_BINARY_SUBDIR "")
if(ANDROID)
    if(NOT ANDROID_ABI STREQUAL "arm64-v8a" AND NOT ANDROID_ABI STREQUAL "x86_64")
        message(FATAL_ERROR "Supported Android ABIs: arm64-v8a and x86_64")
    endif()
    if((DEFINED ANDROID_STL AND NOT ANDROID_STL STREQUAL "c++_static") OR
       (DEFINED CMAKE_ANDROID_STL_TYPE AND NOT CMAKE_ANDROID_STL_TYPE STREQUAL "c++_static"))
        message(FATAL_ERROR "Android packaging currently requires ANDROID_STL=c++_static")
    endif()
    set(GRANDLEON_GODOT_BINARY_SUBDIR "android/${ANDROID_ABI}/")
    # Keep the native ELF compatible with Android devices using 16 KiB pages.
    # Hide the linked static C++ runtime behind the GDExtension C entry point.
    target_link_options(grandleon_godot PRIVATE
        "-Wl,-z,max-page-size=16384" "-Wl,-z,common-page-size=16384"
        "-Wl,--exclude-libs,ALL")
endif()

set_target_properties(
    grandleon_godot
    PROPERTIES
        CXX_EXTENSIONS OFF
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON
        POSITION_INDEPENDENT_CODE ON
        BUILD_RPATH_USE_ORIGIN ON
        PREFIX "${GRANDLEON_GODOT_LIBRARY_PREFIX}"
        OUTPUT_NAME "grandleon_godot"
        # A generator expression prevents multi-config generators from adding a
        # Debug/Release suffix. The manifest uses one filename per platform.
        LIBRARY_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_BINARY_DIR}/project/bin/${GRANDLEON_GODOT_BINARY_SUBDIR}>"
        RUNTIME_OUTPUT_DIRECTORY "$<1:${CMAKE_CURRENT_BINARY_DIR}/project/bin/${GRANDLEON_GODOT_BINARY_SUBDIR}>"
)

# A runnable project is staged in the build tree.  The generated art stays in
# its one canonical repository location and is copied into that staging tree;
# no duplicate asset pack is committed under the Godot project. Preserve any
# existing `.godot/` import cache across incremental builds so Godot does not
# recompress hundreds of character textures on every smoke run.
add_custom_target(grandleon_godot_project ALL
    COMMAND "${CMAKE_COMMAND}" -E make_directory
            "${CMAKE_CURRENT_BINARY_DIR}/project/app"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/project"
            "${CMAKE_CURRENT_BINARY_DIR}/project/app"
    COMMAND "${CMAKE_COMMAND}" "-DPROJECT_DIR=${CMAKE_CURRENT_BINARY_DIR}/project/app"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/scripts/prepare-character-imports.cmake"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
            "${CMAKE_SOURCE_DIR}/tools/placeholder_art/assets/modern"
            "${CMAKE_CURRENT_BINARY_DIR}/project/app/assets"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
            "${CMAKE_SOURCE_DIR}/platform/console_art/natural_materials"
            "${CMAKE_CURRENT_BINARY_DIR}/project/app/assets/natural_materials"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "${CMAKE_SOURCE_DIR}/games/demo/source/project.json"
            "${CMAKE_CURRENT_BINARY_DIR}/project/app/content/templates/starter_battle.json"
    COMMAND "${CMAKE_COMMAND}" -E make_directory
            "${CMAKE_CURRENT_BINARY_DIR}/project/app/bin/${GRANDLEON_GODOT_BINARY_SUBDIR}"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE:grandleon_godot>"
            "${CMAKE_CURRENT_BINARY_DIR}/project/app/bin/${GRANDLEON_GODOT_BINARY_SUBDIR}$<TARGET_FILE_NAME:grandleon_godot>"
    DEPENDS grandleon_godot
    COMMENT "Staging the Grandleon Godot project"
    VERBATIM
)
