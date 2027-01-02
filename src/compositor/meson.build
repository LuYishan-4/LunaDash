# compositor: the session's modules, then the display server and compositor of the chosen
# session.

source_root = meson.project_source_root()

lunadash_wallpaper = static_library('lunadash-wallpaper',
    'wallpaper/VideoWallpaperPlayer.cpp',
    'wallpaper/WallpaperPalette.cpp',
    'wallpaper/WallpaperSettings.cpp',
    cpp_args: '-DLUNADASH_WALLPAPER_SOURCE_DIR="@0@"'.format(source_root / 'data/wallpapers'),
    include_directories: src_include,
    dependencies: [
        lunadash_configuration_dep, lunadash_process_runner_dep, lunadash_image_dep,
        lunadash_file_io_dep, lunadash_text_dep,
    ],
)
lunadash_wallpaper_dep = declare_dependency(link_with: lunadash_wallpaper,
    include_directories: src_include,
    dependencies: [lunadash_configuration_dep, lunadash_process_runner_dep])

lunadash_input_settings = static_library('lunadash-input-settings',
    'input/InputSettings.cpp',
    cpp_args: '-DLUNADASH_HAS_XKBREGISTRY=@0@'.format(xkbregistry_dep.found().to_int()),
    include_directories: src_include,
    dependencies: [xkbcommon_dep, xkbregistry_dep],
)
lunadash_input_settings_dep = declare_dependency(link_with: lunadash_input_settings,
    include_directories: src_include, dependencies: xkbcommon_dep)

lunadash_key_bindings = static_library('lunadash-key-bindings',
    'input/KeyBindings.cpp',
    include_directories: src_include,
    dependencies: [nlohmann_json_dep, xkbcommon_dep, lunadash_desktop_preferences_dep, lunadash_log_dep],
)
lunadash_key_bindings_dep = declare_dependency(link_with: lunadash_key_bindings,
    include_directories: src_include, dependencies: [nlohmann_json_dep, xkbcommon_dep])

lunadash_screen_capture = static_library('lunadash-screen-capture',
    'capture/ScreenCapture.cpp',
    include_directories: src_include,
    dependencies: lunadash_process_runner_dep,
)
lunadash_screen_capture_dep = declare_dependency(link_with: lunadash_screen_capture,
    include_directories: src_include, dependencies: lunadash_process_runner_dep)

# ----- Session ----------------------------------------------------------------

lunadash_session_environment = static_library('lunadash-session-environment',
    'session/SessionEnvironment.cpp',
    cpp_args: '-DLUNADASH_ASSET_SOURCE_DIR="@0@"'.format(source_root / 'data/assets'),
    include_directories: src_include,
    dependencies: nlohmann_json_dep,
)
lunadash_session_environment_dep = declare_dependency(link_with: lunadash_session_environment,
    include_directories: src_include, dependencies: nlohmann_json_dep)

lunadash_session_services = static_library('lunadash-session-services',
    'session/LoginKeyring.cpp',
    'session/SessionServices.cpp',
    include_directories: src_include,
    dependencies: [lunadash_process_runner_dep, lunadash_log_dep, sd_bus_dep],
)
lunadash_session_services_dep = declare_dependency(link_with: lunadash_session_services,
    include_directories: src_include, dependencies: [lunadash_process_runner_dep, sd_bus_dep])

lunadash_launch_policy = static_library('lunadash-launch-policy',
    'session/LaunchPolicy.cpp',
    cpp_args: [
        '-DLUNADASH_LAUNCH_CAPABILITIES_INSTALL_FILE="@0@"'.format(
            prefix / datadir / 'lunadash/session/launch-capabilities.json'),
        '-DLUNADASH_LAUNCH_CAPABILITIES_SOURCE_FILE="@0@"'.format(
            source_root / 'data/session/launch-capabilities.json'),
    ],
    include_directories: src_include,
    dependencies: lunadash_config_file_dep,
)
lunadash_launch_policy_dep = declare_dependency(link_with: lunadash_launch_policy,
    include_directories: src_include)

lunadash_desktop_notification = static_library('lunadash-desktop-notification',
    'session/DesktopNotification.cpp',
    include_directories: src_include,
    dependencies: sd_bus_dep,
)
lunadash_desktop_notification_dep = declare_dependency(link_with: lunadash_desktop_notification,
    include_directories: src_include)

