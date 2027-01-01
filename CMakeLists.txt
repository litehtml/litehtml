cmake_minimum_required(VERSION 3.20)

project(litehtml LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(LITEHTML_BUILD_TESTING "enable testing for litehtml" OFF)
option(LITEHTML_ENABLE_LINT "enable linting for litehtml" ON)
option(LITEHTML_BUILD_UNIT_TESTS "build the local unit tests" OFF)
option(LITEHTML_ENABLE_PERF "instrument the render path with the litehtml::perf counters" OFF)
option(LITEHTML_BUILD_RENDER_BENCHMARK "build the document::render benchmark (requires pango, gdk-pixbuf-2.0)" OFF)
option(LITEHTML_BUILD_CONTAINER_CAIRO "build litehtml_container_cairo library (requires cairo)" OFF)
option(LITEHTML_BUILD_CONTAINER_PANGO "build litehtml_container_pango library (requires pango, pangocairo)" OFF)
option(LITEHTML_BUILD_RENDER2PNG "build litehtml_render2png library (requires gtk4, gdk-pixbuf-2.0, fontconfig)" OFF)
option(LITEHTML_BUILD_DRAW_BUFFER "build litehtml_draw_buffer library (requires cairo)" OFF)
option(LITEHTML_BUILD_WEBPAGE "build litehtml_webpage library (requires libcurl)" OFF)
option(LITEHTML_BUILD_GTKMM4 "build litehtml_gtkmm4 library (requires gtkmm-4.0)" OFF)

# Enable libraries required by the selected ones
if(LITEHTML_BUILD_UNIT_TESTS)
	set(LITEHTML_BUILD_WEBPAGE ON)
endif()
if(LITEHTML_BUILD_GTKMM4)
	set(LITEHTML_BUILD_WEBPAGE ON)
	set(LITEHTML_BUILD_DRAW_BUFFER ON)
endif()
if(LITEHTML_BUILD_WEBPAGE OR LITEHTML_BUILD_RENDER2PNG)
	set(LITEHTML_BUILD_CONTAINER_PANGO ON)
endif()
if(LITEHTML_BUILD_CONTAINER_PANGO)
	set(LITEHTML_BUILD_CONTAINER_CAIRO ON)
endif()
if(LITEHTML_BUILD_RENDER_BENCHMARK)
	# The benchmark drives the Pango container to reproduce the browser's text metrics and needs the
	# phase counters to report where the render time goes.
	set(LITEHTML_BUILD_CONTAINER_PANGO ON)
	set(LITEHTML_ENABLE_PERF ON)
endif()

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if (NOT LITEHTML_BUILD_TESTING)
# Soname
# MAJOR is incremented when symbols are removed or changed in an incompatible way
# MINOR is incremented when new symbols are added
set(PROJECT_MAJOR 0)
set(PROJECT_MINOR 0)

option(EXTERNAL_GUMBO "Link against external gumbo instead of shipping a bundled copy" OFF)

if(NOT EXTERNAL_GUMBO)
	add_subdirectory(src/gumbo)
endif()

set(SOURCE_LITEHTML
	src/codepoint.cpp
	src/css_length.cpp
	src/css_grid.cpp
	src/grid_placement.cpp
	src/grid_sizing.cpp
	src/css_selector.cpp
	src/css_tokenizer.cpp
	src/css_parser.cpp
	src/document.cpp
	src/document_container.cpp
	src/control_text_layout.cpp
	src/el_anchor.cpp
	src/el_base.cpp
	src/el_before_after.cpp
	src/el_body.cpp
	src/el_break.cpp
	src/el_button.cpp
	src/el_canvas.cpp
	src/el_cdata.cpp
	src/el_comment.cpp
	src/el_details.cpp
	src/el_div.cpp
	src/element.cpp
	src/el_font.cpp
	src/el_image.cpp
	src/el_input.cpp
	src/el_label.cpp
	src/el_link.cpp
	src/el_form.cpp
	src/el_iframe.cpp
	src/el_optgroup.cpp
	src/el_option.cpp
	src/el_para.cpp
	src/el_script.cpp
	src/el_select.cpp
	src/el_space.cpp
	src/el_style.cpp
	src/el_summary.cpp
	src/el_svg.cpp
	src/el_table.cpp
	src/el_td.cpp
	src/el_text.cpp
	src/el_textarea.cpp
	src/el_title.cpp
	src/el_tr.cpp
	src/encodings.cpp
	src/html.cpp
	src/html_tag.cpp
	src/html_microsyntaxes.cpp
	src/iterators.cpp
	src/media_query.cpp
	src/style.cpp
	src/stylesheet.cpp
	src/table.cpp
	src/url.cpp
	src/url_path.cpp
	src/utf8_strings.cpp
	src/web_color.cpp
	src/svg_paint.cpp
	src/num_cvt.cpp
	src/strtod.cpp
	src/string_id.cpp
	src/css_properties.cpp
	src/line_box.cpp
	src/css_borders.cpp
	src/render_item.cpp
	src/render_block_context.cpp
	src/render_block.cpp
	src/render_multicol.cpp
	src/render_inline_context.cpp
	src/render_table.cpp
	src/render_flex.cpp
	src/render_grid.cpp
	src/render_image.cpp
	src/formatting_context.cpp
	src/flex_item.cpp
	src/flex_line.cpp
	src/background.cpp
	src/gradient.cpp
	src/mask.cpp
	src/render_text.cpp
)

set(HEADER_LITEHTML
	include/litehtml.h
	include/litehtml/background.h
	include/litehtml/borders.h
	include/litehtml/box_shadow.h
	include/litehtml/transform.h
	include/litehtml/clipping.h
	include/litehtml/codepoint.h
	include/litehtml/css_length.h
	include/litehtml/css_grid.h
	include/litehtml/css_margins.h
	include/litehtml/css_offsets.h
	include/litehtml/css_position.h
	include/litehtml/css_quotes.h
	include/litehtml/css_scrollbar.h
	include/litehtml/css_selector.h
	include/litehtml/css_parser.h
	include/litehtml/css_tokenizer.h
	include/litehtml/document.h
	include/litehtml/document_container.h
	include/litehtml/controls.h
	include/litehtml/el_anchor.h
	include/litehtml/el_base.h
	include/litehtml/el_before_after.h
	include/litehtml/el_body.h
	include/litehtml/el_break.h
	include/litehtml/el_button.h
	include/litehtml/el_canvas.h
	include/litehtml/el_cdata.h
	include/litehtml/el_comment.h
	include/litehtml/el_details.h
	include/litehtml/el_div.h
	include/litehtml/el_font.h
	include/litehtml/el_image.h
	include/litehtml/el_form.h
	include/litehtml/el_iframe.h
	include/litehtml/el_input.h
	include/litehtml/el_label.h
	include/litehtml/el_link.h
	include/litehtml/el_optgroup.h
	include/litehtml/el_option.h
	include/litehtml/el_para.h
	include/litehtml/el_script.h
	include/litehtml/el_select.h
	include/litehtml/el_space.h
	include/litehtml/el_style.h
	include/litehtml/el_summary.h
	include/litehtml/el_svg.h
	include/litehtml/el_table.h
	include/litehtml/el_td.h
	include/litehtml/el_text.h
	include/litehtml/el_textarea.h
	include/litehtml/el_title.h
	include/litehtml/el_tr.h
	include/litehtml/element.h
	include/litehtml/encodings.h
	include/litehtml/html.h
	include/litehtml/html_tag.h
	include/litehtml/html_microsyntaxes.h
	include/litehtml/iterators.h
	include/litehtml/media_query.h
	include/litehtml/os_types.h
	include/litehtml/style.h
	include/litehtml/svg_paint.h
	include/litehtml/stylesheet.h
	include/litehtml/table.h
	include/litehtml/types.h
	include/litehtml/pixel_type.h
	include/litehtml/url.h
	include/litehtml/url_path.h
	include/litehtml/utf8_strings.h
	include/litehtml/web_color.h
	include/litehtml/num_cvt.h
	include/litehtml/css_properties.h
	include/litehtml/line_box.h
	include/litehtml/render_item.h
	include/litehtml/render_flex.h
	include/litehtml/render_grid.h
	include/litehtml/render_control.h
	include/litehtml/render_image.h
	include/litehtml/render_inline.h
	include/litehtml/render_table.h
	include/litehtml/render_inline_context.h
	include/litehtml/render_block_context.h
	include/litehtml/render_block.h
	include/litehtml/render_multicol.h
	include/litehtml/master_css.h
	include/litehtml/string_id.h
	include/litehtml/formatting_context.h
	include/litehtml/flex_item.h
	include/litehtml/flex_line.h
	include/litehtml/gradient.h
	include/litehtml/mask.h
	include/litehtml/font_description.h
	include/litehtml/scroll_view.h
	include/litehtml/css_values.h
	include/litehtml/render_text.h
)

find_program(CLANG_TIDY_EXE NAMES "clang-tidy")

if(CLANG_TIDY_EXE AND LITEHTML_ENABLE_LINT)
    set(CMAKE_CXX_CLANG_TIDY "${CLANG_TIDY_EXE};-warnings-as-errors=*")
else()
    message(WARNING "Clang-Tidy not found or linting disabled. Static analysis skipped.")
endif()

# Added before the clang-tidy and warning settings below so they don't apply to these targets
if(LITEHTML_BUILD_CONTAINER_CAIRO)
	add_subdirectory(containers/cairo)
endif()
if(LITEHTML_BUILD_CONTAINER_PANGO)
	add_subdirectory(containers/cairo_pango)
endif()
if(LITEHTML_BUILD_RENDER2PNG)
	add_subdirectory(containers/render2png)
endif()
if(LITEHTML_BUILD_DRAW_BUFFER)
	add_subdirectory(support/draw_buffer)
endif()
if(LITEHTML_BUILD_WEBPAGE)
	add_subdirectory(support/webpage)
endif()
if(LITEHTML_BUILD_GTKMM4)
	add_subdirectory(support/gtkmm4)
endif()

set(PROJECT_LIB_VERSION ${PROJECT_MAJOR}.${PROJECT_MINOR}.0)
set(PROJECT_SO_VERSION ${PROJECT_MAJOR})

if (MSVC)
	# warning level 4
	add_compile_options(/W4)
	add_compile_options(/permissive- /utf-8)
	add_compile_options($<$<COMPILE_LANGUAGE:CXX>:/EHsc>)
else()
	add_compile_options($<$<COMPILE_LANGUAGE:CXX>:-fexceptions>)
	# additional warnings
	add_compile_options(-Wall
	                    -Wextra
						-Wpedantic
						-Wfloat-conversion
						-Wnon-virtual-dtor
						-Wold-style-cast
						-Wredundant-move
						-Woverloaded-virtual
						-Wsign-promo
						-Wfloat-equal
						-Wcast-qual
						-Wzero-as-null-pointer-constant
						-Woverloaded-virtual
						-Wredundant-decls
						)
endif()

add_library(${PROJECT_NAME} ${HEADER_LITEHTML} ${SOURCE_LITEHTML})
set_target_properties(${PROJECT_NAME} PROPERTIES
	VERSION ${PROJECT_LIB_VERSION}
	SOVERSION ${PROJECT_SO_VERSION}
	)

set_target_properties(${PROJECT_NAME} PROPERTIES
	CXX_STANDARD 17
	C_STANDARD 99
	PUBLIC_HEADER "${HEADER_LITEHTML}"
)

# Export litehtml includes.
target_include_directories(${PROJECT_NAME} PUBLIC
	$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
	$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
	$<INSTALL_INTERFACE:include/${PROJECT_NAME}>)
target_include_directories(${PROJECT_NAME} PRIVATE include/${PROJECT_NAME})

# Gumbo
target_link_libraries(${PROJECT_NAME} PUBLIC gumbo)

if(LITEHTML_ENABLE_PERF)
	target_compile_definitions(${PROJECT_NAME} PRIVATE LITEHTML_ENABLE_PERF)
endif()

if(LITEHTML_BUILD_UNIT_TESTS)
	enable_testing()

	add_executable(litehtml-url-tests tests/url_resolve_test.cpp)
	target_link_libraries(litehtml-url-tests PRIVATE litehtml)
	add_test(NAME litehtml-url-tests COMMAND litehtml-url-tests)

	add_executable(litehtml-inner-tests tests/inner_test.cpp)
	target_include_directories(litehtml-inner-tests PRIVATE tests)
	target_link_libraries(litehtml-inner-tests PRIVATE litehtml)
	add_test(NAME litehtml-inner-tests COMMAND litehtml-inner-tests)

	add_executable(litehtml-grid-tests tests/css_grid_test.cpp)
	target_link_libraries(litehtml-grid-tests PRIVATE litehtml)
	add_test(NAME litehtml-grid-tests COMMAND litehtml-grid-tests)

	add_executable(litehtml-math-tests tests/css_math_test.cpp)
	target_link_libraries(litehtml-math-tests PRIVATE litehtml)
	add_test(NAME litehtml-math-tests COMMAND litehtml-math-tests)

	add_executable(litehtml-stacking-tests tests/stacking_context_test.cpp)
	target_include_directories(litehtml-stacking-tests PRIVATE tests)
	target_link_libraries(litehtml-stacking-tests PRIVATE litehtml)
	add_test(NAME litehtml-stacking-tests COMMAND litehtml-stacking-tests)

	add_executable(litehtml-reflow-tests tests/reflow_test.cpp)
	target_include_directories(litehtml-reflow-tests PRIVATE tests)
	target_link_libraries(litehtml-reflow-tests PRIVATE litehtml)
	add_test(NAME litehtml-reflow-tests COMMAND litehtml-reflow-tests)

	add_executable(litehtml-focus-tests tests/focus_test.cpp)
	target_include_directories(litehtml-focus-tests PRIVATE tests)
	target_link_libraries(litehtml-focus-tests PRIVATE litehtml)
	add_test(NAME litehtml-focus-tests COMMAND litehtml-focus-tests)

	add_executable(litehtml-controls-tests tests/controls_test.cpp)
	target_include_directories(litehtml-controls-tests PRIVATE tests)
	target_link_libraries(litehtml-controls-tests PRIVATE litehtml)
	add_test(NAME litehtml-controls-tests COMMAND litehtml-controls-tests)

	add_executable(litehtml-details-tests tests/details_test.cpp)
	target_include_directories(litehtml-details-tests PRIVATE tests)
	target_link_libraries(litehtml-details-tests PRIVATE litehtml)
	add_test(NAME litehtml-details-tests COMMAND litehtml-details-tests)

	add_executable(litehtml-svg-tests tests/svg_test.cpp)
	target_include_directories(litehtml-svg-tests PRIVATE tests)
	target_link_libraries(litehtml-svg-tests PRIVATE litehtml)
	add_test(NAME litehtml-svg-tests COMMAND litehtml-svg-tests)

	add_executable(litehtml-table-tests tests/table_layout_test.cpp)
	target_include_directories(litehtml-table-tests PRIVATE tests)
	target_link_libraries(litehtml-table-tests PRIVATE litehtml)
	add_test(NAME litehtml-table-tests COMMAND litehtml-table-tests)

	add_executable(litehtml-multicol-tests tests/multicol_layout_test.cpp)
	target_link_libraries(litehtml-multicol-tests PRIVATE litehtml)
	add_test(NAME litehtml-multicol-tests COMMAND litehtml-multicol-tests)

	add_executable(litehtml-inline-tests tests/inline_layout_test.cpp)
	target_include_directories(litehtml-inline-tests PRIVATE tests)
	target_link_libraries(litehtml-inline-tests PRIVATE litehtml)
	add_test(NAME litehtml-inline-tests COMMAND litehtml-inline-tests)

	add_executable(litehtml-cache-tests tests/render_cache_test.cpp)
	target_include_directories(litehtml-cache-tests PRIVATE tests)
	target_link_libraries(litehtml-cache-tests PRIVATE litehtml)
	add_test(NAME litehtml-cache-tests COMMAND litehtml-cache-tests)

	add_executable(litehtml-selection-tests tests/selection_test.cpp)
	target_include_directories(litehtml-selection-tests PRIVATE tests)
	target_link_libraries(litehtml-selection-tests PRIVATE litehtml)
	add_test(NAME litehtml-selection-tests COMMAND litehtml-selection-tests)

	add_executable(litehtml-pointer-events-tests tests/pointer_events_test.cpp)
	target_include_directories(litehtml-pointer-events-tests PRIVATE tests)
	target_link_libraries(litehtml-pointer-events-tests PRIVATE litehtml)
	add_test(NAME litehtml-pointer-events-tests COMMAND litehtml-pointer-events-tests)

	add_executable(litehtml-style-match-tests tests/style_match_test.cpp)
	target_include_directories(litehtml-style-match-tests PRIVATE tests)
	target_link_libraries(litehtml-style-match-tests PRIVATE litehtml)
	add_test(NAME litehtml-style-match-tests COMMAND litehtml-style-match-tests)

	add_executable(litehtml-tooltip-tests tests/tooltip_test.cpp)
	target_include_directories(litehtml-tooltip-tests PRIVATE tests)
	target_link_libraries(litehtml-tooltip-tests PRIVATE litehtml)
	add_test(NAME litehtml-tooltip-tests COMMAND litehtml-tooltip-tests)

	add_executable(litehtml-scrollbar-tests tests/scrollbar_test.cpp)
	target_include_directories(litehtml-scrollbar-tests PRIVATE tests)
	target_link_libraries(litehtml-scrollbar-tests PRIVATE litehtml)
	add_test(NAME litehtml-scrollbar-tests COMMAND litehtml-scrollbar-tests)

	add_executable(litehtml-webpage-tests tests/web_page_keyboard_test.cpp)
	target_include_directories(litehtml-webpage-tests PRIVATE tests)
	target_link_libraries(litehtml-webpage-tests PRIVATE litehtml_webpage)
	add_test(NAME litehtml-webpage-tests COMMAND litehtml-webpage-tests)
	set_tests_properties(litehtml-webpage-tests PROPERTIES TIMEOUT 300)
endif()

if(LITEHTML_BUILD_RENDER_BENCHMARK)
	# The container subdirectories find PkgConfig in their own scope, so the module is not available here.
	find_package(PkgConfig QUIET)
	if(PKG_CONFIG_FOUND)
		pkg_check_modules(LITEHTML_BENCH_DEPS QUIET gdk-pixbuf-2.0)
	endif()
	if(LITEHTML_BENCH_DEPS_FOUND)
		add_executable(litehtml-render-benchmark tests/render_benchmark.cpp)
		target_include_directories(litehtml-render-benchmark PRIVATE ${LITEHTML_BENCH_DEPS_INCLUDE_DIRS})
		target_link_directories(litehtml-render-benchmark PRIVATE ${LITEHTML_BENCH_DEPS_LIBRARY_DIRS})
		target_link_libraries(litehtml-render-benchmark PRIVATE litehtml_container_pango ${LITEHTML_BENCH_DEPS_LIBRARIES})
	else()
		message(WARNING "gdk-pixbuf-2.0 not found, litehtml-render-benchmark is not built")
	endif()
endif()

# install and export
install(TARGETS ${PROJECT_NAME}
	EXPORT litehtmlTargets
	RUNTIME DESTINATION bin COMPONENT libraries
	ARCHIVE DESTINATION lib${LIB_SUFFIX} COMPONENT libraries
	LIBRARY DESTINATION lib${LIB_SUFFIX} COMPONENT libraries
	PUBLIC_HEADER DESTINATION include/litehtml
)
install(FILES cmake/litehtmlConfig.cmake DESTINATION lib${LIB_SUFFIX}/cmake/litehtml)
install(EXPORT litehtmlTargets FILE litehtmlTargets.cmake DESTINATION lib${LIB_SUFFIX}/cmake/litehtml)

# Tests

else ()
	include(ExternalProject)
	ExternalProject_Add(
			litehtml-tests
			GIT_REPOSITORY      https://github.com/litehtml/litehtml-tests.git
			GIT_TAG             9597fc3a48bac4a0fa9bad1c39e4f1016636a10e
			SOURCE_DIR          "${CMAKE_BINARY_DIR}/litehtml-tests-src"
			BINARY_DIR          "${CMAKE_BINARY_DIR}/litehtml-tests-build"
			CMAKE_ARGS          -DLITEHTML_PATH=${CMAKE_CURRENT_SOURCE_DIR}
			INSTALL_COMMAND     ""
	)
endif()
