# Builds SlintLu with cargo, overlaid on its checkout by subprojects/slintlu.wrap. LunaDash
# uses it only with -Dslintlu=true.
project('slintlu', meson_version: '>=1.1.0')

cargo = find_program('cargo')
# Slint requires Rust 1.92 or newer.
find_program('rustc', version: '>=1.92')

# Cargo tracks its own inputs: always ask it, it returns quickly when nothing changed.
slintlu = custom_target(
    'slintlu',
    output: 'slintlu',
    command: [
        find_program('python3'), files('build-slintlu.py'), cargo,
        meson.current_source_dir() / 'Cargo.toml', '@PRIVATE_DIR@', '@OUTPUT@',
    ],
    build_always_stale: true,
    build_by_default: true,
    console: true,
    install: true,
    install_dir: get_option('libexecdir') / 'lunadash',
)
