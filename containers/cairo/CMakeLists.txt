cmake_minimum_required(VERSION 3.20)

project(litehtml_container_cairo LANGUAGES C CXX)

find_package(PkgConfig REQUIRED)
pkg_check_modules(LITEHTML_CAIRO REQUIRED IMPORTED_TARGET GLOBAL cairo)

add_library(${PROJECT_NAME}
	container_cairo.cpp
	cairo_borders.cpp
	conic_gradient.cpp
	nanosvg_impl.c
	svg.cpp
	container_cairo.h
	cairo_borders.h
	cairo_images_cache.h
	conic_gradient.h
	svg.h
	nanosvg/nanosvg.h
	nanosvg/nanosvgrast.h
)

target_include_directories(${PROJECT_NAME} PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(${PROJECT_NAME} PUBLIC litehtml PkgConfig::LITEHTML_CAIRO)

set_target_properties(${PROJECT_NAME} PROPERTIES CXX_STANDARD 17)
