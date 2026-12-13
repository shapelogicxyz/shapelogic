# libsl_core: the puzzle model, file format, solvers and application layer.
# No UI, no stdout/stderr output, no global state: everything reaches it
# through its API (docs/ARCHITECTURE.md).
add_library(sl_core STATIC
  shapelogic/app/analysis.cpp
  shapelogic/app/background_job.cpp
  shapelogic/app/document.cpp
  shapelogic/app/document_commands.cpp
  shapelogic/app/document_play.cpp
  shapelogic/app/document_sliding.cpp
  shapelogic/app/document_stacking.cpp
  shapelogic/app/document_tilted.cpp
  shapelogic/app/explorers.cpp
  shapelogic/app/layer_geometry.cpp
  shapelogic/app/merge.cpp
  shapelogic/app/merge_apply.cpp
  shapelogic/app/merge_keys.cpp
  shapelogic/app/merge_unrecognized.cpp
  shapelogic/app/open_report.cpp
  shapelogic/app/placement_fit.cpp
  shapelogic/app/playback.cpp
  shapelogic/app/queries.cpp
  shapelogic/app/shape_tools.cpp
  shapelogic/app/solution_swaps.cpp
  shapelogic/app/solve_setup.cpp
  shapelogic/app/tilt_fit.cpp
  shapelogic/app/unsaved_changes.cpp
  shapelogic/base/assert.cpp
  shapelogic/base/base64.cpp
  shapelogic/base/compress.cpp
  shapelogic/base/error.cpp
  shapelogic/base/file_lock.cpp
  shapelogic/base/search_memory.cpp
  shapelogic/base/solve_state.cpp
  shapelogic/base/system.cpp
  shapelogic/base/thread_pool.cpp
  shapelogic/base/version.cpp
  shapelogic/grid/cairo_lattice.cpp
  shapelogic/grid/grid_type.cpp
  shapelogic/grid/symmetries_0.cpp
  shapelogic/grid/symmetries_1.cpp
  shapelogic/grid/symmetries_2.cpp
  shapelogic/grid/symmetries_derived.cpp
  shapelogic/grid/voxel.cpp
  shapelogic/grid/voxel_bricks.cpp
  shapelogic/grid/voxel_cairo.cpp
  shapelogic/grid/voxel_hex.cpp
  shapelogic/grid/voxel_prisms.cpp
  shapelogic/grid/voxel_rhombic.cpp
  shapelogic/grid/voxel_spheres.cpp
  shapelogic/grid/voxel_table.cpp
  shapelogic/grid/voxel_tetra_octa.cpp
  shapelogic/io/blockpack.cpp
  shapelogic/io/gzip_file.cpp
  shapelogic/io/paused_solve.cpp
  shapelogic/io/ps3d_file.cpp
  shapelogic/io/puzzle_file.cpp
  shapelogic/io/puzzle_file_problem.cpp
  shapelogic/io/puzzle_file_solution.cpp
  shapelogic/io/puzzle_file_tray.cpp
  shapelogic/io/puzzle_file_voxel.cpp
  shapelogic/io/scad_file.cpp
  shapelogic/io/xml_document.cpp
  shapelogic/io/xml_pull_parser.cpp
  shapelogic/io/xml_writer.cpp
  shapelogic/mesh/cell_geometry.cpp
  shapelogic/mesh/cell_sweep.cpp
  shapelogic/mesh/cube_mesh.cpp
  shapelogic/mesh/draw_mesh.cpp
  shapelogic/mesh/grid_geometry.cpp
  shapelogic/mesh/grid_geometry_0.cpp
  shapelogic/mesh/grid_geometry_1.cpp
  shapelogic/mesh/grid_geometry_3.cpp
  shapelogic/mesh/grid_geometry_4.cpp
  shapelogic/mesh/grid_geometry_7.cpp
  shapelogic/mesh/grid_geometry_8.cpp
  shapelogic/mesh/mink_mesh.cpp
  shapelogic/mesh/modifiers.cpp
  shapelogic/mesh/polyhedron.cpp
  shapelogic/mesh/sphere_mesh.cpp
  shapelogic/mesh/stl.cpp
  shapelogic/mesh/triangulate.cpp
  shapelogic/mesh/uniform_mesh.cpp
  shapelogic/mesh/vec3.cpp
  shapelogic/mesh/voxel_mesh.cpp
  shapelogic/model/assembly.cpp
  shapelogic/model/disassembly.cpp
  shapelogic/model/grid_convert.cpp
  shapelogic/model/problem.cpp
  shapelogic/model/puzzle.cpp
  shapelogic/model/puzzle_image.cpp
  shapelogic/model/sliding.cpp
  shapelogic/model/solution.cpp
  shapelogic/model/stacking.cpp
  shapelogic/model/tilted_tray.cpp
  shapelogic/solve/assembler.cpp
  shapelogic/solve/assembler_0.cpp
  shapelogic/solve/assembler_1.cpp
  shapelogic/solve/disasm_to_moves.cpp
  shapelogic/solve/disassembler.cpp
  shapelogic/solve/disassembler_node.cpp
  shapelogic/solve/dlx_matrix.cpp
  shapelogic/solve/grouping.cpp
  shapelogic/solve/matrix_build.cpp
  shapelogic/solve/movement_analysator.cpp
  shapelogic/solve/movement_cache.cpp
  shapelogic/solve/movement_cache_bricks.cpp
  shapelogic/solve/movement_cache_derived.cpp
  shapelogic/solve/movement_cache_prisms.cpp
  shapelogic/solve/movement_checks.cpp
  shapelogic/solve/node_hash.cpp
  shapelogic/solve/panex_search.cpp
  shapelogic/solve/placement_finder.cpp
  shapelogic/solve/rotation_moves.cpp
  shapelogic/solve/rotation_moves_classic.cpp
  shapelogic/solve/rotation_moves_crowell.cpp
  shapelogic/solve/rotation_rules.cpp
  shapelogic/solve/row_rotation_check.cpp
  shapelogic/solve/search_run.cpp
  shapelogic/solve/simd_exact_cover.cpp
  shapelogic/solve/simd_huang_cover.cpp
  shapelogic/solve/slide_board.cpp
  shapelogic/solve/slide_cells.cpp
  shapelogic/solve/slide_forecast.cpp
  shapelogic/solve/slide_offload.cpp
  shapelogic/solve/slide_saved.cpp
  shapelogic/solve/sliding_play.cpp
  shapelogic/solve/sliding_search.cpp
  shapelogic/solve/sliding_search_64.cpp
  shapelogic/solve/sliding_search_128.cpp
  shapelogic/solve/sliding_search_192.cpp
  shapelogic/solve/sliding_search_256.cpp
  shapelogic/solve/sliding_search_512.cpp
  shapelogic/solve/solve_progress.cpp
  shapelogic/solve/solve_session.cpp
  shapelogic/solve/solve_session_save.cpp
  shapelogic/solve/solve_session_sliding.cpp
  shapelogic/solve/solve_session_stacking.cpp
  shapelogic/solve/solver_type.cpp
  shapelogic/solve/stack_search.cpp
  shapelogic/solve/take_apart_pool.cpp)

# The list above is kept by hand; every source under shapelogic/ must be in
# it (cleanup item 8.6: a file left out is never built, tested or checked).
file(GLOB_RECURSE sl_core_found CONFIGURE_DEPENDS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR}
     shapelogic/*.cpp)
get_target_property(sl_core_listed sl_core SOURCES)
foreach(src IN LISTS sl_core_found)
  if(NOT src IN_LIST sl_core_listed)
    message(FATAL_ERROR "core/${src} is not in sl_core's source list (core/CMakeLists.txt)")
  endif()
endforeach()

target_include_directories(sl_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
# The version reaches only version.cpp: a new tag recompiles one file.
set_source_files_properties(shapelogic/base/version.cpp PROPERTIES
  COMPILE_DEFINITIONS SL_VERSION_STRING="${PROJECT_VERSION}")
target_compile_features(sl_core PUBLIC cxx_std_23)
target_link_libraries(sl_core PRIVATE ZLIB::ZLIB manifold::manifold libzstd_static)
if(APPLE)
  # the free disk as Finder counts it (base/system.cpp)
  target_link_libraries(sl_core PRIVATE "-framework CoreFoundation")
endif()
sl_set_warnings(sl_core)
