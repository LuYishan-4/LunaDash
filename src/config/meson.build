# config: settings files and desktop preferences. Depends only on core.

lunadash_config_file = static_library('lunadash-config-file',
    'file/ConfigFile.cpp',
    include_directories: src_include,
    dependencies: [lunadash_toml_dep, lunadash_file_io_dep, lunadash_log_dep],
)
lunadash_config_file_dep = declare_dependency(link_with: lunadash_config_file,
    include_directories: src_include, dependencies: lunadash_toml_dep)

lunadash_desktop_preferences = static_library('lunadash-desktop-preferences',
    'desktop/DesktopPreferenceStore.cpp',
    include_directories: src_include,
    dependencies: lunadash_config_file_dep,
)
lunadash_desktop_preferences_dep = declare_dependency(link_with: lunadash_desktop_preferences,
    include_directories: src_include, dependencies: lunadash_config_file_dep)

lunadash_appearance_presets = static_library('lunadash-appearance-presets',
    'appearance/AppearancePresets.cpp',
    include_directories: src_include,
    dependencies: [lunadash_desktop_preferences_dep, nlohmann_json_dep],
)
lunadash_appearance_presets_dep = declare_dependency(link_with: lunadash_appearance_presets,
    include_directories: src_include,
    dependencies: [lunadash_desktop_preferences_dep, nlohmann_json_dep])

lunadash_appearance_palette = static_library('lunadash-appearance-palette',
    'appearance/AppearancePalette.cpp',
    include_directories: src_include,
    dependencies: nlohmann_json_dep,
)
lunadash_appearance_palette_dep = declare_dependency(link_with: lunadash_appearance_palette,
    include_directories: src_include, dependencies: nlohmann_json_dep)

lunadash_configuration = static_library('lunadash-configuration',
    'desktop/DesktopPreferences.cpp',
    include_directories: src_include,
    dependencies: [
        gio_dep, lunadash_desktop_preferences_dep, lunadash_appearance_presets_dep,
        lunadash_appearance_palette_dep,
    ],
)
lunadash_configuration_dep = declare_dependency(link_with: lunadash_configuration,
    include_directories: src_include,
    dependencies: [
        gio_dep, lunadash_desktop_preferences_dep, lunadash_appearance_presets_dep,
        lunadash_appearance_palette_dep,
    ])

lunadash_session_config = static_library('lunadash-session-config',
    'session/SessionConfig.cpp',
    include_directories: src_include,
    dependencies: [lunadash_config_file_dep, lunadash_file_io_dep],
)
lunadash_session_config_dep = declare_dependency(link_with: lunadash_session_config,
    include_directories: src_include, dependencies: lunadash_config_file_dep)
