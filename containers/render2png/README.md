# render2png

`litehtml_render2png` is a library for rendering an HTML file to a PNG or
`GdkPixbuf` using litehtml and the Cairo/Pango container. It also provides
image comparison helpers. It is not a command-line executable.

The renderer starts with a white background. Images are loaded from local files and
`data:` URLs; URLs in the HTML resolve against the HTML file's directory or the supplied
base path, while relative URLs inside an imported stylesheet resolve against that
stylesheet's path. It does not fetch network resources. Data URLs follow the WHATWG Data
URL processor, are cached by normalized URL, and decode in memory: `image/svg+xml`
payloads are rasterized at their intrinsic dimensions with the bundled nanosvg code
through the Cairo container's `rasterize_svg_image()` helper, and other image formats use
GdkPixbuf. Image loading reserves a stable ID per resolved path or normalized data URL and
decodes synchronously. Layout and painting retrieve the image by ID; failed images keep
their reserved ID and report zero dimensions.

## Dependencies

- C99 and C++17 compilers and CMake 3.20 or newer.
- pkg-config and development files for Cairo, Pango, PangoCairo, GTK3,
  GdkPixbuf and fontconfig (`cairo`, `pango`, `pangocairo`, `gtk-3.0`,
  `gdk-pixbuf-2.0` and `fontconfig`).
- litehtml and its Cairo/Pango container, built from the same source tree.
- Fonts available to Pango for the text being rendered.

## Building

From the root of the litehtml source tree:

```sh
cmake -S . -B build-render2png -DLITEHTML_BUILD_RENDER2PNG=ON
cmake --build build-render2png --target litehtml_render2png
```

Enabling `LITEHTML_BUILD_RENDER2PNG` also enables the Pango and Cairo
containers. To use the target from an application that includes litehtml as
a CMake subdirectory:

```cmake
set(LITEHTML_BUILD_RENDER2PNG ON CACHE BOOL "Build render2png")
add_subdirectory(path/to/litehtml)
target_link_libraries(myapp PRIVATE litehtml_render2png)
```

Replace `myapp` and the path with your application's target and litehtml source
path. If the option is already cached as `OFF`, reconfigure with
`-DLITEHTML_BUILD_RENDER2PNG=ON`. The target propagates its include directories
and linked dependencies.

## API

`html2png::converter` accepts a screen width, screen height, DPI, default font
name and Cairo font options. Their defaults are `800`, `600`, `96`, `nullptr`
and `nullptr`, respectively. A null font name selects `serif`; null font
options leave text drawing without custom options. The screen dimensions are
the initial viewport dimensions, not necessarily the output image dimensions.

Both `to_png` and `to_pixbuf` take a path to an HTML file:

```cpp
#include "render2png.h"

bool write_preview(const std::string& html_file, const std::string& png_file)
{
    html2png::converter converter;
    return converter.to_png(html_file, png_file);
}

GdkPixbuf* render_preview(const std::string& html_file)
{
    html2png::converter converter(800, 600, 96.0);
    return converter.to_pixbuf(html_file);
}
```

`to_png` returns `false` if no pixbuf is produced or the PNG cannot be saved.
`to_pixbuf` can return `nullptr`; the caller owns any returned pixbuf and must
release it with `g_object_unref`. The converter borrows a non-null font-name
pointer and font-options pointer: keep them valid while it is used.

The HTML input stream is not explicitly checked for read errors, so a missing
or unreadable input file is not guaranteed to make either method fail. Check
the input separately if that distinction matters. Configuration and
filesystem exceptions can also propagate.

### Image comparison

`html2png::pngcmp` accepts two file paths, two `GdkPixbuf` pointers, or a
pixbuf and a file path. Pixbuf pointers must be valid and non-null. It compares
dimensions and raw pixel-buffer bytes, not visual similarity:

| Result | Meaning |
| --- | --- |
| `png_diff_same` | Dimensions and pixel-buffer bytes match. |
| `png_diff_dimensions` | Width or height differs. |
| `png_diff_data` | Pixel-buffer byte lengths or contents differ. |
| `png_diff_error` | A file passed to the comparison could not be loaded. |

## `.cfg` sidecar files

