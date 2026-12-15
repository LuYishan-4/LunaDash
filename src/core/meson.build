# core: what every other domain may use. Depends on nothing above it.

ludash_log = static_library('ludash-log',
    'log/Log.cpp',
    'log/StallTrace.cpp',
    include_directories: src_include,
)
ludash_log_dep = declare_dependency(link_with: ludash_log, include_directories: src_include)

ludash_file_io = static_library('ludash-file-io',
    'filesystem/FileIo.cpp',
    'filesystem/TemporaryDirectory.cpp',
    include_directories: src_include,
)
ludash_file_io_dep = declare_dependency(link_with: ludash_file_io,
    include_directories: src_include)

ludash_json = static_library('ludash-json',
    'json/JsonAccess.cpp',
    include_directories: src_include,
    dependencies: nlohmann_json_dep,
)
ludash_json_dep = declare_dependency(link_with: ludash_json, include_directories: src_include,
    dependencies: nlohmann_json_dep)

ludash_text = static_library('ludash-text',
    'text/Pattern.cpp',
    'text/Text.cpp',
    'text/Url.cpp',
    include_directories: src_include,
    dependencies: gio_dep,
)
ludash_text_dep = declare_dependency(link_with: ludash_text, include_directories: src_include)

ludash_executable_lookup = static_library('ludash-executable-lookup',
    'process/ExecutableLookup.cpp',
    include_directories: src_include,
)
ludash_executable_lookup_dep = declare_dependency(link_with: ludash_executable_lookup,
    include_directories: src_include)

ludash_process_runner = static_library('ludash-process-runner',
    'process/ProcessRunner.cpp',
    include_directories: src_include,
    dependencies: [ludash_executable_lookup_dep, krakenwx_common_dep, gio_dep],
)
ludash_process_runner_dep = declare_dependency(link_with: ludash_process_runner,
    include_directories: src_include,
    dependencies: [ludash_executable_lookup_dep, krakenwx_common_dep])

# toml++ is used header-only, behind this module.
ludash_toml = static_library('ludash-toml',
    'toml/Toml.cpp',
    include_directories: src_include,
    dependencies: [nlohmann_json_dep, tomlplusplus_dep],
)
ludash_toml_dep = declare_dependency(link_with: ludash_toml, include_directories: src_include,
    dependencies: nlohmann_json_dep)
