# config: settings files and desktop preferences. Depends only on core.

ludash_config_file = static_library('ludash-config-file',
    'file/ConfigFile.cpp',
    'file/FormerFiles.cpp',
    include_directories: src_include,
    dependencies: [ludash_toml_dep, ludash_file_io_dep, ludash_log_dep],
)
ludash_config_file_dep = declare_dependency(link_with: ludash_config_file,
    include_directories: src_include, dependencies: ludash_toml_dep)

ludash_desktop_preferences = static_library('ludash-desktop-preferences',
    'desktop/DesktopPreferenceStore.cpp',
    include_directories: src_include,
    dependencies: ludash_config_file_dep,
)
ludash_desktop_preferences_dep = declare_dependency(link_with: ludash_desktop_preferences,
    include_directories: src_include, dependencies: ludash_config_file_dep)

ludash_appearance_presets = static_library('ludash-appearance-presets',
    'appearance/AppearancePresets.cpp',
    include_directories: src_include,
    dependencies: [ludash_desktop_preferences_dep, nlohmann_json_dep],
)
ludash_appearance_presets_dep = declare_dependency(link_with: ludash_appearance_presets,
    include_directories: src_include,
    dependencies: [ludash_desktop_preferences_dep, nlohmann_json_dep])

ludash_appearance_palette = static_library('ludash-appearance-palette',
    'appearance/AppearancePalette.cpp',
    include_directories: src_include,
    dependencies: nlohmann_json_dep,
)
ludash_appearance_palette_dep = declare_dependency(link_with: ludash_appearance_palette,
    include_directories: src_include, dependencies: nlohmann_json_dep)

ludash_configuration = static_library('ludash-configuration',
    'desktop/DesktopPreferences.cpp',
    include_directories: src_include,
    dependencies: [
        gio_dep, ludash_desktop_preferences_dep, ludash_appearance_presets_dep,
        ludash_appearance_palette_dep,
    ],
)
ludash_configuration_dep = declare_dependency(link_with: ludash_configuration,
    include_directories: src_include,
    dependencies: [
        gio_dep, ludash_desktop_preferences_dep, ludash_appearance_presets_dep,
        ludash_appearance_palette_dep,
    ])

ludash_theme_sync = static_library('ludash-theme-sync',
    'appearance/ThemeSync.cpp',
    include_directories: src_include,
    dependencies: [ludash_executable_lookup_dep, nlohmann_json_dep, gio_dep],
)
ludash_theme_sync_dep = declare_dependency(link_with: ludash_theme_sync,
    include_directories: src_include,
    dependencies: [ludash_executable_lookup_dep, nlohmann_json_dep])

ludash_session_config = static_library('ludash-session-config',
    'session/SessionConfig.cpp',
    include_directories: src_include,
    dependencies: [ludash_config_file_dep, ludash_file_io_dep],
)
ludash_session_config_dep = declare_dependency(link_with: ludash_session_config,
    include_directories: src_include, dependencies: ludash_config_file_dep)
