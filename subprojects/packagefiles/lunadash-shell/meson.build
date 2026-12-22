# Install rules for LunaDash-Shell, overlaid on its checkout by subprojects/lunadash-shell.wrap.
project('lunadash-shell', meson_version: '>=1.1.0')

# Read by LunaDash: a build-tree compositor runs the shell from here.
shell_source_dir = meson.current_source_dir()

# The shell's files are found at install time, so files added by a new shell revision need
# no change here.
meson.add_install_script(
    find_program('python3'),
    files('install-shell.py'),
    shell_source_dir,
    get_option('prefix') / get_option('datadir') / 'lunadash/shell',
)

# Lets GTK applications and Kitty follow the shell's colours; the shell runs it.
install_data('bin/lunadash-app-theme',
    install_dir: get_option('bindir'),
    install_mode: 'rwxr-xr-x',
)
