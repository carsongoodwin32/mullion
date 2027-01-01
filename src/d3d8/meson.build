# Adapted from DXVK e4fd172b, src/d3d8. See docs/licenses/dxvk.txt.
d3d8_res = wrc_generator.process('version.rc')

d3d8_src = [
  'd3d8_buffer.cpp',
  'd3d8_device.cpp',
  'd3d8_interface.cpp',
  'd3d8_main.cpp',
  'd3d8_options.cpp',
  'd3d8_shader.cpp',
  'd3d8_state_block.cpp',
  'd3d8_surface.cpp',
  'd3d8_swapchain.cpp',
  'd3d8_texture.cpp',
  'd3d8_volume.cpp'
]

d3d8_dll = shared_library('d3d8', d3d8_src, d3d8_res,
  name_prefix         : '',
  dependencies        : [d3d9_dep, util_dep],
  include_directories : [mullion_include_path],
  install             : true,
  install_dir         : windows_native_install_dir,
  vs_module_defs      : 'd3d8.def',
)

if wine_builtin_dll
  custom_target('postprocess_libd3d8',
    input : d3d8_dll,
    output: 'd3d8.dll.postproc',
    command : [winebuild, '--builtin', '@INPUT@'],
    build_by_default : true
  )
endif
