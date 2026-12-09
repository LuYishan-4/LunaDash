cmake_minimum_required(VERSION 3.21)
project(LunaDash VERSION 1.0.2 LANGUAGES C CXX)
if(NOT DEFINED LUDASH_RELEASE_VERSION)
    set(LUDASH_RELEASE_VERSION "1.0.2a")
endif()
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
include(GNUInstallDirs)
option(LUDASH_ENABLE_SANITIZERS "Enable ASan and UBSan for project code" OFF)
if(LUDASH_ENABLE_SANITIZERS)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        message(FATAL_ERROR "Sanitizers require GCC or Clang")
    endif()
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all)
    add_link_options(-fsanitize=address,undefined)
endif()
if(CMAKE_CXX_CLANG_TIDY AND NOT CMAKE_C_CLANG_TIDY)
    set(CMAKE_C_CLANG_TIDY "${CMAKE_CXX_CLANG_TIDY}")
endif()
find_path(LUDASH_GL_INCLUDE_DIR GL/glcorearb.h REQUIRED)
find_package(nlohmann_json 3.11 CONFIG QUIET)
if(NOT nlohmann_json_FOUND)
    include(FetchContent)
    set(JSON_BuildTests OFF CACHE INTERNAL "Disable dependency tests")
    FetchContent_Declare(nlohmann_json
        URL https://github.com/nlohmann/json/archive/refs/tags/v3.11.3.tar.gz
        URL_HASH SHA256=0d8ef5af7f9794e3263480193c491549b2ba6cc74bb018906202ada498a79406
        ${LUDASH_FETCHCONTENT_TIMESTAMP})
    FetchContent_MakeAvailable(nlohmann_json)
endif()
# Used header-only: needed to build LunaDash, not to run it.
find_path(LUDASH_TOML_INCLUDE_DIR toml++/toml.hpp)
if(NOT LUDASH_TOML_INCLUDE_DIR)
    include(FetchContent)
    FetchContent_Declare(tomlplusplus
        URL https://github.com/marzer/tomlplusplus/archive/refs/tags/v3.4.0.tar.gz
        URL_HASH SHA256=8517f65938a4faae9ccf8ebb36631a38c1cadfb5efa85d9a72e15b9e97d25155
        ${LUDASH_FETCHCONTENT_TIMESTAMP})
    FetchContent_MakeAvailable(tomlplusplus)
    set(LUDASH_TOML_INCLUDE_DIR "${tomlplusplus_SOURCE_DIR}/include")
endif()
find_package(PkgConfig REQUIRED)
pkg_check_modules(LUDASH_GIO REQUIRED IMPORTED_TARGET gio-2.0)
pkg_check_modules(LUDASH_GDK_PIXBUF REQUIRED IMPORTED_TARGET gdk-pixbuf-2.0)
pkg_check_modules(WAYLAND_SERVER REQUIRED IMPORTED_TARGET wayland-server)
pkg_check_modules(LUDASH_XKBCOMMON REQUIRED IMPORTED_TARGET xkbcommon)
pkg_check_modules(LUDASH_LIBINPUT REQUIRED IMPORTED_TARGET libinput)
pkg_check_modules(WAYLAND_PROTOCOLS REQUIRED wayland-protocols)
pkg_get_variable(WAYLAND_PROTOCOLS_DATADIR wayland-protocols pkgdatadir)
pkg_search_module(WLROOTS REQUIRED IMPORTED_TARGET
    wlroots-0.20 wlroots-0.19 wlroots-0.18 "wlroots>=0.17")
# wlroots public headers expose pixman and DRM types. Some distributions do
# not propagate these include paths through wlroots' pkg-config metadata.
pkg_check_modules(LUDASH_WLROOTS_HEADERS REQUIRED IMPORTED_TARGET pixman-1 libdrm)
target_link_libraries(PkgConfig::WLROOTS INTERFACE PkgConfig::LUDASH_WLROOTS_HEADERS)
message(STATUS "LunaDash compositor backend: wlroots ${WLROOTS_VERSION} (${WLROOTS_MODULE_NAME})")
include(${CMAKE_CURRENT_LIST_DIR}/LunaDashKrakenWX.cmake)
find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.lunadash-revision")
    file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/.lunadash-revision" LUNADASH_GIT_COMMIT LIMIT_COUNT 1)
else()
    execute_process(COMMAND git rev-parse --verify HEAD WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} OUTPUT_VARIABLE LUNADASH_GIT_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
endif()
if(NOT LUNADASH_GIT_COMMIT)
    set(LUNADASH_GIT_COMMIT "unknown")
endif()

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/plugins/macros/Version.hpp.in"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/plugins/macros/Version.hpp"
    @ONLY
)