lunadash_session_actions = static_library('lunadash-session-actions',
    'session/SessionActions.cpp',
    include_directories: src_include,
    dependencies: sd_bus_dep,
)
lunadash_session_actions_dep = declare_dependency(link_with: lunadash_session_actions,
    include_directories: src_include)

lunadash_default_applications = static_library('lunadash-default-applications',
    'session/DefaultApplications.cpp',
    include_directories: src_include,
    dependencies: [lunadash_executable_lookup_dep, lunadash_config_file_dep],
)
lunadash_default_applications_dep = declare_dependency(link_with: lunadash_default_applications,
    include_directories: src_include,
    dependencies: [lunadash_executable_lookup_dep, lunadash_config_file_dep])

lunadash_shell_renderer = static_library('lunadash-shell-renderer',
    'session/ShellRendering.cpp',
    include_directories: src_include,
)
lunadash_shell_renderer_dep = declare_dependency(link_with: lunadash_shell_renderer,
    include_directories: src_include)

# ----- Windows and layout -----------------------------------------------------

lunadash_tiling = static_library('lunadash-tiling',
    'layout/DwindleLayout.cpp',
    'window/BuiltinWindowTemplates.cpp',
    'window/WindowTemplate.cpp',
    include_directories: src_include,
    dependencies: [lunadash_json_dep, lunadash_text_dep],
)
lunadash_tiling_dep = declare_dependency(link_with: lunadash_tiling,
    include_directories: src_include, dependencies: [lunadash_json_dep, lunadash_text_dep])

lunadash_window_rules = static_library('lunadash-window-rules',
    'window/WindowRules.cpp',
    'window/WindowSwitcher.cpp',
    include_directories: src_include,
    dependencies: [lunadash_tiling_dep, lunadash_process_runner_dep, lunadash_file_io_dep, lunadash_text_dep],
)
lunadash_window_rules_dep = declare_dependency(link_with: lunadash_window_rules,
    include_directories: src_include,
    dependencies: [lunadash_tiling_dep, lunadash_process_runner_dep, lunadash_file_io_dep, lunadash_text_dep])

# Window open, close and move animations on the scene.
lunadash_animation = static_library('lunadash-animation',
    'window/animation/SceneAnimation.cpp',
    include_directories: src_include,
    dependencies: krakenwx_common_dep,
)
lunadash_animation_dep = declare_dependency(link_with: lunadash_animation,
    include_directories: src_include, dependencies: krakenwx_common_dep)

# ----- Display ----------------------------------------------------------------

# What both sessions' display servers share: the scene's layers, night light and the main
# loop with the session bus.
lunadash_display_common = static_library('lunadash-display-common',
    'display/DesktopScene.cpp',
    'display/MainLoop.cpp',
    include_directories: src_include,
    dependencies: [krakenwx_common_dep, lunadash_log_dep, lunadash_dbus_dep],
)
lunadash_display_common_dep = declare_dependency(link_with: lunadash_display_common,
    include_directories: src_include, dependencies: krakenwx_common_dep)

if session == 'x11'
    # The X11 session: LunaDash as the compositing window manager of an X display.
    lunadash_x11_session = static_library('lunadash-x11-session',
        'xsession/X11Compositor.cpp',
        'xsession/X11InputPreferences.cpp',
        'xsession/X11Windows.cpp',
        include_directories: src_include,
        dependencies: [
            lunadash_display_common_dep, krakenwx_session_dep, lunadash_json_dep,
            lunadash_log_dep, lunadash_desktop_preferences_dep,
        ],
    )
    lunadash_x11_session_dep = declare_dependency(link_with: lunadash_x11_session,
        include_directories: src_include,
        dependencies: [lunadash_display_common_dep, krakenwx_session_dep, lunadash_json_dep])
endif

