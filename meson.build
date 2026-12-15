project(
    'lunadash',
    'c',
    'cpp',
    version: '1.0.2a',
    license: 'GPL-3.0-only',
    meson_version: '>=1.1.0',
    default_options: [
        'c_std=c11',
        'cpp_std=c++20',
        'warning_level=0',
    ],
)

# ==============================================================================
# LunaDash
#
#   meson setup build                     configure (pinned subprojects download here)
#   meson compile -C build                build everything
#   meson compile -C build lunadash-compositor
#   meson install -C build                install (DESTDIR=... for a staged install)
#   meson configure build                 list and change options
#
# Options are in meson.options. Sanitizers: -Db_sanitize=address,undefined.
# Without network access, run scripts/fetch-subprojects.sh first (GitHub, then mirrors).
# ==============================================================================

fs = import('fs')
cpp = meson.get_compiler('cpp')

session = get_option('session')
shell_mode = get_option('shell')
prefix = get_option('prefix')
bindir = get_option('bindir')
libexecdir = get_option('libexecdir')
datadir = get_option('datadir')
sysconfdir = get_option('sysconfdir')
# systemd looks for user units only under lib/, whatever the libdir.
systemd_user_unit_dir = prefix / 'lib/systemd/user'

# ----- Version ----------------------------------------------------------------
# A source package records the commit it was made from in .lunadash-revision.
if fs.is_file('.lunadash-revision')
    git_commit = fs.read('.lunadash-revision').strip()
else
    git = run_command('git', '-C', meson.project_source_root(), 'rev-parse', '--verify', 'HEAD',
        check: false)
    git_commit = git.returncode() == 0 ? git.stdout().strip() : 'unknown'
endif
add_project_arguments(
    '-DLUDASH_VERSION="@0@"'.format(meson.project_version()),
    '-DLUDASH_GIT_COMMIT="@0@"'.format(git_commit),
    language: ['c', 'cpp'],
)

# ----- Dependencies -----------------------------------------------------------
# Third-party libraries come from the system, falling back to the wraps in subprojects/.
nlohmann_json_dep = dependency('nlohmann_json', version: '>=3.11', fallback: 'nlohmann_json')
# Used header-only (and without exceptions): needed to build LunaDash, not to run it. Only
# the headers are taken, not a distribution's compiled library and its flags.
tomlplusplus_dep = dependency('tomlplusplus', version: '>=3.4', fallback: 'tomlplusplus')
tomlplusplus_dep = tomlplusplus_dep.partial_dependency(includes: true)
gio_dep = dependency('gio-2.0')
gdk_pixbuf_dep = dependency('gdk-pixbuf-2.0')
xkbcommon_dep = dependency('xkbcommon')
libdrm_dep = dependency('libdrm')
# Shipped separately by some distributions: keyboard-layout discovery is used when present.
xkbregistry_dep = dependency('xkbregistry', required: false)

# KrakenWX, the display-server library LunaDash runs on, at the revision in
# subprojects/krakenwx.wrap. Static and position-independent; only the chosen session's
# half is built.
krakenwx_options = [
    'wayland=@0@'.format(session == 'wayland'),
    'x11=@0@'.format(session == 'x11'),
]
krakenwx_common_dep = dependency('krakenwx-common', fallback: 'krakenwx',
    default_options: krakenwx_options)
krakenwx_session_dep = dependency('krakenwx-' + session, fallback: 'krakenwx',
    default_options: krakenwx_options)

# ----- Shell ------------------------------------------------------------------
# The session shell is the external LunaDash-Shell repository: Slint files run by SlintLu
# (shell.slint). A build-tree compositor runs the bundled shell from its source.
shell_source_dir = ''
if shell_mode == 'bundled'
    shell_source_dir = subproject('lunadash-shell').get_variable('shell_source_dir')
    if get_option('slintlu')
        subproject('slintlu')
    endif
elif get_option('slintlu')
    warning('-Dslintlu=true only applies with -Dshell=bundled; SlintLu is not built.')
endif

# ----- Sources ----------------------------------------------------------------
subdir('src')

# ----- Programs ---------------------------------------------------------------
# Defined here so the build tree holds every program and helper script side by side, as
# the install's bindir does: a compositor run from the build tree finds them there.
if session == 'wayland'
    executable(
        'lunadash-compositor',
        'src/compositor/Main.cpp',
        'src/compositor/session/CompositorCommandLine.cpp',
        dependencies: ludash_wayland_dep,
        install: true,
    )
    install_symlink('ludash-compositor', pointing_to: 'lunadash-compositor',
        install_dir: bindir)
endif

executable(
    'lunadashctl',
    'src/ctl/Main.cpp',
    'src/ctl/command/ControlClient.cpp',
    'src/ctl/command/DebugCommand.cpp',
    include_directories: src_include,
    dependencies: nlohmann_json_dep,
    install: true,
)
install_symlink('ludashctl', pointing_to: 'lunadashctl', install_dir: bindir)

executable(
    'xdg-desktop-portal-lunadash',
    'src/service/portal/Main.cpp',
    'src/service/portal/Portal.cpp',
    'src/service/portal/SettingsPortal.cpp',
    dependencies: [ludash_desktop_preferences_dep, ludash_appearance_palette_dep, gio_dep],
    install: true,
    install_dir: libexecdir,
)

# Helpers the compositor starts from its own directory.
foreach helper : ['lunadash-update', 'lunadash-clipboard-history']
    configure_file(input: 'scripts' / helper, output: helper, copy: true)
endforeach

subdir('scripts')
subdir('data')

summary({
    'Session': session,
    'Shell': shell_mode,
    'SlintLu (cargo)': shell_mode == 'bundled' and get_option('slintlu'),
    'xkbregistry': xkbregistry_dep.found(),
    'Commit': git_commit,
}, section: 'LunaDash')