For each HTML file, the converter looks for a sidecar by appending `.cfg` to
the complete HTML path. For example, `page.html` uses `page.html.cfg`. Both
`to_pixbuf` and `to_png` read this file. If it is missing or cannot be opened,
the option defaults are used.

Example `page.html.cfg`:

```text
bestfit: true
width: 640
height: 480
drawx: -10
drawy: -20
wheelx: 0
wheely: 40
wheelatx: 100
wheelaty: 100
mousex: 120
mousey: 80
mousedownx: 120
mousedowny: 80
mousedragx: 140
mousedragy: 120
mouseupx: 140
mouseupy: 120
```

Coordinates and dimensions are integers in CSS pixels; `scale` is a floating-point
device scale factor.

| Key | Default | Effect |
| --- | --- | --- |
| `bestfit` | `true` | Enables a second layout when the initial best-fit width, converted to an integer, is positive. |
| `width` | Rendered document width, or `1` if it does not compare greater than zero | Sets output image width in CSS pixels; also selects the second layout width when `bestfit` is enabled and the initial best-fit width converts to a positive integer. |
| `height` | Rendered document height, or `1` if it does not compare greater than zero | Sets output image height in CSS pixels. |
| `scale` | `1` | Device scale factor. The output surface is `width * scale` by `height * scale` physical pixels and the Cairo context is scaled by `scale`, emulating a HiDPI display. Non-positive values fall back to `1`. |
| `drawx` | `0` | Horizontal drawing offset; negative values shift the document left. |
| `drawy` | `0` | Vertical drawing offset; negative values shift the document up. |
| `wheelx` | `0` | Requested horizontal scroll increment for a scrollable element. |
| `wheely` | `0` | Requested vertical scroll increment for a scrollable element. |
| `wheelatx` | `0` | Horizontal viewport coordinate used to find the element to scroll. |
| `wheelaty` | `0` | Vertical viewport coordinate used to find the element to scroll. |
| `mousex` | not simulated | Horizontal viewport coordinate of the mouse pointer. Requires `mousey`. |
| `mousey` | not simulated | Vertical viewport coordinate of the mouse pointer. Requires `mousex`. |
| `mousedownx` | not simulated | Horizontal viewport coordinate of a left-button press delivered with `document::on_lbutton_down`. Requires `mousedowny`. |
| `mousedowny` | not simulated | Vertical viewport coordinate of the left-button press. Requires `mousedownx`. |
| `mousedragx` | not simulated | Horizontal viewport coordinate of the pointer after the press, delivered with `document::on_mouse_over` (dragging with the button held). Requires `mousedragy`. |
| `mousedragy` | not simulated | Vertical viewport coordinate of the drag move. Requires `mousedragx`. |
| `mouseupx` | not simulated | Horizontal viewport coordinate of the left-button release delivered with `document::on_lbutton_up`. Requires `mouseupy`. |
| `mouseupy` | not simulated | Vertical viewport coordinate of the left-button release. Requires `mouseupx`. |
| `focus` | not simulated | CSS selector of the first element to focus with `document::set_focus()` before drawing. |
| `focusvisible` | `true` | Passed as the `focus_visible` argument of `document::set_focus()`. Set to `false` to simulate mouse-origin focus. |
| `ensurevisible` | not simulated | CSS selector of the first element to reveal with `element::ensure_visible()` before drawing. |
| `keyscroll` | not simulated | Keyboard scroll command passed to `document::scroll()` before drawing: `up`, `down`, `left`, `right`, `page_up`, `page_down`, `home` or `end`. |
| `redrawx` | not simulated | Left edge of a damaged rectangle repainted after the full draw. Requires `redrawy`. |
| `redrawy` | not simulated | Top edge of the damaged rectangle repainted after the full draw. Requires `redrawx`. |
| `redraww` | output width minus `redrawx` | Width of the damaged rectangle repainted after the full draw. |
| `redrawh` | output height minus `redrawy` | Height of the damaged rectangle repainted after the full draw. |

The first layout uses the converter's screen width. Its best-fit width is
converted to an integer, truncating fractional pixels toward zero. If
`bestfit` is `true` and that integer is positive, the document is laid out
again using `width` if specified, or the converted best-fit width otherwise.
If `bestfit` is `false` or the converted best-fit width is not positive,
`width` changes the output image width but not the layout width.

