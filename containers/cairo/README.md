# Cairo reference container

`litehtml_container_cairo` is a reference implementation of part of the
`litehtml::document_container` interface using Cairo. It draws backgrounds,
gradients, borders, images, list markers, checkboxes and radios, composites the
layers created by the CSS `opacity` property, and applies CSS `mask`/`mask-*`
masks, but it does not draw or measure text. The `container_cairo` class is
abstract: an application must provide font and text callbacks as well as the
remaining host-specific callbacks.

For Pango-based font measurement and text drawing, use the
[`container_cairo_pango`](../cairo_pango/container_cairo_pango.h) extension
from the `litehtml_container_pango` target. It inherits from
`container_cairo` but still requires application-specific callbacks.

## Dependencies

- C99 and C++17 compilers and CMake 3.20 or newer.
- pkg-config and the Cairo development files (`cairo`).
- litehtml, built from the same source tree.
- [nanosvg](https://github.com/memononen/nanosvg), bundled under
  [`nanosvg/`](nanosvg/) for inline SVG rendering (zlib license).
- For the Pango extension: the Pango and PangoCairo development files
  (`pango` and `pangocairo`).

## Building

From the root of the litehtml source tree:

```sh
cmake -S . -B build-cairo -DLITEHTML_BUILD_CONTAINER_CAIRO=ON
cmake --build build-cairo --target litehtml_container_cairo
```

For the Pango extension, enable its option instead; it also enables the Cairo
container:

```sh
cmake -S . -B build-pango -DLITEHTML_BUILD_CONTAINER_PANGO=ON
cmake --build build-pango --target litehtml_container_pango
```

To use the target from an application that includes litehtml as a CMake
subdirectory, enable the option before adding litehtml and link the application
target:

```cmake
set(LITEHTML_BUILD_CONTAINER_CAIRO ON CACHE BOOL "Build the Cairo container")
add_subdirectory(path/to/litehtml)
target_link_libraries(myapp PRIVATE litehtml_container_cairo)
```

Replace `myapp` and the path with your application's target and litehtml source
path. If the option is already cached as `OFF`, reconfigure with
`-DLITEHTML_BUILD_CONTAINER_CAIRO=ON`. For Pango, enable
`LITEHTML_BUILD_CONTAINER_PANGO` and link `litehtml_container_pango` instead.
The container targets propagate their include directories and linked
dependencies.

## Integration

Derive an application container and implement its host callbacks. This is an
excerpt, not a complete class:

```cpp
#include "container_cairo.h"

class app_container : public container_cairo
{
public:
    litehtml::uint_ptr load_image(const std::string& src,
                                 const std::string& baseurl,
                                 bool redraw_on_ready) override;
    cairo_surface_t* get_image(litehtml::uint_ptr image_id) override;
    double get_screen_dpi() const override;
    int get_screen_width() const override;
    int get_screen_height() const override;

    // Implement the remaining document_container callbacks.
};
```

The remaining callbacks include font creation, measurement and drawing;
image loading; viewport dimensions; CSS imports; and application events.
See the [`document_container` interface](../../include/litehtml/document_container.h)
for the full list. To use Pango for the font callbacks, include
`container_cairo_pango.h` and derive from `container_cairo_pango` instead.

The default `transform_text` implements CSS `text-transform` with ASCII-only
case mapping. For Unicode text, override it and call
`container_cairo::apply_text_transform(text, tt, mapper)` with a class derived
from `container_cairo::text_case_mapper` (for example, one based on GLib's
`g_utf8_strup`/`g_utf8_strdown`, as `support/gtkmm4` does).

`load_image` resolves the source/base URL and returns a stable, container-owned
ID even if the image is pending or unavailable. Repeated resolved URLs reuse
the same ID. `get_image(image_id)` must return a referenced Cairo image surface,
or `nullptr` if the image is unavailable. The container destroys the returned reference after use;
retain a separate reference if your application caches the surface. The default
`make_url` ignores the base path and copies the URL unchanged; override it if
your application needs relative URL resolution.
Resolution belongs in `load_image`, not sizing/drawing. The supplied
[`cairo_images_cache`](cairo_images_cache.h) reserves stable IDs and supports
ID-based lookup and completion, including null pending/failed resources. When an
image requested with `redraw_on_ready=false` completes, invalidate the document
layout cache with `document::invalidate_layout_cache()` before rendering, so the
decoded dimensions replace the zeros or placeholders of the previous render; see
[Images](../../doc/using.md#images).

Once the host container is complete, create and lay out a document, then pass
a valid Cairo context as the drawing handle:

```cpp
void draw_html(container_cairo& container, cairo_t* cr)
{
    auto doc = litehtml::document::createFromString(
        "<html><body>Hello</body></html>", &container);
    doc->render(800);
    doc->draw(reinterpret_cast<litehtml::uint_ptr>(cr), 0, 0, nullptr);
}
```

The container must outlive the document, and the Cairo context must remain
valid during drawing. Supply clipping on the Cairo context when needed; the
document's optional clip argument is used to select elements to draw.

## SVG images

The container implements `svg_load`, `svg_size` and `svg_draw` for inline `<svg>`
elements. The element's source markup is parsed with the bundled nanosvg
(`nsvgParse`) and rasterized into a Cairo image surface on each draw, scaled to the
element box. `svg_size` reports the size nanosvg derives from the root `width`/`height`
and `viewBox` attributes.

`svg_draw` honours the SVG `viewBox` and `preserveAspectRatio` attributes, including
`none`, `meet`, `slice` and the `xMin`/`xMid`/`xMax` + `YMin`/`YMid`/`YMax` alignment
values. Without a `viewBox`, the user coordinate system stays 1:1 in CSS pixels, matching
SVG viewport semantics. Content is clipped to the element box. Rasterization follows the
Cairo device scale and the raster origin is snapped to the device pixel grid, so SVG
icons stay sharp on fractional HiDPI displays.

The container resolves SVG `currentColor` from the `current_color` argument passed to
`svg_draw`; the computed `fill` argument reaches the container with `currentColor` already
resolved to a color. The initial parse uses black (the CSS initial value); when the computed color
changes, such as on `:hover` or a theme switch, the source is re-parsed and the same SVG id
is updated. Alpha in the computed color is not represented by nanosvg's color parser.

The implementation lives in [`svg.cpp`](svg.cpp); [`svg.h`](svg.h) declares the cached
`container_cairo_svg_image` entry and keeps nanosvg out of the other container sources.
[`svg.h`](svg.h) also declares `rasterize_svg_image()`, which parses an SVG image source
and rasterizes it at its intrinsic size into a new Cairo image surface. Host containers
can use it to implement `<img>` loading for `image/svg+xml` sources (the render2png test
container uses it for SVG data URLs).

Limitations: the document container callbacks cover only inline `<svg>` elements (the base
container does not implement `<img src="image.svg">` loading by itself); external
resources referenced by the SVG, filters, animation and scripting are not implemented by
nanosvg. Parsed images live for the lifetime of the container.

## CSS transforms and clipping

The container implements `push_transform`/`pop_transform` by composing the matrix into the Cairo
CTM and by remembering the CTM that was active before every push. `apply_clip` builds each
clipping region under the CTM that region's `transform_depth()` refers to, so a transformed
descendant is clipped by an ancestor's `overflow:hidden` box instead of by a transformed copy of
that box, while the `overflow:hidden` clip of a transformed element follows that element. Pure
`translate*` transforms are applied by litehtml to the element position after layout and do not
use these hooks.

## Opacity

The container implements `push_opacity`/`pop_opacity` with
`cairo_push_group()` and `cairo_pop_group_to_source()` +
`cairo_paint_with_alpha()`. An element whose computed `opacity` is less than 1
is drawn into its own group, so its background, borders, images, text and
descendants are composited as one layer. Nested layers multiply. The group is
created with the extent of the Cairo clip that is active when the layer starts,
so no extra bounding rectangle is required from the caller.

For a fuller host implementation, see the
[Cairo/Pango render-to-PNG container](../render2png/render2png.cpp) and the
[litehtml integration guide](../../doc/using.md).

## CSS masking

The container implements `push_mask`/`pop_mask`. An element with a non-`none`
`mask-image` is drawn into a group, each mask layer is rendered into an
offscreen surface using the same image/gradient and repeat code as backgrounds,
and the layers are converted to alpha masks (`mask-mode: alpha`, `luminance`,
or `match-source`) and combined with `mask-composite` (`add`, `subtract`,
`intersect`, `exclude`). The element group is then painted through the combined
mask with `cairo_mask_surface()`. `mask-clip: no-clip` is honoured, and the
group uses the extent of the active Cairo clip, like opacity layers. Mask layer
boxes are converted to coordinates relative to that clip extent before they are
painted into the mask surface, so masks stay aligned when an incremental
repaint sets a clip with a non-zero origin.
