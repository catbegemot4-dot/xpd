project('xpd', 'c',
  version: '0.1.0',
  default_options: ['c_std=c11', 'warning_level=2'])

wlroots_dep   = dependency('wlroots', version: ['>=0.17'])
wayland_dep   = dependency('wayland-server')
xkb_dep       = dependency('xkbcommon')
pixman_dep    = dependency('pixman-1')
cairo_dep     = dependency('cairo')
gtk_dep       = dependency('gtk+-3.0')
lshell_dep    = dependency('gtk-layer-shell-0')

executable('xpd', 'src/xpd.c',
  dependencies: [wlroots_dep, wayland_dep, xkb_dep, pixman_dep, cairo_dep],
  install: true)

executable('xpd-panel', 'src/panel.c',
  dependencies: [gtk_dep, lshell_dep, wayland_dep],
  install: true)

install_data('src/xpd.desktop',
  install_dir: join_paths(get_option('datadir'), 'wayland-sessions'))