if session == 'wayland'
    # The display server of the Wayland session: outputs, input devices and the seat,
    # layer surfaces, the lock screen and XWayland.
    lunadash_display_server = static_library('lunadash-display-server',
        'server/ClipboardKeeper.cpp',
        'server/CursorShake.cpp',
        'server/DisplayServer.cpp',
        'server/DisplaySettings.cpp',
        'server/InputDevices.cpp',
        'server/InputPreferences.cpp',
        'server/InputSeat.cpp',
        'server/LayerSurfaces.cpp',
        'server/LockScreen.cpp',
        'server/OutputCapture.cpp',
        'server/Presentation.cpp',
        'server/X11Display.cpp',
        include_directories: src_include,
        dependencies: [
            lunadash_display_common_dep, krakenwx_session_dep, lunadash_json_dep,
            lunadash_configuration_dep, lunadash_desktop_preferences_dep, lunadash_file_io_dep,
            lunadash_log_dep, lunadash_input_settings_dep, lunadash_executable_lookup_dep, libdrm_dep,
        ],
    )
    lunadash_display_server_dep = declare_dependency(link_with: lunadash_display_server,
        include_directories: src_include,
        dependencies: [lunadash_display_common_dep, krakenwx_session_dep, lunadash_json_dep])

    # The compositor of the Wayland session.
    lunadash_wayland_deps = [
        lunadash_display_server_dep,
        lunadash_screen_capture_dep,
        lunadash_session_config_dep,
        lunadash_session_environment_dep,
        lunadash_session_services_dep,
        lunadash_shell_renderer_dep,
        lunadash_launch_policy_dep,
        lunadash_session_actions_dep,
        lunadash_desktop_notification_dep,
        lunadash_key_bindings_dep,
        lunadash_default_applications_dep,
        lunadash_input_settings_dep,
        lunadash_animation_dep,
        lunadash_configuration_dep,
        lunadash_wallpaper_dep,
        lunadash_tiling_dep,
        lunadash_window_rules_dep,
        lunadash_json_dep,
        lunadash_text_dep,
        lunadash_file_io_dep,
        lunadash_process_runner_dep,
        lunadash_log_dep,
        lunadash_image_dep,
        libdrm_dep,
        # Places dialogs, tool palettes and menus: subprojects/nkwx-zone.wrap.
        dependency('nkwx-zone', fallback: 'nkwx-zone'),
    ]
    lunadash_wayland = static_library('lunadash-wayland',
        'capture/ScreenshotRequests.cpp',
        'client/ClientWindow.cpp',
        'client/ClientWindowControl.cpp',
        'commands/BuiltinCommands.cpp',
        'commands/CaptureCommands.cpp',
        'commands/CommandArguments.cpp',
        'commands/DisplayCommands.cpp',
        'commands/LaunchCommands.cpp',
        'commands/QueryCommands.cpp',
        'commands/SessionCommands.cpp',
        'commands/SettingsCommands.cpp',
        'commands/WallpaperCommands.cpp',
        'commands/WindowCommands.cpp',
        'input/CompositorActions.cpp',
        'input/Input.cpp',
        'ipc/ControlServer.cpp',
        'ipc/Events.cpp',
        'ipc/StateSnapshot.cpp',
        'session/SessionHelpers.cpp',
        'session/SessionShell.cpp',
        'session/SessionSplash.cpp',
        'session/SessionStartup.cpp',
        'session/ShellHold.cpp',
        'session/ShellLocation.cpp',
        'session/ShellRequests.cpp',
        'wayland/Layers.cpp',
        'wayland/Runtime.cpp',
        'wayland/WaylandCompositor.cpp',
        'wayland/Windows.cpp',
        'wayland/WorkspaceProtocol.cpp',
        'window/Arrange.cpp',
        'window/OverviewDrag.cpp',
        'window/OverviewTiles.cpp',
        'window/WindowEffects.cpp',
        'window/WindowFocus.cpp',
        'window/WindowIcon.cpp',
        'window/WindowLayoutSettings.cpp',
        'window/WindowPointer.cpp',
        'window/WindowSwitch.cpp',
        'window/WorkspaceOverview.cpp',
        'window/animation/AnimationProfile.cpp',
        'window/WindowZones.cpp',
        cpp_args: [
            '-DLUNADASH_SHELL_SOURCE_DIR="@0@"'.format(shell_source_dir),
        ],
        override_options: ['warning_level=3'],
        include_directories: src_include,
        dependencies: lunadash_wayland_deps,
    )
    lunadash_wayland_dep = declare_dependency(link_with: lunadash_wayland,
        include_directories: src_include, dependencies: lunadash_wayland_deps)
endif
