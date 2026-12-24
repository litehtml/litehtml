# webpage

`litehtml_webpage` provides [`litebrowser::web_page`](web_page.h), a
Cairo/Pango-based litehtml container that loads pages and resources with
libcurl. It also includes a request pool backed by a shared transfer engine
and a separate navigation-history helper. The host supplies the viewport,
image decoding, application callbacks and presentation; the library does not
provide a window or GUI event loop.

> **Security:** The current [request implementation](http_request.cpp)
> disables TLS peer certificate verification. Do not rely on it to
> authenticate HTTPS connections.

## Dependencies

- C99 and C++17 compilers and CMake 3.20 or newer.
- pkg-config and development files for Cairo, Pango, PangoCairo and libcurl
  (`cairo`, `pango`, `pangocairo` and `libcurl` 7.68 or newer).
- litehtml and its Cairo/Pango container, built from the same source tree.
- POSIX threads and APIs such as `unistd.h`, `mkstemp` and `unlink`, and fonts
  available to Pango.

GTK is not required. The [`html_widget`](../gtkmm4/html_widget.cpp) uses this
library with the [draw buffer](../draw_buffer/README.md), and
[litebrowser-linux](https://github.com/litehtml/litebrowser-linux) uses that
widget.

## Building

From the root of the litehtml source tree:

```sh
cmake -S . -B build-webpage -DLITEHTML_BUILD_WEBPAGE=ON
cmake --build build-webpage --target litehtml_webpage
```

An application including litehtml as a CMake subdirectory can enable the
option and link the target:

```cmake
set(LITEHTML_BUILD_WEBPAGE ON CACHE BOOL "Build webpage support")
add_subdirectory(path/to/litehtml)
target_link_libraries(myapp PRIVATE litehtml_webpage)
```

Replace `myapp` and the path with your application's target and litehtml
source path. If the option is already cached as `OFF`, reconfigure with
`-DLITEHTML_BUILD_WEBPAGE=ON`. The target propagates its include directories
and linked dependencies. Enabling `LITEHTML_BUILD_GTKMM4` also enables
`litehtml_webpage`.

## Integrating a page

At program startup, initialize libcurl with
`curl_global_init(CURL_GLOBAL_DEFAULT)` and check its result before using
libcurl or starting threads. Call `curl_global_cleanup()` only after all pages
have been destroyed and other libcurl users have stopped. Coordinate this
process-wide state with any other libraries using libcurl.

Implement all methods of both interfaces in [`html_host.h`](html_host.h):

- `html_host_interface` supplies `get_viewport`, `get_render_width`, `get_dpi`,
  `get_screen_width`, `get_screen_height`, `load_image` and `transform_text`
  (CSS `text-transform`; `container_cairo::apply_text_transform` can do it
  with a host-specific `text_case_mapper`). `get_viewport`
  includes the viewport origin in document coordinates as well as its size.
  Implement `open_url`, `update_cursor`, `scroll_to` and `redraw_boxes` to
  handle the corresponding application events. `get_cursor()` provides the
  current cursor name. `show_select_popup` receives the options of a select
  and a callback that must be called with the updated selection;
  `submit_form` receives the resolved `litehtml::form_data` of a submitted
  form and performs the navigation.
- `browser_notify_interface` reports requests through `redraw`, `render`,
  `update_state` and `on_set_caption`, and announces a page load with
  `on_page_loaded(page_id)`. The host must perform the corresponding
  application or widget updates.

The host interface receives synchronous calls, including `get_render_width`
and `load_image` from worker threads. Provide thread-safe results; methods
that return values cannot simply be deferred to the GUI thread. Notifications
can also arrive from workers, so dispatch GUI updates to the GUI thread.
See the GTK widget's [notifier](../gtkmm4/html_widget.h) for one approach.

With an application-provided host and notifier, create the page with shared
ownership before calling `open`:

```cpp
#include "web_page.h"
#include <memory>
#include <string>

std::shared_ptr<litebrowser::web_page> make_page(
    litebrowser::html_host_interface& host,
    const std::shared_ptr<litebrowser::browser_notify_interface>& notifier)
{
    return std::make_shared<litebrowser::web_page>(&host, notifier, 10);
}

void start_page(const std::shared_ptr<litebrowser::web_page>& page,
                const std::string& url, const std::string& fragment)
{
    page->open(url, fragment);
}
```

Store the returned page in your application before calling `start_page`. The
example assumes a non-null page and notifier and a nonempty URL. Pass the
fragment without `#`, or an empty string. The final constructor argument is
the number of callback workers that run completed requests; it must be
positive.

For a POST form submission use `open_post(url, form_data, fragment)`. The
request pool sends the fields as an `application/x-www-form-urlencoded` body.
Navigation history is URL based, so Back/Reload of a POST result performs a
GET request. The host must remain
valid while the page and its outstanding work use it. The page stores the
notifier as a `shared_ptr`. Use an explicit scheme for network URLs: if a URL
has no scheme and does not start with `/`, `open` prefixes it with `http://`.
An absolute path is treated as a local file.

`open` queues the page request without waiting; a worker may finish before
`open` returns. The notifier's `on_page_loaded` is called after the page
request finishes and an initial document creation and layout have been
attempted. It also fires for a download error, for which the implementation
creates error HTML, and does not mean that all images have finished loading.
Check the page ID when handling queued notifications so an older page cannot
replace a newer one. After the matching notification and layout, call
`show_fragment_and_reset()` on the host's UI thread to apply the fragment
passed to `open`; `show_fragment(fragment)` can be used separately.

## Layout, drawing and input

For a loaded page, update the host's viewport before applying media changes or
laying it out. For example, after a resize:

```cpp
#include "web_page.h"

void resize_page(litebrowser::web_page& page, int width)
{
    page.media_changed();
    page.render(width);
}

void draw_page(litebrowser::web_page& page, cairo_t* cr, int left, int top)
{
    page.draw(reinterpret_cast<litehtml::uint_ptr>(cr), -left, -top, nullptr);
}
```

Here `cr` is a valid Cairo context and `left` and `top` are the viewport origin
in document coordinates. A null clip requests drawing without a clip rectangle;
the host remains responsible for the Cairo context's clipping and scale.
`render` lays out the document but does not schedule a repaint. Handle
`render` and `redraw` notifications by updating the backing image and
requesting presentation as appropriate. The page invalidates the document's
cached layout state before it requests a render, so calling `render(width)` in
the handler lays the page out with the new content (for example the decoded
size of a lazily loaded image) without extra calls. For media-only changes,
`media_changed()` reports whether a re-render is needed.

Mouse methods take both document and client coordinates and a callback for
invalidated document rectangles. For example:

```cpp
#include "web_page.h"

litehtml::position::vector mouse_move(litebrowser::web_page& page,
                                      int client_x, int client_y,
                                      int left, int top)
{
    litehtml::position::vector dirty;
    page.on_mouse_over(client_x + left, client_y + top, client_x, client_y,
                       [&dirty](const litehtml::position& box) {
                           dirty.push_back(box);
                       });
    return dirty;
}
```

Redraw the returned regions and schedule presentation. `on_lbutton_down` and
`on_lbutton_up` use the same coordinate and callback convention. `on_scroll`
handles scrollable elements and returns a `litehtml::scroll_values`. When `dx`
or `dy` is nonzero, `scroll_box` is the scrolled padding-box repaint region in
document coordinates, including padding but excluding borders; repaint the
entire `scroll_box`, not just the content box, and leave the outer viewport in
place. When both are zero, the host scrolls the outer viewport unless
`prevent_document_scroll` is true; that flag is set for out-of-flow scrollable
elements (for example fixed menus or sidebars), so the host must not scroll the
document when such an element cannot scroll. When using an integer-pixel redraw
API, round the left/top edges down and the right/bottom edges up so fractional
positions do not leave stale edge pixels. The draw buffer guide describes
converting and presenting its actual, potentially snapped viewport position.

Form controls are edited in the page. `has_text_focus()` reports whether a
text control is focused; `on_key_event()` activates focused links and buttons,
applies text editing, checkbox/radio activation, select popups, listbox select
navigation and form submission; `set_caret_visible()` toggles the caret for
blink handling. Listbox selects
(`multiple` or `size > 1`) handle Up/Down/Home/End/Page Up/Page Down, Shift
range selection, Ctrl active-option movement, Space toggling and type-ahead.
When the focused control does not consume a navigation key (Up/Down/Left/Right,
Home/End, Page Up/Page Down), `on_key_event()` scrolls the clicked or focused
scrollable overflow container with `document::scroll()`, reports its repaint
area to `redraw_boxes` and marks the event handled; when the container cannot
scroll further the event stays unhandled so the host scrolls the whole document.
The host forwards key events to these functions and calls `redraw_boxes` for
the returned invalidated areas.

`id()` identifies the page while it is alive; `width()` and `height()` report
the laid-out document size, or zero when no document exists. `url()`,
`get_html_source()` and `get_cursor()` return references to page-owned strings;
do not read them concurrently with updates. `run_with_document()` invokes a
callback under the document lock if a document exists. Do not retain the
document beyond the page's lifetime.

## Loading and lifetime

- The document callback `web_page::load_image(src, baseurl, redraw_on_ready)`
  accepts string references, resolves the URL once per load call, and returns a
  stable opaque image ID, including for pending or failed resources. Repeated
  resolved URLs share an ID and one request. Size/draw operations retrieve the
  resource using that ID without resolving URLs again.
- Image sources also accept [Data URLs](https://www.rfc-editor.org/rfc/rfc2397.html):
  `data:[<mediatype>][;base64],<data>`. Percent-encoded and Base64 payloads
  are decoded locally and synchronously, without entering the request pool,
  using the same temporary-file host decoder and image cache. Optional MIME
  metadata does not change the image formats supported by the host.
  Decoding follows the [WHATWG Data URL processor](https://fetch.spec.whatwg.org/#data-url-processor):
  percent escapes are decoded before Base64, literal `+` is preserved, Base64
  allows ASCII whitespace and omitted padding, and URL fragments are excluded.
  As in URL parsing, leading/trailing C0 controls and spaces and all tabs and
  newlines are removed from the source first.
  Malformed Data URLs and image-decoding failures retain a stable image ID
  with no surface, like other failed image loads.
- `html_host_interface::load_image(path)` receives the path of a temporary file
  containing downloaded or locally decoded image bytes. Decode
  it during the call and return an owned Cairo surface reference, or `nullptr`
  on failure. The page takes ownership of that reference and removes the file
  after the call. Check the Cairo surface status before returning it.
- `is_downloading()` reports whether the request pool has queued or active
  work; it is not a success indicator. Image completion can request either a
  redraw or a new layout through the notifier. If any caller sharing the image
  needs intrinsic-size layout (`redraw_on_ready=false`), completion requests
  `render()` rather than `redraw()`, after invalidating the document's cached
  layout state (`document::invalidate_layout_cache()`), so the layout uses the
  decoded dimensions instead of the zeros or placeholders of the previous
  render. A caller introducing that requirement after the image is ready also
  requests layout. IDs remain valid for the page/container lifetime; decoding
  updates resources without replacing IDs.
- Call `stop_loading()` from an owner thread while the page, host and notifier
  are still valid, without holding locks needed by their callbacks. It aborts
  outstanding requests, waits until their finish callbacks (reporting
  `CURLE_ABORTED_BY_CALLBACK` for aborted transfers) have run and joins the
  workers; do not call it from a worker notification. A stopped pool cannot be
  restarted: later requests finish immediately as aborted, and
  `is_downloading()` returns `false`. Create a new page for later loading.
  Guard or disconnect queued UI notifications before destroying their targets.

All pages share one process-wide transfer engine: a single network thread
driving a libcurl multi handle. Connections, DNS results and TLS sessions are
reused between requests and between pages, as long as at least one page
exists; HTTP keep-alive and HTTP/2 multiplexing are used where the server
supports them, and compressed responses are accepted. At most 6 connections
per host and 32 in total are opened. Data callbacks run on the network thread;
finish callbacks run on the page's callback workers, so slow work such as
document creation and image decoding does not delay other transfers.
Stylesheet imports complete on the network thread, so a page blocked waiting
for its stylesheets does not need a free worker, even with a single worker.

The optional global [`web_history`](web_history.h) class tracks URLs
separately from the page. `back` and `forward` return a candidate URL without
changing the current entry; `url_opened` records navigation.
[`http_request`](http_request.h), [`http_requests_pool`](http_requests_pool.h)
and [`http_engine`](http_engine.h) are lower-level transfer helpers used by
`web_page`.