add_compile_definitions(
    LUDASH_VERSION="${LUDASH_RELEASE_VERSION}"
    LUDASH_GIT_COMMIT="${LUNADASH_GIT_COMMIT}")

include(${CMAKE_CURRENT_LIST_DIR}/modules/Renderer.cmake)

add_library(ludash-xwayland src/compositor/xwayland/XWaylandSupport.cpp)
target_include_directories(ludash-xwayland PUBLIC src)
target_compile_definitions(ludash-xwayland PRIVATE WLR_USE_UNSTABLE=1)
target_link_libraries(ludash-xwayland PUBLIC
    ludash-executable-lookup PkgConfig::WLROOTS PkgConfig::WAYLAND_SERVER)
add_library(ludash-wallpaper src/compositor/wallpaper/WallpaperSettings.cpp
    src/compositor/wallpaper/WallpaperPalette.cpp
    src/compositor/wallpaper/VideoWallpaperPlayer.cpp)
target_include_directories(ludash-wallpaper PUBLIC src)
target_link_libraries(ludash-wallpaper PUBLIC
    ludash-configuration ludash-process-runner
    PkgConfig::LUDASH_GIO PkgConfig::LUDASH_GDK_PIXBUF)
target_compile_definitions(ludash-wallpaper PRIVATE LUDASH_WALLPAPER_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/wallpapers")
add_library(ludash-config-file src/config/file/ConfigFile.cpp
    src/config/file/FormerFiles.cpp src/core/toml/Toml.cpp)
target_include_directories(ludash-config-file PUBLIC src
    PRIVATE ${LUDASH_TOML_INCLUDE_DIR})
target_link_libraries(ludash-config-file PUBLIC nlohmann_json::nlohmann_json
    PRIVATE ludash-file-io ludash-log)
add_library(ludash-desktop-preferences
    src/config/desktop/DesktopPreferenceStore.cpp)
target_include_directories(ludash-desktop-preferences PUBLIC src)
target_link_libraries(ludash-desktop-preferences
    PUBLIC ludash-config-file)
add_library(ludash-appearance-presets
    src/config/appearance/AppearancePresets.cpp)
target_include_directories(ludash-appearance-presets PUBLIC src)
target_link_libraries(ludash-appearance-presets
    PUBLIC ludash-desktop-preferences nlohmann_json::nlohmann_json)
add_library(ludash-appearance-palette
    src/config/appearance/AppearancePalette.cpp)
target_include_directories(ludash-appearance-palette PUBLIC src)
target_link_libraries(ludash-appearance-palette
    PUBLIC nlohmann_json::nlohmann_json)
add_library(ludash-configuration src/config/desktop/DesktopPreferences.cpp)
target_include_directories(ludash-configuration PUBLIC src)
target_link_libraries(ludash-configuration PUBLIC PkgConfig::LUDASH_GIO
    ludash-desktop-preferences ludash-appearance-presets
    ludash-appearance-palette)
add_library(ludash-json src/core/json/JsonAccess.cpp)
target_include_directories(ludash-json PUBLIC src)
target_link_libraries(ludash-json PUBLIC nlohmann_json::nlohmann_json)
add_library(ludash-text src/core/text/Text.cpp src/core/text/Url.cpp
    src/core/text/Pattern.cpp)
target_include_directories(ludash-text PUBLIC src)
target_link_libraries(ludash-text PRIVATE PkgConfig::LUDASH_GIO)
add_library(ludash-file-io src/core/filesystem/FileIo.cpp
    src/core/filesystem/TemporaryDirectory.cpp)
target_include_directories(ludash-file-io PUBLIC src)
add_library(ludash-log src/core/log/Log.cpp src/core/log/StallTrace.cpp)
target_include_directories(ludash-log PUBLIC src)
add_library(ludash-executable-lookup src/core/process/ExecutableLookup.cpp)
target_include_directories(ludash-executable-lookup PUBLIC src)
add_library(ludash-process-runner src/core/process/ProcessRunner.cpp
    src/core/process/LoopTask.cpp)
target_include_directories(ludash-process-runner PUBLIC src)
target_link_libraries(ludash-process-runner PUBLIC ludash-executable-lookup
    PkgConfig::WAYLAND_SERVER
    PRIVATE PkgConfig::LUDASH_GIO)
add_library(ludash-crypto src/core/crypto/Sha256.cpp)
target_include_directories(ludash-crypto PUBLIC src)
target_link_libraries(ludash-crypto PUBLIC PkgConfig::LUDASH_GIO)
add_library(ludash-input-settings src/compositor/input/InputSettings.cpp)
target_include_directories(ludash-input-settings PUBLIC src)
target_link_libraries(ludash-input-settings PUBLIC PkgConfig::LUDASH_XKBCOMMON)
add_library(ludash-theme-sync src/config/appearance/ThemeSync.cpp)
target_include_directories(ludash-theme-sync PUBLIC src)
target_link_libraries(ludash-theme-sync
    PUBLIC ludash-executable-lookup nlohmann_json::nlohmann_json
    PRIVATE PkgConfig::LUDASH_GIO)
add_library(ludash-session-environment src/compositor/session/SessionEnvironment.cpp)
target_include_directories(ludash-session-environment PUBLIC src)
target_compile_definitions(ludash-session-environment PRIVATE
    LUDASH_ASSET_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data/assets")
target_link_libraries(ludash-session-environment
    PUBLIC nlohmann_json::nlohmann_json)
add_library(ludash-session-services
    src/compositor/session/SessionServices.cpp)
target_include_directories(ludash-session-services PUBLIC src)
target_link_libraries(ludash-session-services PUBLIC ludash-process-runner)
add_library(ludash-launch-policy src/compositor/session/LaunchPolicy.cpp)
target_include_directories(ludash-launch-policy PUBLIC src)
target_link_libraries(ludash-launch-policy PRIVATE ludash-config-file)
target_compile_definitions(ludash-launch-policy PRIVATE
    LUDASH_LAUNCH_CAPABILITIES_INSTALL_FILE="${CMAKE_INSTALL_FULL_DATADIR}/lunadash/session/launch-capabilities.json"
    LUDASH_LAUNCH_CAPABILITIES_SOURCE_FILE="${CMAKE_CURRENT_SOURCE_DIR}/data/session/launch-capabilities.json")
add_library(ludash-screen-capture src/compositor/capture/ScreenCapture.cpp)
target_include_directories(ludash-screen-capture PUBLIC src)
target_link_libraries(ludash-screen-capture PUBLIC ludash-process-runner)
add_library(ludash-session-config src/config/session/SessionConfig.cpp)
target_include_directories(ludash-session-config PUBLIC src)
target_link_libraries(ludash-session-config PUBLIC ludash-config-file
    PRIVATE ludash-file-io)
add_library(ludash-desktop-notification src/compositor/session/DesktopNotification.cpp)
target_include_directories(ludash-desktop-notification PUBLIC src)
target_link_libraries(ludash-desktop-notification
    PRIVATE PkgConfig::LUDASH_GIO)
add_library(ludash-session-actions src/compositor/session/SessionActions.cpp)
target_include_directories(ludash-session-actions PUBLIC src)
target_link_libraries(ludash-session-actions PRIVATE PkgConfig::LUDASH_GIO)
add_library(ludash-key-bindings src/compositor/input/KeyBindings.cpp)
target_include_directories(ludash-key-bindings PUBLIC src)
target_link_libraries(ludash-key-bindings
    PUBLIC nlohmann_json::nlohmann_json PkgConfig::LUDASH_XKBCOMMON
    PRIVATE ludash-desktop-preferences ludash-log)
add_library(ludash-tiling
    src/compositor/layout/WindowLayout.cpp
    src/compositor/window/WindowTemplate.cpp
    src/compositor/window/BuiltinWindowTemplates.cpp
    src/compositor/layout/FreeformLayout.cpp
    src/compositor/layout/ScrollingLayout.cpp)
target_include_directories(ludash-tiling PUBLIC src)
target_link_libraries(ludash-tiling PUBLIC ludash-json ludash-text)
add_library(ludash-window-rules src/compositor/window/WindowRules.cpp src/compositor/window/WindowSwitcher.cpp)
target_include_directories(ludash-window-rules PUBLIC src)
target_link_libraries(ludash-window-rules PUBLIC
    ludash-tiling ludash-process-runner ludash-file-io ludash-text)
add_library(ludash-plugin-catalog
    src/config/plugins/PluginCatalog.cpp
    src/config/plugins/ExtensionRegistry.cpp
    src/config/plugins/ExtensionConfiguration.cpp)
target_include_directories(ludash-plugin-catalog PUBLIC src)
target_link_libraries(ludash-plugin-catalog PUBLIC
    ludash-configuration ludash-crypto ludash-json ludash-file-io ludash-text)
target_compile_definitions(ludash-plugin-catalog PRIVATE
    LUDASH_PLUGIN_TARGETS_SOURCE_FILE="${CMAKE_CURRENT_SOURCE_DIR}/data/plugins/targets.json"
    LUDASH_PLUGIN_TARGETS_INSTALL_FILE="${CMAKE_INSTALL_FULL_DATADIR}/lunadash/plugins/targets.json")
install(FILES data/plugins/targets.json data/plugins/catalog.json
    DESTINATION "${CMAKE_INSTALL_DATADIR}/lunadash/plugins")
add_library(ludash-plugins src/compositor/plugins/PluginManager.hpp
    src/compositor/plugins/PluginManager.cpp
    src/compositor/plugins/ExtensionHooks.cpp)
target_include_directories(ludash-plugins PUBLIC src)
target_link_libraries(ludash-plugins PUBLIC
    ludash-plugin-catalog ludash-tiling ludash-crypto ludash-process-runner
    ludash-file-io ludash-text ${CMAKE_DL_LIBS})
target_compile_definitions(ludash-plugins PRIVATE
    LUDASH_PLUGIN_CATALOG_SOURCE_FILE="${CMAKE_CURRENT_SOURCE_DIR}/data/plugins/catalog.json"
    LUDASH_PLUGIN_CATALOG_INSTALL_FILE="${CMAKE_INSTALL_FULL_DATADIR}/lunadash/plugins/catalog.json")
add_library(ludash-default-applications src/compositor/session/DefaultApplications.cpp)
target_include_directories(ludash-default-applications PUBLIC src)
target_link_libraries(ludash-default-applications
    PUBLIC ludash-executable-lookup ludash-config-file)
# wlroots public layer-shell headers include the scanner-generated
# protocol declaration. Some distributions do not install that generated
# header with libwlroots-dev, so generate declarations locally without
# compiling a second protocol implementation.
set(LUDASH_WLR_LAYER_PROTOCOL_HEADER
    ${CMAKE_CURRENT_BINARY_DIR}/wlr-layer-shell-unstable-v1-protocol.h)
add_custom_command(
    OUTPUT ${LUDASH_WLR_LAYER_PROTOCOL_HEADER}
    COMMAND ${WAYLAND_SCANNER} server-header
            ${CMAKE_CURRENT_SOURCE_DIR}/protocols/wlr-layer-shell-unstable-v1.xml
            ${LUDASH_WLR_LAYER_PROTOCOL_HEADER}
    DEPENDS protocols/wlr-layer-shell-unstable-v1.xml
    VERBATIM)

set(LUDASH_XDG_SHELL_PROTOCOL_HEADER
    ${CMAKE_CURRENT_BINARY_DIR}/xdg-shell-protocol.h)
set(LUDASH_XDG_SHELL_PROTOCOL_XML
    ${WAYLAND_PROTOCOLS_DATADIR}/stable/xdg-shell/xdg-shell.xml)
if(NOT EXISTS "${LUDASH_XDG_SHELL_PROTOCOL_XML}")
    message(FATAL_ERROR
        "wayland-protocols xdg-shell XML not found: ${LUDASH_XDG_SHELL_PROTOCOL_XML}")
endif()
add_custom_command(
    OUTPUT ${LUDASH_XDG_SHELL_PROTOCOL_HEADER}
    COMMAND ${WAYLAND_SCANNER} server-header
            ${LUDASH_XDG_SHELL_PROTOCOL_XML}
            ${LUDASH_XDG_SHELL_PROTOCOL_HEADER}
    DEPENDS ${LUDASH_XDG_SHELL_PROTOCOL_XML}
    VERBATIM)

# wlroots 0.17-0.19 include the generated cursor-shape declarations from wlr_cursor_shape_v1.h.
set(LUDASH_CURSOR_SHAPE_PROTOCOL_HEADER
    ${CMAKE_CURRENT_BINARY_DIR}/cursor-shape-v1-protocol.h)
set(LUDASH_CURSOR_SHAPE_PROTOCOL_XML
    ${WAYLAND_PROTOCOLS_DATADIR}/staging/cursor-shape/cursor-shape-v1.xml)
if(NOT EXISTS "${LUDASH_CURSOR_SHAPE_PROTOCOL_XML}")
    message(FATAL_ERROR
        "wayland-protocols cursor-shape XML not found (wayland-protocols 1.32 or newer is required): ${LUDASH_CURSOR_SHAPE_PROTOCOL_XML}")
endif()
add_custom_command(
    OUTPUT ${LUDASH_CURSOR_SHAPE_PROTOCOL_HEADER}
    COMMAND ${WAYLAND_SCANNER} server-header
            ${LUDASH_CURSOR_SHAPE_PROTOCOL_XML}
            ${LUDASH_CURSOR_SHAPE_PROTOCOL_HEADER}
    DEPENDS ${LUDASH_CURSOR_SHAPE_PROTOCOL_XML}
    VERBATIM)

# wlroots 0.17-0.19 include the generated pointer-constraints declarations from
# wlr_pointer_constraints_v1.h.
set(LUDASH_POINTER_CONSTRAINTS_PROTOCOL_HEADER
    ${CMAKE_CURRENT_BINARY_DIR}/pointer-constraints-unstable-v1-protocol.h)
set(LUDASH_POINTER_CONSTRAINTS_PROTOCOL_XML
    ${WAYLAND_PROTOCOLS_DATADIR}/unstable/pointer-constraints/pointer-constraints-unstable-v1.xml)
if(NOT EXISTS "${LUDASH_POINTER_CONSTRAINTS_PROTOCOL_XML}")
    message(FATAL_ERROR
        "wayland-protocols pointer-constraints XML not found: ${LUDASH_POINTER_CONSTRAINTS_PROTOCOL_XML}")
endif()
add_custom_command(
    OUTPUT ${LUDASH_POINTER_CONSTRAINTS_PROTOCOL_HEADER}
    COMMAND ${WAYLAND_SCANNER} server-header
            ${LUDASH_POINTER_CONSTRAINTS_PROTOCOL_XML}
            ${LUDASH_POINTER_CONSTRAINTS_PROTOCOL_HEADER}
    DEPENDS ${LUDASH_POINTER_CONSTRAINTS_PROTOCOL_XML}
    VERBATIM)


set(LUDASH_BACKGROUND_EFFECT_PROTOCOL_XML
    ${CMAKE_CURRENT_SOURCE_DIR}/protocols/ext-background-effect-v1.xml)
set(LUDASH_BACKGROUND_EFFECT_PROTOCOL_HEADER
    ${CMAKE_CURRENT_BINARY_DIR}/ext-background-effect-v1-protocol.h)
set(LUDASH_BACKGROUND_EFFECT_PROTOCOL_CODE
    ${CMAKE_CURRENT_BINARY_DIR}/ext-background-effect-v1-protocol.c)
add_custom_command(
    OUTPUT ${LUDASH_BACKGROUND_EFFECT_PROTOCOL_HEADER}
    COMMAND ${WAYLAND_SCANNER} server-header
            ${LUDASH_BACKGROUND_EFFECT_PROTOCOL_XML}
            ${LUDASH_BACKGROUND_EFFECT_PROTOCOL_HEADER}
    DEPENDS ${LUDASH_BACKGROUND_EFFECT_PROTOCOL_XML}
    VERBATIM)
add_custom_command(
    OUTPUT ${LUDASH_BACKGROUND_EFFECT_PROTOCOL_CODE}
    COMMAND ${WAYLAND_SCANNER} private-code
            ${LUDASH_BACKGROUND_EFFECT_PROTOCOL_XML}
            ${LUDASH_BACKGROUND_EFFECT_PROTOCOL_CODE}
    DEPENDS ${LUDASH_BACKGROUND_EFFECT_PROTOCOL_XML}
    VERBATIM)

add_custom_target(ludash-wlroots-protocol-headers
    DEPENDS ${LUDASH_WLR_LAYER_PROTOCOL_HEADER} ${LUDASH_XDG_SHELL_PROTOCOL_HEADER}
            ${LUDASH_CURSOR_SHAPE_PROTOCOL_HEADER}
            ${LUDASH_POINTER_CONSTRAINTS_PROTOCOL_HEADER})
target_include_directories(ludash-xwayland PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_dependencies(ludash-xwayland ludash-wlroots-protocol-headers)

# wlroots 0.19 exposes capture protocol enums in its public headers but does
# not install the generated declarations on every distribution.
if(WLROOTS_VERSION VERSION_GREATER_EQUAL "0.19")
    set(LUDASH_EXT_CAPTURE_PROTOCOL_HEADER
        ${CMAKE_CURRENT_BINARY_DIR}/ext-image-copy-capture-v1-protocol.h)
    set(LUDASH_EXT_CAPTURE_PROTOCOL_XML
        ${WAYLAND_PROTOCOLS_DATADIR}/staging/ext-image-copy-capture/ext-image-copy-capture-v1.xml)
    if(NOT EXISTS "${LUDASH_EXT_CAPTURE_PROTOCOL_XML}")
        message(FATAL_ERROR
            "wayland-protocols capture XML not found: ${LUDASH_EXT_CAPTURE_PROTOCOL_XML}")
    endif()
    add_custom_command(
        OUTPUT ${LUDASH_EXT_CAPTURE_PROTOCOL_HEADER}
        COMMAND ${WAYLAND_SCANNER} server-header
                ${LUDASH_EXT_CAPTURE_PROTOCOL_XML}
                ${LUDASH_EXT_CAPTURE_PROTOCOL_HEADER}
        DEPENDS ${LUDASH_EXT_CAPTURE_PROTOCOL_XML}
        VERBATIM)
endif()

add_library(ludash-thumbnail-readback src/compositor/renderer/capture/ThumbnailReadback.c)
target_include_directories(ludash-thumbnail-readback PUBLIC src)
target_compile_definitions(ludash-thumbnail-readback PRIVATE WLR_USE_UNSTABLE=1)
target_link_libraries(ludash-thumbnail-readback PUBLIC PkgConfig::WLROOTS)
add_library(ludash-night-color src/compositor/renderer/color/NightColor.c)
target_include_directories(ludash-night-color PUBLIC src)
target_compile_definitions(ludash-night-color PRIVATE WLR_USE_UNSTABLE=1)
target_link_libraries(ludash-night-color PUBLIC PkgConfig::WLROOTS m)
add_library(ludash-scene-backdrop
    src/compositor/renderer/blur/SceneBackdrop.h
    src/compositor/renderer/blur/SceneBackdrop.c)
target_include_directories(ludash-scene-backdrop PUBLIC src)
target_compile_definitions(ludash-scene-backdrop PRIVATE WLR_USE_UNSTABLE=1)
target_link_libraries(ludash-scene-backdrop PUBLIC PkgConfig::WLROOTS m)
add_library(ludash-corner-geometry
    src/compositor/renderer/clip/CornerGeometry.h
    src/compositor/renderer/clip/CornerGeometry.c)
target_include_directories(ludash-corner-geometry PUBLIC src)
target_link_libraries(ludash-corner-geometry PUBLIC m)
add_library(ludash-scene-window-effects
    src/compositor/renderer/clip/WindowCorners.hpp
    src/compositor/renderer/clip/WindowCorners.cpp
    src/compositor/renderer/blur/SurfaceOpacity.hpp
    src/compositor/renderer/blur/SurfaceOpacity.cpp
    src/compositor/renderer/blur/WindowGlass.hpp
    src/compositor/renderer/blur/WindowGlass.cpp)
target_include_directories(ludash-scene-window-effects PUBLIC src)
target_include_directories(ludash-scene-window-effects PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
add_dependencies(ludash-scene-window-effects ludash-wlroots-protocol-headers)
target_compile_definitions(ludash-scene-window-effects PRIVATE WLR_USE_UNSTABLE=1)
target_link_libraries(ludash-scene-window-effects
    PUBLIC ludash-scene-backdrop ludash-corner-geometry
           PkgConfig::WAYLAND_SERVER PkgConfig::WLROOTS
    PRIVATE ludash-log)
pkg_check_modules(LUDASH_LIBDRM REQUIRED IMPORTED_TARGET libdrm)
# What both sessions' display servers share: the scene's layers, night light and the main
# loop with GLib's.
add_library(ludash-display-common
    src/compositor/display/DesktopScene.cpp
    src/compositor/display/MainLoop.cpp)
target_include_directories(ludash-display-common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(ludash-display-common
    PUBLIC KrakenWX::common
    PRIVATE ludash-log PkgConfig::LUDASH_GIO)

if(LUDASH_SESSION STREQUAL "wayland")
    add_library(ludash-display-server
        src/compositor/server/CursorShake.cpp
        src/compositor/server/DisplayServer.cpp
        src/compositor/server/DisplaySettings.cpp
        src/compositor/server/InputDevices.cpp
        src/compositor/server/InputPreferences.cpp
        src/compositor/server/InputSeat.cpp
        src/compositor/server/LayerSurfaces.cpp
        src/compositor/server/LockScreen.cpp
        src/compositor/server/OutputCapture.cpp
        src/compositor/server/X11Display.cpp)
    target_include_directories(ludash-display-server PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(ludash-display-server
        PUBLIC ludash-display-common KrakenWX::wayland ludash-json
        PRIVATE ludash-configuration ludash-desktop-preferences ludash-file-io ludash-log
                ludash-input-settings ludash-executable-lookup PkgConfig::LUDASH_LIBDRM)
endif()

# The X11 session: LunaDash as the compositing window manager of an X display.
if(LUDASH_SESSION STREQUAL "x11")
    add_library(ludash-x11-session
        src/compositor/xsession/X11Compositor.cpp
        src/compositor/xsession/X11InputPreferences.cpp
        src/compositor/xsession/X11Windows.cpp)
    target_include_directories(ludash-x11-session PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(ludash-x11-session
        PUBLIC ludash-display-common KrakenWX::x11 ludash-json
        PRIVATE ludash-log ludash-desktop-preferences)
endif()

add_library(ludash-wayland
    src/compositor/wayland/NightLight.cpp
    src/compositor/window/Arrange.cpp
    src/compositor/window/WindowFocus.cpp
    src/compositor/window/WindowBorders.cpp
    src/compositor/window/WindowDecorations.cpp
    src/compositor/window/WindowLayoutSettings.cpp
    src/compositor/window/WorkspaceOverview.cpp
    src/compositor/window/OverviewTiles.cpp
    src/compositor/window/OverviewDrag.cpp
    src/compositor/window/animation/AnimationProfile.cpp
    src/compositor/wayland/WaylandCompositor.cpp
    src/compositor/session/SessionStartup.cpp
    src/compositor/session/SessionShell.cpp
    src/compositor/session/ShellHold.cpp
    src/compositor/session/SessionSplash.cpp
    src/compositor/session/SessionHelpers.cpp
    src/compositor/session/ShellLocation.cpp
    src/compositor/session/ShellRequests.cpp
    src/compositor/capture/ScreenshotRequests.cpp
    src/compositor/client/ClientWindowControl.cpp
    src/compositor/commands/BuiltinCommands.cpp
    src/compositor/commands/CommandArguments.cpp
    src/compositor/commands/CaptureCommands.cpp
    src/compositor/commands/DisplayCommands.cpp
    src/compositor/commands/ExtensionCommands.cpp
    src/compositor/commands/LaunchCommands.cpp
    src/compositor/commands/QueryCommands.cpp
    src/compositor/commands/SessionCommands.cpp
    src/compositor/commands/SettingsCommands.cpp
    src/compositor/commands/WallpaperCommands.cpp
    src/compositor/commands/WindowCommands.cpp
    src/compositor/ipc/Events.cpp
    src/compositor/ipc/StateSnapshot.cpp
    src/compositor/input/CompositorActions.cpp
    src/compositor/wayland/DebugSnapshot.cpp
    src/compositor/wayland/Register.cpp
    src/compositor/wayland/Runtime.cpp
    src/compositor/wayland/EventLoop.cpp
    src/compositor/wayland/Output.cpp
    src/compositor/wayland/OutputComponent.cpp
    src/compositor/wayland/BackgroundEffectManager.cpp
    src/compositor/wayland/WorkspaceProtocol.cpp
    src/compositor/wayland/IdleNotify.cpp
    src/compositor/wayland/SessionLock.cpp
    src/compositor/wayland/ForeignToplevels.cpp
    src/compositor/wayland/DisplayConfiguration.cpp
    src/compositor/wayland/Surface.cpp
    src/compositor/wayland/XdgShellComponent.cpp
    src/compositor/wayland/LayerShellComponent.cpp
    src/compositor/wayland/WindowCaptureComponent.cpp
    src/compositor/wayland/XWayland.cpp
    src/compositor/xwayland/WindowIcon.cpp
    src/compositor/wayland/XdgPopup.cpp
    src/compositor/input/Input.cpp
    src/compositor/input/InputDeviceComponent.cpp
    src/compositor/input/PointerComponent.cpp
    src/compositor/input/PointerCursor.cpp
    src/compositor/input/TextInputComponent.cpp
    src/compositor/input/ClipboardComponent.cpp
    src/compositor/settings/SettingsApi.cpp
    src/compositor/window/WindowPointer.cpp
    src/compositor/window/WindowSwitch.cpp
    src/compositor/input/Keyboard.cpp
    src/compositor/input/Pointer.cpp
    src/compositor/ipc/ControlServer.cpp
    ${LUDASH_WLR_LAYER_PROTOCOL_HEADER}
    ${LUDASH_XDG_SHELL_PROTOCOL_HEADER}
    ${LUDASH_CURSOR_SHAPE_PROTOCOL_HEADER}
    ${LUDASH_BACKGROUND_EFFECT_PROTOCOL_HEADER}
    ${LUDASH_BACKGROUND_EFFECT_PROTOCOL_CODE}
    ${LUDASH_EXT_CAPTURE_PROTOCOL_HEADER})
target_include_directories(ludash-wayland
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src
    PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
target_compile_definitions(ludash-wayland
    PRIVATE
        WLR_USE_UNSTABLE=1
        LUDASH_SHELL_SOURCE_DIR="${LUDASH_SHELL_SOURCE_DIR}"
        LUDASH_SCRIPT_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/scripts")

pkg_check_modules(LUDASH_XCB_EWMH IMPORTED_TARGET xcb-ewmh)
if(LUDASH_XCB_EWMH_FOUND)
    target_compile_definitions(ludash-wayland PRIVATE LUDASH_HAS_XCB_EWMH=1)
    target_link_libraries(ludash-wayland PRIVATE PkgConfig::LUDASH_XCB_EWMH)
else()
    target_compile_definitions(ludash-wayland PRIVATE LUDASH_HAS_XCB_EWMH=0)
endif()
target_link_libraries(ludash-wayland
    PUBLIC
        ludash-screen-capture
        ludash-session-config
        ludash-session-environment
        ludash-session-services
        ludash-render-selection
        ludash-shell-renderer
        ludash-launch-policy
        ludash-session-actions
        ludash-desktop-notification
        ludash-key-bindings
        ludash-default-applications
        ludash-input-settings
        ludash-xwayland
        ludash-animation
        ludash-configuration
        ludash-wallpaper
        ludash-tiling
        ludash-window-rules
        ludash-thumbnail-readback
        ludash-scene-window-effects
        ludash-night-color
        ludash-theme-sync
        ludash-plugins
        ludash-crypto
        ludash-json
        ludash-text
        ludash-file-io
        ludash-process-runner
        ludash-log
        PkgConfig::WAYLAND_SERVER
        PkgConfig::WLROOTS
        PkgConfig::LUDASH_LIBINPUT
        PkgConfig::LUDASH_XKBCOMMON)
target_compile_options(ludash-wayland PRIVATE -Wall -Wextra -Wpedantic)

add_executable(ludash-compositor src/compositor/Main.cpp
    src/compositor/session/CompositorCommandLine.cpp)
target_link_libraries(ludash-compositor PRIVATE ludash-wayland)
set_target_properties(ludash-compositor PROPERTIES OUTPUT_NAME lunadash-compositor)
add_custom_command(TARGET ludash-compositor POST_BUILD COMMAND ${CMAKE_COMMAND} -E create_symlink $<TARGET_FILE_NAME:ludash-compositor> ${CMAKE_CURRENT_BINARY_DIR}/ludash-compositor)
add_executable(ludashctl src/ctl/Main.cpp src/ctl/command/ControlClient.cpp
    src/ctl/command/DebugCommand.cpp)
target_include_directories(ludashctl PRIVATE src)
target_link_libraries(ludashctl PRIVATE nlohmann_json::nlohmann_json)
set_target_properties(ludashctl PROPERTIES OUTPUT_NAME lunadashctl)
add_custom_command(TARGET ludashctl POST_BUILD COMMAND ${CMAKE_COMMAND} -E create_symlink $<TARGET_FILE_NAME:ludashctl> ${CMAKE_CURRENT_BINARY_DIR}/ludashctl)
include(${CMAKE_CURRENT_LIST_DIR}/modules/Plugins.cmake)
configure_file(data/lunadash.desktop.in lunadash.desktop @ONLY)
install(TARGETS ludash-compositor ludashctl RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(PROGRAMS ${CMAKE_CURRENT_BINARY_DIR}/ludash-compositor ${CMAKE_CURRENT_BINARY_DIR}/ludashctl DESTINATION ${CMAKE_INSTALL_BINDIR})
install(PROGRAMS scripts/lunadash-session scripts/ludash-session scripts/lunadash-clipboard-history
    scripts/lunadash-screencast-chooser DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/lunadash.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/wayland-sessions)
# Slint shell files.
if(LUDASH_INSTALL_SHELL)
    install(DIRECTORY "${LUDASH_SHELL_SOURCE_DIR}/"
        DESTINATION ${CMAKE_INSTALL_DATADIR}/lunadash/shell
        FILES_MATCHING
            REGEX ".*\\.(slint|po|svg|png|jpg|jpeg|webp|gif)$"
            PATTERN "theme.json"
            PATTERN "LICENSE"
            PATTERN ".git" EXCLUDE
            PATTERN ".github" EXCLUDE
            PATTERN "scripts" EXCLUDE
            PATTERN "tests" EXCLUDE)
else()
    # Without the LunaDash shell the system default runs none; a user's config.toml can name
    # a custom shell.
    file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/config.toml" "[session]\nshell = \"none\"\n")
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/config.toml"
        DESTINATION ${CMAKE_INSTALL_SYSCONFDIR}/xdg/LunaDash)
endif()
install(DIRECTORY data/assets/ DESTINATION ${CMAKE_INSTALL_DATADIR}/lunadash/data/assets)
install(FILES data/assets/lunadash.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/512x512/apps)
install(DIRECTORY data/wallpapers/ DESTINATION ${CMAKE_INSTALL_DATADIR}/ludash/wallpapers)
# ananicy-cpp reads its rules only from /etc/ananicy.d; see the file for why the
# session needs them. Without ananicy-cpp the file is inert.
install(FILES data/session/lunadash-session.rules
        DESTINATION ${CMAKE_INSTALL_FULL_SYSCONFDIR}/ananicy.d)
install(FILES data/session/launch-capabilities.json
    DESTINATION ${CMAKE_INSTALL_DATADIR}/lunadash/session)
