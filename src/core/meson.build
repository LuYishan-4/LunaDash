# core: what every other domain may use. Depends on nothing above it.

lunadash_log = static_library('lunadash-log',
    'log/Log.cpp',
    'log/StallTrace.cpp',
    include_directories: src_include,
)
lunadash_log_dep = declare_dependency(link_with: lunadash_log, include_directories: src_include)

lunadash_file_io = static_library('lunadash-file-io',
    'filesystem/FileIo.cpp',
    'filesystem/TemporaryDirectory.cpp',
    'filesystem/XdgDirectories.cpp',
    include_directories: src_include,
)
lunadash_file_io_dep = declare_dependency(link_with: lunadash_file_io,
    include_directories: src_include)

lunadash_json = static_library('lunadash-json',
    'json/JsonAccess.cpp',
    include_directories: src_include,
    dependencies: nlohmann_json_dep,
)
lunadash_json_dep = declare_dependency(link_with: lunadash_json, include_directories: src_include,
    dependencies: nlohmann_json_dep)

lunadash_text = static_library('lunadash-text',
    'text/Pattern.cpp',
    'text/Sha256.cpp',
    'text/Text.cpp',
    'text/Url.cpp',
    include_directories: src_include,
)
lunadash_text_dep = declare_dependency(link_with: lunadash_text, include_directories: src_include)

# Image files: decoded for wallpaper colours and the splash, PNG written for icons.
lunadash_image_deps = [
    dependency('libpng'),
    dependency('libturbojpeg', version: '>=3.0'),
    dependency('libwebp'),
    cpp.find_library('gif', has_headers: 'gif_lib.h'),
]
lunadash_image = static_library('lunadash-image',
    'image/ImageFile.cpp',
    include_directories: src_include,
    dependencies: [lunadash_image_deps, lunadash_file_io_dep],
)
lunadash_image_dep = declare_dependency(link_with: lunadash_image, include_directories: src_include,
    dependencies: lunadash_image_deps)

# A D-Bus connection dispatched in the event loop.
lunadash_dbus = static_library('lunadash-dbus',
    'dbus/BusConnection.cpp',
    include_directories: src_include,
    dependencies: [krakenwx_common_dep, libsystemd_dep],
)
lunadash_dbus_dep = declare_dependency(link_with: lunadash_dbus, include_directories: src_include,
    dependencies: [krakenwx_common_dep, libsystemd_dep])

lunadash_executable_lookup = static_library('lunadash-executable-lookup',
    'process/ExecutableLookup.cpp',
    include_directories: src_include,
)
lunadash_executable_lookup_dep = declare_dependency(link_with: lunadash_executable_lookup,
    include_directories: src_include)

lunadash_process_runner = static_library('lunadash-process-runner',
    'process/ProcessRunner.cpp',
    include_directories: src_include,
    dependencies: [lunadash_executable_lookup_dep, krakenwx_common_dep],
)
lunadash_process_runner_dep = declare_dependency(link_with: lunadash_process_runner,
    include_directories: src_include,
    dependencies: [lunadash_executable_lookup_dep, krakenwx_common_dep])

# toml++ is used header-only, behind this module.
lunadash_toml = static_library('lunadash-toml',
    'toml/Toml.cpp',
    include_directories: src_include,
    dependencies: [nlohmann_json_dep, tomlplusplus_dep],
)
lunadash_toml_dep = declare_dependency(link_with: lunadash_toml, include_directories: src_include,
    dependencies: nlohmann_json_dep)
