libwin_panthor_drm = static_library(
  'win_panthor_drm',
  files('win_panthor_drm.c'),
  include_directories : [
    include_directories('.'),
    include_directories('../../../include'),
  ],
  c_args : ['-D_CRT_SECURE_NO_WARNINGS'],
  gnu_symbol_visibility : 'hidden',
  build_by_default : false,
)

dep_win_panthor_drm = declare_dependency(
  include_directories : include_directories('.'),
  link_with : libwin_panthor_drm,
  compile_args : ['-DHAVE_LIBDRM', '-D_CRT_SECURE_NO_WARNINGS'],
)