The default output dimensions are the rendered document dimensions converted
to integers, also truncating fractional pixels toward zero. A dimension that
does not compare greater than zero using litehtml's pixel comparison defaults
to `1` instead. `height` changes the output image height, not the converter's
viewport height. Set output dimensions to positive values; the converter does
not validate them before creating the Cairo surface.

When both `mousex` and `mousey` are present, the converter moves the mouse
pointer to that position before drawing by calling `document::on_mouse_over`.
This applies `:hover` styles, including layout changes. The viewport
coordinates are converted to document coordinates with the `drawx`/`drawy`
offsets, the same way `wheelatx`/`wheelaty` are. The hover happens after the
optional scroll and before the document is drawn.

When `mousedownx` and `mousedowny` are present, the converter presses the
left button at that position with `document::on_lbutton_down` after the
optional hover. If `mousedragx`/`mousedragy` are also present, it then moves
the pointer there with `document::on_mouse_over`, simulating a drag with the
button held. If `mouseupx`/`mouseupy` are present as well, it releases the
button at that position with `document::on_lbutton_up`. This drives scrollbar
thumb drags and other press-drag-release interactions.

When `wheelx` or `wheely` is nonzero, the converter requests a scroll before
drawing with `document::on_scroll()` at `(wheelatx - drawx, wheelaty - drawy)` in
document coordinates, corresponding to viewport `(wheelatx, wheelaty)`.
`document::on_scroll()` scrolls the innermost scrollable element at that point,
falling back to a scrollable ancestor for in-flow elements when it does not
scroll; the actual movement is limited by the element's scrollable area. If no
scrollable element applies, nothing scrolls.

When `focus` is nonempty, the converter selects the first element matching
the CSS selector and focuses it before drawing. With `focusvisible` true (the
default), the focus is treated as keyboard-origin focus and reveals the
element in applicable scrollable overflow containers with minimal scrolling:
a container does not scroll when the element is fully visible, aligns the
element's bottom when it is below the scrollport, and its top when it is
above. With `focusvisible` false, it simulates mouse-origin focus and does
not scroll.

When `ensurevisible` is nonempty, the converter selects the first element
matching the CSS selector and calls `element::ensure_visible(scroll_alignment::top)`
after layout and the optional wheel, hover and focus operations, before
drawing. This applies the same top-aligned nested scroll-container reveal used
for fragment navigation.

When `keyscroll` is nonempty, the converter simulates one keyboard navigation
key by passing the named command to `document::scroll()` after the optional
wheel, hover, press/drag/release, focus and ensure-visible operations, before
drawing. The command scrolls the scrollable element tracked by the click
(`mousedownx`/`mousedowny`) or focused element (`focus`); with neither, or
when the element cannot scroll in that direction, nothing scrolls.

When `redrawx` or `redrawy` is present, the converter repaints the rectangle
over the finished image after the full draw, the way a browser window repaints
a damaged area: it clips Cairo to the rectangle, clears it to white and calls
`document::draw` again with the rectangle as the litehtml clip. This covers
incremental repaint behaviour that a single full draw cannot exercise, such as
masked elements composited with a Cairo clip that has a non-zero origin.

### Format and parsing

- Use one `key: value` entry per line. Surrounding whitespace is trimmed, and
  keys are case-sensitive. Unknown keys have no effect; the first stored entry
  for a duplicate key wins.
- The parser splits on colons outside double-quoted segments and discards
  empty tokens before trimming. A line is stored only if it yields exactly
  two tokens. For example, `width::640` is accepted, while `width:` is
  ignored. Quotes are retained rather than removed, so do not quote values.
- There is no comment syntax. Do not append comments to entries.
- `bestfit` recognizes only the exact lowercase values `true` and `false`;
  other values use its default.
- Integer values are parsed with `std::stoi` in decimal. A valid integer prefix
  is accepted even if characters follow it. A value with no valid integer
  prefix throws `std::invalid_argument`; one outside the range of `int` throws
  `std::out_of_range`. A whitespace-only value is trimmed to an empty value and
  also throws when read as an integer.

See the [Cairo/Pango container guide](../cairo_pango/README.md) for the
underlying text-rendering integration.
