# compositor: the session's modules, then the display server and compositor of the chosen
# session.

source_root = meson.project_source_root()

ludash_wallpaper = static_library('ludash-wallpaper',
    'wallpaper/VideoWallpaperPlayer.cpp',
    'wallpaper/WallpaperPalette.cpp',
    'wallpaper/WallpaperSettings.cpp',
    cpp_args: '-DLUDASH_WALLPAPER_SOURCE_DIR="@0@"'.format(source_root / 'data/wallpapers'),
    include_directories: src_include,
    dependencies: [ludash_configuration_dep, ludash_process_runner_dep, gio_dep, gdk_pixbuf_dep],
)
ludash_wallpaper_dep = declare_dependency(link_with: ludash_wallpaper,
    include_directories: src_include,
    dependencies: [ludash_configuration_dep, ludash_process_runner_dep, gio_dep, gdk_pixbuf_dep])

ludash_input_settings = static_library('ludash-input-settings',
    'input/InputSettings.cpp',
    cpp_args: '-DLUDASH_HAS_XKBREGISTRY=@0@'.format(xkbregistry_dep.found().to_int()),
    include_directories: src_include,
    dependencies: [xkbcommon_dep, xkbregistry_dep],
)
ludash_input_settings_dep = declare_dependency(link_with: ludash_input_settings,
    include_directories: src_include, dependencies: xkbcommon_dep)

ludash_key_bindings = static_library('ludash-key-bindings',
    'input/KeyBindings.cpp',
    include_directories: src_include,
    dependencies: [nlohmann_json_dep, xkbcommon_dep, ludash_desktop_preferences_dep, ludash_log_dep],
)
ludash_key_bindings_dep = declare_dependency(link_with: ludash_key_bindings,
    include_directories: src_include, dependencies: [nlohmann_json_dep, xkbcommon_dep])

ludash_screen_capture = static_library('ludash-screen-capture',
    'capture/ScreenCapture.cpp',
    include_directories: src_include,
    dependencies: ludash_process_runner_dep,
)
ludash_screen_capture_dep = declare_dependency(link_with: ludash_screen_capture,
    include_directories: src_include, dependencies: ludash_process_runner_dep)

# ----- Session ----------------------------------------------------------------

ludash_session_environment = static_library('ludash-session-environment',
    'session/SessionEnvironment.cpp',
    cpp_args: '-DLUDASH_ASSET_SOURCE_DIR="@0@"'.format(source_root / 'data/assets'),
    include_directories: src_include,
    dependencies: nlohmann_json_dep,
)
ludash_session_environment_dep = declare_dependency(link_with: ludash_session_environment,
    include_directories: src_include, dependencies: nlohmann_json_dep)

ludash_session_services = static_library('ludash-session-services',
    'session/LoginKeyring.cpp',
    'session/SessionServices.cpp',
    include_directories: src_include,
    dependencies: [ludash_process_runner_dep, ludash_log_dep, gio_dep],
)
ludash_session_services_dep = declare_dependency(link_with: ludash_session_services,
    include_directories: src_include, dependencies: ludash_process_runner_dep)

ludash_launch_policy = static_library('ludash-launch-policy',
    'session/LaunchPolicy.cpp',
    cpp_args: [
        '-DLUDASH_LAUNCH_CAPABILITIES_INSTALL_FILE="@0@"'.format(
            prefix / datadir / 'lunadash/session/launch-capabilities.json'),
        '-DLUDASH_LAUNCH_CAPABILITIES_SOURCE_FILE="@0@"'.format(
            source_root / 'data/session/launch-capabilities.json'),
    ],
    include_directories: src_include,
    dependencies: ludash_config_file_dep,
)
ludash_launch_policy_dep = declare_dependency(link_with: ludash_launch_policy,
    include_directories: src_include)

ludash_desktop_notification = static_library('ludash-desktop-notification',
    'session/DesktopNotification.cpp',
    include_directories: src_include,
    dependencies: gio_dep,
)
ludash_desktop_notification_dep = declare_dependency(link_with: ludash_desktop_notification,
    include_directories: src_include)

ludash_session_actions = static_library('ludash-session-actions',
    'session/SessionActions.cpp',
    include_directories: src_include,
    dependencies: gio_dep,
)
ludash_session_actions_dep = declare_dependency(link_with: ludash_session_actions,
    include_directories: src_include)

ludash_default_applications = static_library('ludash-default-applications',
    'session/DefaultApplications.cpp',
    include_directories: src_include,
    dependencies: [ludash_executable_lookup_dep, ludash_config_file_dep],
)
ludash_default_applications_dep = declare_dependency(link_with: ludash_default_applications,
    include_directories: src_include,
    dependencies: [ludash_executable_lookup_dep, ludash_config_file_dep])

ludash_shell_renderer = static_library('ludash-shell-renderer',
    'session/ShellRendering.cpp',
    include_directories: src_include,
)
ludash_shell_renderer_dep = declare_dependency(link_with: ludash_shell_renderer,
    include_directories: src_include)

# ----- Windows and layout -----------------------------------------------------

ludash_tiling = static_library('ludash-tiling',
    'layout/FreeformLayout.cpp',
    'layout/ScrollingLayout.cpp',
    'window/BuiltinWindowTemplates.cpp',
    'window/WindowTemplate.cpp',
    include_directories: src_include,
    dependencies: [ludash_json_dep, ludash_text_dep],
)
ludash_tiling_dep = declare_dependency(link_with: ludash_tiling,
    include_directories: src_include, dependencies: [ludash_json_dep, ludash_text_dep])

