paths = configuration_data({
    'BINDIR': prefix / bindir,
    'LIBEXECDIR': prefix / libexecdir,
})

# ----- Session ----------------------------------------------------------------
configure_file(input: 'lunadash.desktop.in', output: 'lunadash.desktop',
    configuration: paths, install_dir: datadir / 'wayland-sessions')
# Started by the compositor like hyprland-session.target: it binds
# graphical-session.target, which the portals and other services require.
install_data('session/lunadash-session.target', install_dir: systemd_user_unit_dir)
install_data('session/launch-capabilities.json', install_dir: datadir / 'lunadash/session')
# ananicy-cpp reads its rules only from /etc/ananicy.d; see the file for why the session
# needs them. Without ananicy-cpp the file is inert.
install_data('session/lunadash-session.rules', install_dir: sysconfdir / 'ananicy.d')
if shell_mode == 'none'
    install_data('session/no-shell-config.toml', rename: 'config.toml',
        install_dir: sysconfdir / 'xdg/LunaDash')
endif

# ----- Portal -----------------------------------------------------------------
configure_file(input: 'portal/org.freedesktop.impl.portal.desktop.lunadash.service.in',
    output: 'org.freedesktop.impl.portal.desktop.lunadash.service',
    configuration: paths, install_dir: datadir / 'dbus-1/services')
configure_file(input: 'portal/xdg-desktop-portal-lunadash.service.in',
    output: 'xdg-desktop-portal-lunadash.service',
    configuration: paths, install_dir: systemd_user_unit_dir)
install_data('portal/lunadash.portal', install_dir: datadir / 'xdg-desktop-portal/portals')
install_data('portal/lunadash-portals.conf', install_dir: datadir / 'xdg-desktop-portal')
# Screen sharing picks its source through the LunaDash shell.
install_data('portal/xdg-desktop-portal-wlr/LunaDash',
    install_dir: sysconfdir / 'xdg/xdg-desktop-portal-wlr')

# ----- Assets -----------------------------------------------------------------
install_subdir('assets', install_dir: datadir / 'lunadash/data')
install_data('assets/lunadash.png', install_dir: datadir / 'icons/hicolor/512x512/apps')
install_subdir('wallpapers', install_dir: datadir / 'lunadash')
