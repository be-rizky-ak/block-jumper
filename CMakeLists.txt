cmake_minimum_required(VERSION 3.16)
project(BlockJumper CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Consume Aion 2.0.1 through its public CMake package
find_package(AionEngine 2.0.1 CONFIG REQUIRED)

# Source files
set(BLOCK_JUMPER_SOURCES
    src/main.cpp
    src/game/BlockJumperApp.cpp
    src/game/GameScene.cpp
    src/game/LevelManager.cpp
    src/game/SaveManager.cpp
    src/game/ResourcePath.cpp
    src/player/PlayerCollider.cpp
    src/player/PlayerController.cpp
    src/player/PlayerAnimationController.cpp
    src/camera/FollowCamera.cpp
    src/ui/UICanvas2D.cpp
    src/ui/GameOverUI.cpp
    src/ui/LoadingScreen.cpp
    src/ui/OptionsUI.cpp
    src/ui/TouchControlsUI.cpp
    src/vfx/VisualEffectsSystem.cpp
)

set(BLOCK_JUMPER_HEADERS
    src/game/GameConfig.h
    src/game/GameState.h
    src/game/BlockJumperApp.h
    src/game/GameScene.h
    src/game/LevelSegment.h
    src/game/LevelManager.h
    src/game/SaveManager.h
    src/game/ResourcePath.h
    src/player/PlayerCollider.h
    src/player/PlayerController.h
    src/player/PlayerAnimationController.h
    src/camera/FollowCamera.h
    src/ui/UICanvas2D.h
    src/ui/GameOverUI.h
    src/ui/LoadingScreen.h
    src/ui/OptionsUI.h
    src/ui/TouchControlsUI.h
    src/ui/KenneyFontAtlas.h
    src/vfx/VisualEffectsSystem.h
)

add_executable(BlockJumper
    ${BLOCK_JUMPER_SOURCES}
    ${BLOCK_JUMPER_HEADERS}
)

target_include_directories(BlockJumper PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# Compiler warning settings
if(MSVC)
    target_compile_options(BlockJumper PRIVATE /W4 /permissive-)
else()
    target_compile_options(BlockJumper PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Windows executable subsystem:
# - Debug: Console subsystem to provide developer diagnostics during development
# - Release / RelWithDebInfo / MinSizeRel: Windows GUI subsystem (suppresses standalone console window)
if(WIN32 AND NOT EMSCRIPTEN)
    set_target_properties(BlockJumper PROPERTIES
        WIN32_EXECUTABLE $<NOT:$<CONFIG:Debug>>
    )
    if(MSVC)
        target_link_options(BlockJumper PRIVATE
            $<$<NOT:$<CONFIG:Debug>>:/ENTRY:mainCRTStartup>
        )
    endif()
endif()

# Console logging sink configuration:
# - Debug: Enabled by default (AION_ENABLE_CONSOLE_LOG=ON)
# - Release / RelWithDebInfo / MinSizeRel: Disabled by default (AION_ENABLE_CONSOLE_LOG=OFF)
# - Explicit override: -DAION_ENABLE_CONSOLE_LOG=ON or -DAION_ENABLE_CONSOLE_LOG=OFF
set(AION_ENABLE_CONSOLE_LOG "AUTO" CACHE STRING "Enable engine console logging (AUTO, ON, or OFF). Defaults to ON for Debug, OFF for Release/RelWithDebInfo/MinSizeRel.")
set_property(CACHE AION_ENABLE_CONSOLE_LOG PROPERTY STRINGS "AUTO" "ON" "OFF")

# Link against public AionEngine target
target_link_libraries(BlockJumper PRIVATE
    Aion::AionEngine
)

if(NOT AION_ENABLE_CONSOLE_LOG STREQUAL "AUTO" AND NOT AION_ENABLE_CONSOLE_LOG STREQUAL "")
    if(AION_ENABLE_CONSOLE_LOG)
        set(_AION_CONSOLE_LOG_DEF "1")
    else()
        set(_AION_CONSOLE_LOG_DEF "0")
    endif()
    get_target_property(_aion_defs Aion::AionEngine INTERFACE_COMPILE_DEFINITIONS)
    if(_aion_defs)
        string(REGEX REPLACE "AION_ENABLE_CONSOLE_LOG=[^;]+" "AION_ENABLE_CONSOLE_LOG=${_AION_CONSOLE_LOG_DEF}" _aion_defs "${_aion_defs}")
        set_target_properties(Aion::AionEngine PROPERTIES INTERFACE_COMPILE_DEFINITIONS "${_aion_defs}")
    else()
        set_target_properties(Aion::AionEngine PROPERTIES INTERFACE_COMPILE_DEFINITIONS "AION_ENABLE_CONSOLE_LOG=${_AION_CONSOLE_LOG_DEF}")
    endif()
endif()

# Discover complete runtime shader directory from Aion SDK 2.0.1 (all 22 GLSL shaders + Vulkan shaders)
set(AION_RUNTIME_SHADERS_DIR "")
foreach(_shader_dir_candidate
    "${AION_COMMON_DIR}/shaders"
    "${AION_COMMON_DIR}/share/Aion/shaders"
    "${AION_SDK_ROOT}/Common/shaders"
    "${AION_SDK_ROOT}/Linux/share/Aion/shaders"
    "${AION_SDK_ROOT}/Windows/share/Aion/shaders"
    "${AION_SDK_ROOT}/Web/share/Aion/shaders"
    "${AionEngine_DIR}/Common/shaders"
    "${AionEngine_DIR}/../Common/shaders"
    "${AionEngine_DIR}/../../Common/shaders"
    "${AionEngine_DIR}/../../../Common/shaders"
    "${AionEngine_DIR}/../../../../Common/shaders"
    "${AionEngine_DIR}/../../../share/Aion/shaders"
    "${AionEngine_DIR}/../../share/Aion/shaders"
    "$ENV{AION_SDK_DIR}/Common/shaders"
    "$ENV{AION_SDK_DIR}/share/Aion/shaders")
    if(_shader_dir_candidate AND EXISTS "${_shader_dir_candidate}/standard.vert" AND EXISTS "${_shader_dir_candidate}/overlay2d.vert")
        get_filename_component(AION_RUNTIME_SHADERS_DIR "${_shader_dir_candidate}" REALPATH)
        break()
    endif()
endforeach()
if(NOT AION_RUNTIME_SHADERS_DIR AND AION_RUNTIME_SHADER_VERT AND EXISTS "${AION_RUNTIME_SHADER_VERT}")
    get_filename_component(AION_RUNTIME_SHADERS_DIR "${AION_RUNTIME_SHADER_VERT}" DIRECTORY)
endif()

# ==============================================================================
# AionSDK 2.0.1 Offline Asset Cooking Pipeline (aion-cooker -> .aionpkg v2)
# ==============================================================================
option(BLOCK_JUMPER_COOK_ASSETS "Cook active .glb models into .aionpkg v2 packages via aion-cooker" ON)
set(AION_COOKER_EXECUTABLE "" CACHE FILEPATH "Path to AionSDK 2.0.1 aion-cooker host binary")

if(BLOCK_JUMPER_COOK_ASSETS AND NOT AION_COOKER_EXECUTABLE)
    set(_cooker_candidates "")
    if(CMAKE_HOST_WIN32)
        list(APPEND _cooker_candidates
            "${AION_SDK_ROOT}/Windows/bin/aion-cooker.exe"
            "${AionEngine_DIR}/Windows/bin/aion-cooker.exe"
            "${AionEngine_DIR}/../../../bin/aion-cooker.exe"
            "${AionEngine_DIR}/../../../../Windows/bin/aion-cooker.exe"
            "$ENV{AION_SDK_DIR}/Windows/bin/aion-cooker.exe"
            "$ENV{AION_SDK_DIR}/bin/aion-cooker.exe"
        )
    else()
        list(APPEND _cooker_candidates
            "${AION_SDK_ROOT}/Linux/bin/aion-cooker"
            "${AionEngine_DIR}/Linux/bin/aion-cooker"
            "${AionEngine_DIR}/../../../bin/aion-cooker"
            "${AionEngine_DIR}/../../../../Linux/bin/aion-cooker"
            "$ENV{AION_SDK_DIR}/Linux/bin/aion-cooker"
            "$ENV{AION_SDK_DIR}/bin/aion-cooker"
        )
    endif()

    foreach(_cooker_cand IN LISTS _cooker_candidates)
        if(_cooker_cand AND EXISTS "${_cooker_cand}")
            get_filename_component(_resolved_cooker "${_cooker_cand}" REALPATH)
            set(AION_COOKER_EXECUTABLE "${_resolved_cooker}" CACHE FILEPATH "Path to AionSDK 2.0.1 aion-cooker host binary" FORCE)
            break()
        endif()
    endforeach()

    if(NOT AION_COOKER_EXECUTABLE)
        find_program(_found_cooker
            NAMES aion-cooker aion-cooker.exe
            NO_CMAKE_FIND_ROOT_PATH
        )
        if(_found_cooker)
            set(AION_COOKER_EXECUTABLE "${_found_cooker}" CACHE FILEPATH "Path to AionSDK 2.0.1 aion-cooker host binary" FORCE)
        endif()
    endif()
endif()

set(BLOCK_JUMPER_ACTIVE_MODELS
    kenney_mini-characters/models/character-male-a
    kenney_mini-forest_1.0/models/patch-dirt
    kenney_mini-forest_1.0/models/patch-grass
    kenney_mini-forest_1.0/models/plant
    kenney_mini-forest_1.0/models/rocks-high
    kenney_mini-forest_1.0/models/rocks-low
    kenney_mini-forest_1.0/models/stones
    kenney_mini-forest_1.0/models/tree-high
    kenney_mini-forest_1.0/models/tree
    kenney_platformer-kit/models/block-grass-corner-low
    kenney_platformer-kit/models/block-grass-corner-overhang-low
    kenney_platformer-kit/models/block-grass-corner
    kenney_platformer-kit/models/block-grass-edge
    kenney_platformer-kit/models/block-grass-hexagon
    kenney_platformer-kit/models/block-grass-large-tall
    kenney_platformer-kit/models/block-grass-large
    kenney_platformer-kit/models/block-grass-low-large
    kenney_platformer-kit/models/block-grass-low-narrow
    kenney_platformer-kit/models/block-grass-low
    kenney_platformer-kit/models/block-grass-narrow
    kenney_platformer-kit/models/block-grass-overhang-corner
    kenney_platformer-kit/models/block-grass-overhang-edge
    kenney_platformer-kit/models/block-grass-overhang-hexagon
    kenney_platformer-kit/models/block-grass-overhang-large-tall
    kenney_platformer-kit/models/block-grass-overhang-large
    kenney_platformer-kit/models/block-grass-overhang-low-large
    kenney_platformer-kit/models/block-grass-overhang-low-narrow
    kenney_platformer-kit/models/block-grass-overhang-low
    kenney_platformer-kit/models/block-grass-overhang-narrow
    kenney_platformer-kit/models/block-grass
    kenney_platformer-kit/models/block-moving-large
    kenney_platformer-kit/models/block-moving
    kenney_platformer-kit/models/block-snow-corner-low
    kenney_platformer-kit/models/block-snow-corner-overhang-low
    kenney_platformer-kit/models/block-snow-corner
    kenney_platformer-kit/models/block-snow-edge
    kenney_platformer-kit/models/block-snow-hexagon
    kenney_platformer-kit/models/block-snow-large-tall
    kenney_platformer-kit/models/block-snow-large
    kenney_platformer-kit/models/block-snow-low-large
    kenney_platformer-kit/models/block-snow-low-narrow
    kenney_platformer-kit/models/block-snow-low
    kenney_platformer-kit/models/block-snow-narrow
    kenney_platformer-kit/models/block-snow-overhang-corner
    kenney_platformer-kit/models/block-snow-overhang-edge
    kenney_platformer-kit/models/block-snow-overhang-large-tall
    kenney_platformer-kit/models/block-snow-overhang-large
    kenney_platformer-kit/models/block-snow-overhang-low-large
    kenney_platformer-kit/models/block-snow-overhang-low-narrow
    kenney_platformer-kit/models/block-snow-overhang-low
    kenney_platformer-kit/models/block-snow-overhang-narrow
    kenney_platformer-kit/models/block-snow
    kenney_platformer-kit/models/flowers-tall
    kenney_platformer-kit/models/flowers
    kenney_platformer-kit/models/grass
    kenney_platformer-kit/models/mushrooms
    kenney_platformer-kit/models/plant
    kenney_platformer-kit/models/platform
    kenney_platformer-kit/models/rocks
    kenney_platformer-kit/models/saw
    kenney_platformer-kit/models/spike-block-wide
    kenney_platformer-kit/models/spike-block
    kenney_platformer-kit/models/stones
    kenney_platformer-kit/models/tree-pine-small
    kenney_platformer-kit/models/tree-pine-snow-small
    kenney_platformer-kit/models/tree-pine-snow
    kenney_platformer-kit/models/tree-pine
    kenney_platformer-kit/models/tree-snow
    kenney_platformer-kit/models/tree
)

set(BLOCK_JUMPER_COOKED_MODELS_DIR "${CMAKE_CURRENT_BINARY_DIR}/cooked_assets/models")
set(BLOCK_JUMPER_COOKED_OUTPUTS "")

if(BLOCK_JUMPER_COOK_ASSETS AND AION_COOKER_EXECUTABLE AND EXISTS "${AION_COOKER_EXECUTABLE}")
    message(STATUS "BlockJumper: Found aion-cooker at ${AION_COOKER_EXECUTABLE}")
    foreach(_model_stem IN LISTS BLOCK_JUMPER_ACTIVE_MODELS)
        set(_src_glb "${CMAKE_CURRENT_SOURCE_DIR}/assets/models/${_model_stem}.glb")
        set(_dst_pkg "${BLOCK_JUMPER_COOKED_MODELS_DIR}/${_model_stem}.aionpkg")
        get_filename_component(_dst_pkg_dir "${_dst_pkg}" DIRECTORY)
        if(EXISTS "${_src_glb}")
            add_custom_command(
                OUTPUT "${_dst_pkg}"
                COMMAND ${CMAKE_COMMAND} -E make_directory "${_dst_pkg_dir}"
                COMMAND "${AION_COOKER_EXECUTABLE}" cook "${_src_glb}" -o "${_dst_pkg}" --no-streaming --force
                DEPENDS "${_src_glb}" "${AION_COOKER_EXECUTABLE}"
                COMMENT "Cooking ${_model_stem}.glb -> ${_model_stem}.aionpkg"
                VERBATIM
            )
            list(APPEND BLOCK_JUMPER_COOKED_OUTPUTS "${_dst_pkg}")
        endif()
    endforeach()

    add_custom_target(block_jumper_cook_assets DEPENDS ${BLOCK_JUMPER_COOKED_OUTPUTS})
    add_dependencies(BlockJumper block_jumper_cook_assets)
elseif(BLOCK_JUMPER_COOK_ASSETS)
    message(WARNING "BlockJumper: aion-cooker not found; falling back to raw .glb model loading.")
endif()

if(EMSCRIPTEN)
    # Stage Web asset bundle (cooked .aionpkg models + licenses + textures + audio + shaders)
    if(BLOCK_JUMPER_COOKED_OUTPUTS)
        set(BLOCK_JUMPER_WEB_ASSETS_DIR "${CMAKE_CURRENT_BINARY_DIR}/web_assets")
        file(MAKE_DIRECTORY "${BLOCK_JUMPER_WEB_ASSETS_DIR}")
        set(_web_stage_stamp "${CMAKE_CURRENT_BINARY_DIR}/web_assets/.staged.stamp")

        set(_shader_copy_cmd "")
        if(AION_RUNTIME_SHADERS_DIR AND EXISTS "${AION_RUNTIME_SHADERS_DIR}")
            set(_shader_copy_cmd
                COMMAND ${CMAKE_COMMAND} -E copy_directory
                    "${AION_RUNTIME_SHADERS_DIR}"
                    "${BLOCK_JUMPER_WEB_ASSETS_DIR}/shaders"
            )
        endif()

        add_custom_command(
            OUTPUT "${_web_stage_stamp}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${BLOCK_JUMPER_WEB_ASSETS_DIR}/models"
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${BLOCK_JUMPER_COOKED_MODELS_DIR}"
                "${BLOCK_JUMPER_WEB_ASSETS_DIR}/models"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/assets/models/kenney_mini-characters/License.txt"
                "${BLOCK_JUMPER_WEB_ASSETS_DIR}/models/kenney_mini-characters/License.txt"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/assets/models/kenney_mini-forest_1.0/License.txt"
                "${BLOCK_JUMPER_WEB_ASSETS_DIR}/models/kenney_mini-forest_1.0/License.txt"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "${CMAKE_CURRENT_SOURCE_DIR}/assets/models/kenney_platformer-kit/License.txt"
                "${BLOCK_JUMPER_WEB_ASSETS_DIR}/models/kenney_platformer-kit/License.txt"
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${CMAKE_CURRENT_SOURCE_DIR}/assets/textures"
                "${BLOCK_JUMPER_WEB_ASSETS_DIR}/textures"
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${CMAKE_CURRENT_SOURCE_DIR}/assets/audio"
                "${BLOCK_JUMPER_WEB_ASSETS_DIR}/audio"
            ${_shader_copy_cmd}
            COMMAND ${CMAKE_COMMAND} -E touch "${_web_stage_stamp}"
            DEPENDS ${BLOCK_JUMPER_COOKED_OUTPUTS}
            COMMENT "Staging cooked .aionpkg WebGL2 asset bundle..."
            VERBATIM
        )
        add_custom_target(block_jumper_stage_web_assets DEPENDS "${_web_stage_stamp}")
        add_dependencies(BlockJumper block_jumper_stage_web_assets)

        aion_configure_web_executable(BlockJumper
            SHELL_FILE "${CMAKE_CURRENT_SOURCE_DIR}/web/shell.html"
            ASSETS_DIR "${BLOCK_JUMPER_WEB_ASSETS_DIR}"
            INITIAL_MEMORY 256MB
        )
    else()
        set(_extra_preloads "")
        if(AION_RUNTIME_SHADERS_DIR AND EXISTS "${AION_RUNTIME_SHADERS_DIR}")
            list(APPEND _extra_preloads
                "${AION_RUNTIME_SHADERS_DIR}@/assets/shaders"
            )
        endif()

        aion_configure_web_executable(BlockJumper
            SHELL_FILE "${CMAKE_CURRENT_SOURCE_DIR}/web/shell.html"
            ASSETS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/assets"
            INITIAL_MEMORY 256MB
            EXTRA_PRELOAD_FILES ${_extra_preloads}
        )
    endif()
else()
    if(AION_RUNTIME_SHADERS_DIR AND EXISTS "${AION_RUNTIME_SHADERS_DIR}")
        add_custom_command(
            TARGET BlockJumper POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${AION_RUNTIME_SHADERS_DIR}"
                "$<TARGET_FILE_DIR:BlockJumper>/assets/shaders"
            COMMENT "Copying Aion SDK 2.0.1 runtime shaders to output assets directory..."
        )
    endif()

    # Copy 3D asset models (and cooked .aionpkg packages) to executable assets directory
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/models")
        add_custom_command(
            TARGET BlockJumper POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${CMAKE_CURRENT_SOURCE_DIR}/assets/models"
                "$<TARGET_FILE_DIR:BlockJumper>/assets/models"
            COMMENT "Copying 3D asset models to output assets directory..."
        )
    endif()
    if(BLOCK_JUMPER_COOKED_OUTPUTS)
        add_custom_command(
            TARGET BlockJumper POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${BLOCK_JUMPER_COOKED_MODELS_DIR}"
                "$<TARGET_FILE_DIR:BlockJumper>/assets/models"
            COMMENT "Copying cooked .aionpkg v2 models to output assets directory..."
        )
    endif()

    # Copy texture assets to executable assets directory if present
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/textures")
        add_custom_command(
            TARGET BlockJumper POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${CMAKE_CURRENT_SOURCE_DIR}/assets/textures"
                "$<TARGET_FILE_DIR:BlockJumper>/assets/textures"
            COMMENT "Copying texture assets to output assets directory..."
        )
    endif()

    # Copy audio assets to executable assets directory if present
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/assets/audio")
        add_custom_command(
            TARGET BlockJumper POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${CMAKE_CURRENT_SOURCE_DIR}/assets/audio"
                "$<TARGET_FILE_DIR:BlockJumper>/assets/audio"
            COMMENT "Copying audio assets to output assets directory..."
        )
    endif()
endif()