ludash_window_rules = static_library('ludash-window-rules',
    'window/WindowRules.cpp',
    'window/WindowSwitcher.cpp',
    include_directories: src_include,
    dependencies: [ludash_tiling_dep, ludash_process_runner_dep, ludash_file_io_dep, ludash_text_dep],
)
ludash_window_rules_dep = declare_dependency(link_with: ludash_window_rules,
    include_directories: src_include,
    dependencies: [ludash_tiling_dep, ludash_process_runner_dep, ludash_file_io_dep, ludash_text_dep])

# Window open, close and move animations on the scene.
ludash_animation = static_library('ludash-animation',
    'window/animation/SceneAnimation.cpp',
    include_directories: src_include,
    dependencies: krakenwx_common_dep,
)
ludash_animation_dep = declare_dependency(link_with: ludash_animation,
    include_directories: src_include, dependencies: krakenwx_common_dep)

# ----- Display ----------------------------------------------------------------

# What both sessions' display servers share: the scene's layers, night light and the main
# loop with GLib's.
ludash_display_common = static_library('ludash-display-common',
    'display/DesktopScene.cpp',
    'display/MainLoop.cpp',
    include_directories: src_include,
    dependencies: [krakenwx_common_dep, ludash_log_dep, gio_dep],
)
ludash_display_common_dep = declare_dependency(link_with: ludash_display_common,
    include_directories: src_include, dependencies: krakenwx_common_dep)

if session == 'x11'
    # The X11 session: LunaDash as the compositing window manager of an X display.
    ludash_x11_session = static_library('ludash-x11-session',
        'xsession/X11Compositor.cpp',
        'xsession/X11InputPreferences.cpp',
        'xsession/X11Windows.cpp',
        include_directories: src_include,
        dependencies: [
            ludash_display_common_dep, krakenwx_session_dep, ludash_json_dep,
            ludash_log_dep, ludash_desktop_preferences_dep,
        ],
    )
    ludash_x11_session_dep = declare_dependency(link_with: ludash_x11_session,
        include_directories: src_include,
        dependencies: [ludash_display_common_dep, krakenwx_session_dep, ludash_json_dep])
endif

if session == 'wayland'
    # The display server of the Wayland session: outputs, input devices and the seat,
    # layer surfaces, the lock screen and XWayland.
    ludash_display_server = static_library('ludash-display-server',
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
            ludash_display_common_dep, krakenwx_session_dep, ludash_json_dep,
            ludash_configuration_dep, ludash_desktop_preferences_dep, ludash_file_io_dep,
            ludash_log_dep, ludash_input_settings_dep, ludash_executable_lookup_dep, libdrm_dep,
        ],
    )
    ludash_display_server_dep = declare_dependency(link_with: ludash_display_server,
        include_directories: src_include,
        dependencies: [ludash_display_common_dep, krakenwx_session_dep, ludash_json_dep])

    # The compositor of the Wayland session.
    ludash_wayland_deps = [
        ludash_display_server_dep,
        ludash_screen_capture_dep,
        ludash_session_config_dep,
        ludash_session_environment_dep,
        ludash_session_services_dep,
        ludash_shell_renderer_dep,
        ludash_launch_policy_dep,
        ludash_session_actions_dep,
        ludash_desktop_notification_dep,
        ludash_key_bindings_dep,
        ludash_default_applications_dep,
        ludash_input_settings_dep,
        ludash_animation_dep,
        ludash_configuration_dep,
        ludash_wallpaper_dep,
        ludash_tiling_dep,
        ludash_window_rules_dep,
        ludash_theme_sync_dep,
        ludash_json_dep,
        ludash_text_dep,
        ludash_file_io_dep,
        ludash_process_runner_dep,
        ludash_log_dep,
        gdk_pixbuf_dep,
        libdrm_dep,
    ]
    ludash_wayland = static_library('ludash-wayland',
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
        'wayland/DebugSnapshot.cpp',
        'wayland/Layers.cpp',
        'wayland/Runtime.cpp',
        'wayland/WaylandCompositor.cpp',
        'wayland/Windows.cpp',
        'wayland/WorkspaceProtocol.cpp',
        'window/Arrange.cpp',
        'window/OverviewDrag.cpp',
        'window/OverviewTiles.cpp',
        'window/WindowBorders.cpp',
        'window/WindowEffects.cpp',
        'window/WindowFocus.cpp',
        'window/WindowIcon.cpp',
        'window/WindowLayoutSettings.cpp',
        'window/WindowPointer.cpp',
        'window/WindowSwitch.cpp',
        'window/WorkspaceOverview.cpp',
        'window/animation/AnimationProfile.cpp',
        cpp_args: [
            '-DLUDASH_SHELL_SOURCE_DIR="@0@"'.format(shell_source_dir),
            '-DLUDASH_SCRIPT_SOURCE_DIR="@0@"'.format(source_root / 'scripts'),
        ],
        override_options: ['warning_level=3'],
        include_directories: src_include,
        dependencies: ludash_wayland_deps,
    )
    ludash_wayland_dep = declare_dependency(link_with: ludash_wayland,
        include_directories: src_include, dependencies: ludash_wayland_deps)
endif
