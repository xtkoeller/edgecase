cmake_minimum_required(VERSION 3.20)
project(edgecase VERSION 0.5.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(EDGECASE_STATIC_MSVC_RUNTIME "Statically link MSVC runtime (/MT) for portable Windows release packages" OFF)
option(EDGECASE_STATIC_LINUX_STDLIB "Statically link libstdc++/libgcc on Linux for portable AppImage releases" OFF)
if(MSVC AND EDGECASE_STATIC_MSVC_RUNTIME)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

add_library(edgecase_warnings INTERFACE)
if(MSVC)
    target_compile_options(edgecase_warnings INTERFACE /W4 /permissive- /utf-8 /MP)
else()
    target_compile_options(edgecase_warnings INTERFACE -Wall -Wextra -Wpedantic)
endif()

# Zero-dependency deterministic simulation static library
add_library(edgecase_sim STATIC
    sim/combat.cpp
    sim/cpu_ai.cpp
    sim/items.cpp
    sim/physics.cpp
    sim/sim.cpp
)
target_include_directories(edgecase_sim PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(edgecase_sim PRIVATE edgecase_warnings)

# Rollback & online netcode static library
add_library(edgecase_net STATIC
    net/account_store.cpp
    net/crypto.cpp
    net/online_client.cpp
    net/online_server.cpp
    net/protocol.cpp
    net/rollback.cpp
    net/transport.cpp
    net/udp_socket.cpp
)
target_include_directories(edgecase_net PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)
target_link_libraries(edgecase_net
    PUBLIC edgecase_sim
    PRIVATE edgecase_warnings
)
if(WIN32)
    target_link_libraries(edgecase_net PRIVATE ws2_32 bcrypt)
endif()

# Headless online lobby & UDP relay server (builds even with EDGECASE_BUILD_APP=OFF)
add_executable(edgecase_server
    server/main.cpp
)
target_link_libraries(edgecase_server PRIVATE edgecase_net edgecase_warnings)
if(UNIX AND NOT APPLE AND EDGECASE_STATIC_LINUX_STDLIB)
    target_link_options(edgecase_server PRIVATE -static-libstdc++ -static-libgcc)
endif()

# Zero-dependency unit tests via CTest
enable_testing()
add_executable(edgecase_tests
    tests/test_foundation.cpp
)
target_link_libraries(edgecase_tests PRIVATE edgecase_sim edgecase_warnings)
add_test(NAME foundation_tests COMMAND edgecase_tests)

add_executable(edgecase_input_map_tests
    tests/test_input_map.cpp
)
target_link_libraries(edgecase_input_map_tests PRIVATE edgecase_sim edgecase_warnings)
add_test(NAME input_map_tests COMMAND edgecase_input_map_tests)

add_executable(edgecase_combat_and_physics_tests
    tests/test_combat_and_physics.cpp
)
target_link_libraries(edgecase_combat_and_physics_tests PRIVATE edgecase_sim edgecase_warnings)
add_test(NAME combat_and_physics_tests COMMAND edgecase_combat_and_physics_tests)

add_executable(edgecase_rollback_tests
    tests/test_rollback.cpp
)
target_link_libraries(edgecase_rollback_tests PRIVATE edgecase_net edgecase_warnings)
add_test(NAME rollback_tests COMMAND edgecase_rollback_tests)

add_executable(edgecase_rules_and_di_tests
    tests/test_rules_and_di.cpp
)
target_link_libraries(edgecase_rules_and_di_tests PRIVATE edgecase_sim edgecase_warnings)
add_test(NAME rules_and_di_tests COMMAND edgecase_rules_and_di_tests)

add_executable(edgecase_cpu_ai_tests
    tests/test_cpu_ai.cpp
)
target_link_libraries(edgecase_cpu_ai_tests PRIVATE edgecase_sim edgecase_warnings)
add_test(NAME cpu_ai_tests COMMAND edgecase_cpu_ai_tests)

add_executable(edgecase_lab_tests
    tests/test_lab_logic.cpp
    app/dummy_driver.cpp
    app/session_controller.cpp
)
target_link_libraries(edgecase_lab_tests PRIVATE edgecase_net edgecase_warnings)
add_test(NAME lab_tests COMMAND edgecase_lab_tests)

add_executable(edgecase_online_tests
    tests/test_online.cpp
)
target_link_libraries(edgecase_online_tests PRIVATE edgecase_net edgecase_warnings)
add_test(NAME online_tests COMMAND edgecase_online_tests)

option(EDGECASE_BUILD_APP "Build SDL3 + OpenGL + Dear ImGui desktop app" ON)
option(EDGECASE_BUILD_STUDIO "Include Content Studio & Animation Editor in edgecase_app" ON)
set(EDGECASE_APP_VERSION "${PROJECT_VERSION}" CACHE STRING "Semantic version string (major.minor.patch)")
set(EDGECASE_DEFAULT_SERVER "127.0.0.1:7777" CACHE STRING "Default online lobby/relay server address (host:port)")
set(EDGECASE_UPDATE_MANIFEST_URL "https://github.com/xtkoeller/edgecase/releases/latest/download/manifest.json" CACHE STRING "Default HTTPS release manifest URL")

if(EDGECASE_BUILD_APP)
    include(FetchContent)
    find_package(OpenGL REQUIRED)

    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_TESTS OFF CACHE BOOL "" FORCE)
    set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
    set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(SDL_DISABLE_INSTALL ON CACHE BOOL "" FORCE)

    set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
    set(JSON_Install OFF CACHE BOOL "" FORCE)

    FetchContent_Declare(
        SDL3
        GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
        GIT_TAG release-3.2.30
        GIT_SHALLOW TRUE
    )
    FetchContent_Declare(
        imgui
        GIT_REPOSITORY https://github.com/ocornut/imgui.git
        GIT_TAG v1.91.9b
        GIT_SHALLOW TRUE
    )
    FetchContent_Declare(
        nlohmann_json
        GIT_REPOSITORY https://github.com/nlohmann/json.git
        GIT_TAG v3.12.0
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(SDL3 imgui nlohmann_json)

    add_library(edgecase_imgui STATIC
        ${imgui_SOURCE_DIR}/imgui.cpp
        ${imgui_SOURCE_DIR}/imgui_draw.cpp
        ${imgui_SOURCE_DIR}/imgui_tables.cpp
        ${imgui_SOURCE_DIR}/imgui_widgets.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl3.cpp
        ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
    )
    target_include_directories(edgecase_imgui SYSTEM PUBLIC
        ${imgui_SOURCE_DIR}
        ${imgui_SOURCE_DIR}/backends
    )
    target_link_libraries(edgecase_imgui PUBLIC SDL3::SDL3-static OpenGL::GL)
    if(MSVC)
        target_compile_options(edgecase_imgui PRIVATE /MP)
    endif()

    add_library(edgecase_app_core STATIC
        app/gl_loader.cpp
        app/camera.cpp
        app/audio.cpp
        app/audio_config.cpp
        app/voice_synth.cpp
        app/music_synth.cpp
        app/music_io.cpp
        app/renderer.cpp
        app/rumble.cpp
        app/vfx.cpp
        app/controls_config.cpp
        app/crash_log.cpp
        app/display_config.cpp
        app/content_io.cpp
        app/fighter_meshes.cpp
        app/item_meshes.cpp
        app/stage_meshes.cpp
        app/game_ui_state.cpp
        app/online_config.cpp
        app/user_paths.cpp
        app/updater.cpp
        app/anim_gizmo.cpp
        app/app_icon.cpp
        app/dummy_driver.cpp
        app/session_controller.cpp
    )
    target_include_directories(edgecase_app_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(edgecase_app_core PUBLIC
        EDGECASE_APP_VERSION="${EDGECASE_APP_VERSION}"
        EDGECASE_DEFAULT_SERVER="${EDGECASE_DEFAULT_SERVER}"
        EDGECASE_UPDATE_MANIFEST_URL="${EDGECASE_UPDATE_MANIFEST_URL}"
    )
    target_link_libraries(edgecase_app_core
        PUBLIC edgecase_net SDL3::SDL3-static OpenGL::GL nlohmann_json::nlohmann_json
        PRIVATE edgecase_warnings
    )
    if(WIN32)
        target_link_libraries(edgecase_app_core PRIVATE winhttp)
    endif()

    # Build-time font compressor using Dear ImGui's bundled utility (zero external dependencies)
    add_executable(edgecase_bin2c
        ${imgui_SOURCE_DIR}/misc/fonts/binary_to_compressed_c.cpp
    )

    set(EDGECASE_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
    file(MAKE_DIRECTORY "${EDGECASE_GEN_DIR}")
    set(EDGECASE_ROBOTO_INL "${EDGECASE_GEN_DIR}/roboto_medium_font.inl")
    set(EDGECASE_COUSINE_INL "${EDGECASE_GEN_DIR}/cousine_regular_font.inl")

    add_custom_command(
        OUTPUT "${EDGECASE_ROBOTO_INL}"
        COMMAND ${CMAKE_COMMAND}
            -DBIN2C=$<TARGET_FILE:edgecase_bin2c>
            -DINPUT=${imgui_SOURCE_DIR}/misc/fonts/Roboto-Medium.ttf
            -DSYMBOL=RobotoMedium
            -DOUTPUT=${EDGECASE_ROBOTO_INL}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_font.cmake
        DEPENDS edgecase_bin2c "${imgui_SOURCE_DIR}/misc/fonts/Roboto-Medium.ttf" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_font.cmake"
        COMMENT "Embedding Roboto-Medium.ttf into roboto_medium_font.inl"
        VERBATIM
    )
    add_custom_command(
        OUTPUT "${EDGECASE_COUSINE_INL}"
        COMMAND ${CMAKE_COMMAND}
            -DBIN2C=$<TARGET_FILE:edgecase_bin2c>
            -DINPUT=${imgui_SOURCE_DIR}/misc/fonts/Cousine-Regular.ttf
            -DSYMBOL=CousineRegular
            -DOUTPUT=${EDGECASE_COUSINE_INL}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_font.cmake
        DEPENDS edgecase_bin2c "${imgui_SOURCE_DIR}/misc/fonts/Cousine-Regular.ttf" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/embed_font.cmake"
        COMMENT "Embedding Cousine-Regular.ttf into cousine_regular_font.inl"
        VERBATIM
    )

    set(EDGECASE_APP_SOURCES
        app/main.cpp
        app/input_driver.cpp
        app/game_ui.cpp
        app/online_ui.cpp
        app/ui_theme.cpp
        app/debug_ui.cpp
        "${EDGECASE_ROBOTO_INL}"
        "${EDGECASE_COUSINE_INL}"
    )
    if(EDGECASE_BUILD_STUDIO)
        list(APPEND EDGECASE_APP_SOURCES
            app/anim_editor_ui.cpp
            app/music_editor_ui.cpp
        )
    endif()
    if(WIN32)
        list(APPEND EDGECASE_APP_SOURCES
            packaging/windows/edgecase.rc
        )
    endif()

    add_executable(edgecase_app ${EDGECASE_APP_SOURCES})
    target_include_directories(edgecase_app PRIVATE "${EDGECASE_GEN_DIR}")
    target_compile_definitions(edgecase_app PRIVATE
        EDGECASE_ENABLE_STUDIO=$<BOOL:${EDGECASE_BUILD_STUDIO}>
    )
    target_link_libraries(edgecase_app
        PRIVATE edgecase_app_core edgecase_imgui edgecase_warnings
    )
    if(UNIX AND NOT APPLE AND EDGECASE_STATIC_LINUX_STDLIB)
        target_link_options(edgecase_app PRIVATE -static-libstdc++ -static-libgcc)
    endif()

    add_executable(edgecase_app_helpers_tests
        tests/test_app_helpers.cpp
        app/input_driver.cpp
    )
    target_link_libraries(edgecase_app_helpers_tests
        PRIVATE edgecase_app_core edgecase_warnings
    )
    add_test(NAME app_helpers_tests COMMAND edgecase_app_helpers_tests)
endif()
