#ifndef LITEHTML_CAIRO_SVG_H
#define LITEHTML_CAIRO_SVG_H

#include <litehtml.h>
#include <cairo.h>
#include <optional>
#include <string>

struct NSVGimage;

// Parses an SVG image source and rasterizes it at its intrinsic dimensions into a new Cairo
// image surface. Used by containers that load image/svg+xml data URLs or files as <img> sources.
cairo_surface_t* rasterize_svg_image(const std::string& svg_code, double dpi = 96.0);

// Parsed inline SVG image and the state used to re-parse it when the computed CSS fill or the
// resolved currentColor changes.
struct container_cairo_svg_image
{
    ~container_cairo_svg_image();

    NSVGimage* image = nullptr;

    bool  has_view_box = false;
    float view_x       = 0;
    float view_y       = 0;
    float view_width   = 0;
    float view_height  = 0;

    // preserveAspectRatio as nanosvg interprets it. Its default is stretch, unlike the SVG default.
    int nanosvg_align_x    = 0;
    int nanosvg_align_y    = 0;
    int nanosvg_align_type = 0;

    // preserveAspectRatio per the SVG specification (default xMidYMid meet).
    int align_x    = 1;
    int align_y    = 1;
    int align_type = 1;

    // Original source and the state baked into the parsed image. The source is kept so the image can be
    // re-parsed when the computed fill or the resolved currentColor changes.
    std::string                        source;
    bool                               uses_current_color = false;
    litehtml::web_color                loaded_color       = litehtml::web_color::black;
    std::optional<litehtml::svg_paint> loaded_fill;
};

#endif // LITEHTML_CAIRO_SVG_H
