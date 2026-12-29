# How to use litehtml

To use litehtml, you need some easy steps:

1. Implement [litehtml::document_container](document_container.md) class.
2. Call some functions from **litehtml::document** to parse, render and draw HTML text.

## Implementing litehtml::document_container

The first step to integrate litehtml into your application is implementing abstract class [litehtml::document_container](document_container.md). This class draws the HTML elements and performs some actions depended on the platform.

## Custom element and renderer behavior

The engine dispatches specialized behavior through virtual functions rather than
runtime downcasts. A custom element returned by `document_container::create_element`
can implement the relevant hooks in [element.h](../include/litehtml/element.h):

- `append_form_fields(fields, submitted)`, `reset()`, and `is_submit_control()`
  participate in form collection and reset. The form skips disabled controls;
  submit controls append their fields only when `submitted` is true.
- `submit_form(submitter)` returns whether submission was handled. The default
  returns false; `el_form` delegates to its existing `submit()` method.
- `uncheck_radio(name)` clears a matching checked radio and reports whether it
  changed.
- `get_option_data()` returns an optional option description; `set_selected()`
  changes selection, which `is_checked()` reports. No description means the
  element is not an option, regardless of its tag name.
  `get_option_group_label()` defaults to the `label` attribute.
- `get_custom_property()` and `get_quotes()` supply inherited values.
  `set_svg_source()` receives parsed SVG markup, and `resolve_quotes()` updates
  generated quote content and nesting depth.

Ordinary elements retain unsupported/no-op defaults. Existing built-in control
helpers such as `create_form_field()`, `form_fields()`, and `el_form::submit()`
remain available.

Custom renderers can override the subgrid, margin-collapse, and line-fragmentation
hooks in [render_item.h](../include/litehtml/render_item.h). `set_grid_axes()`
receives a synchronous axis factory; do not retain it after the call.

These virtual interfaces change class vtables. Rebuild the library and downstream
consumers together; they are not binary-compatible with earlier builds.

## Loading HTML page

To load HTML page you have to call **litehtml::document::createFromString** function. This function creates the litehtml::document object from the HTML text. The input is a `litehtml::estring`: it can be constructed directly from `std::string` or `const char*`, or carry an `encoding` and `confidence` so litehtml decodes BOM/meta-encoded input; UTF-8 is used when no encoding is specified. Two stylesheet overloads are available:

```cpp
static document::ptr createFromString(const estring& str, document_container* container,
                                      const std::string& master_styles = litehtml::master_css,
                                      const std::string& user_styles = {});
static document::ptr createFromString(const estring& str, document_container* container,
                                      const std::shared_ptr<css>& master_css,
                                      const std::shared_ptr<css>& user_css = nullptr);
```

The second overload accepts pre-parsed `std::shared_ptr<litehtml::css>` stylesheets. Please refer to the [document::createFromString](document_createFromString.md) document for more details.

## Building the element tree yourself

If your application already has its own HTML tree (for example one built by another parser, or a UI
tree that is not HTML at all), you can build the litehtml element tree directly instead of serializing
it back to an HTML string for **createFromString** to parse again:

```cpp
auto doc = std::make_shared<litehtml::document>(container);
// must be done before any element is created
doc->set_document_mode(litehtml::no_quirks_mode);

auto html = doc->create_element("html", {});
auto body = doc->create_element("body", {});
html->appendChild(body);

auto div = doc->create_element("div", {{"class", "hello"}});
body->appendChild(div);
container->split_text("Hello world",
    [&](const char* word)  { div->appendChild(std::make_shared<litehtml::el_text>(word, doc)); },
    [&](const char* space) { div->appendChild(std::make_shared<litehtml::el_space>(space, doc)); });

doc->finalize_from_external_root(html);
```

**finalize_from_external_root** takes the same ```master_styles``` and ```user_styles``` arguments as
**createFromString** and performs the same finalization: it applies the stylesheets, computes the
styles and builds the render tree. After that the document is used exactly like a parsed one
(```render```, ```draw```, and so on). Both overloads of `finalize_from_external_root` mirror
`createFromString`: the stylesheet arguments can be strings or pre-parsed
`std::shared_ptr<litehtml::css>` objects.

A document is finalized once, when its tree is complete - just like a parsed document is built once.
Finalization accumulates state (parsed stylesheets, media lists, tabular elements, the render tree
and the used selectors of every element), so a second call would duplicate it and is ignored. Build
a new document if you need to rebuild.

After finalization, new markup can be inserted with
`doc->append_children_from_string(parent, html, replace_existing);`. It parses the fragment as HTML
body content, applies the document's stylesheets to the new elements, rebuilds the render tree, and
invalidates the cached layout; when `replace_existing` is true the parent's existing children are
cleared first.

**createFromString** returns the ```litehtml::document``` pointer. Call ```litehtml::document::render(max_width)``` to render HTML elements:
```cpp
m_doc->render(max_width);
```

The parameter ```max_width``` usually the browser window width. Also ```render``` returns the optimal width for HTML text. You can use the returned value to render elements into the optimal width. This can be useful for tooltips.

Use ```height``` and ```width``` ```litehtml::document``` functions to find the width and height of the rendered document:
```cpp
m_doc->height()
m_doc->width()
```
Now call **draw** function:
```cpp
m_doc->draw(hdc, m_left, m_top, &clip);
```
draw accepts 4 parameters:
* ```uint_ptr hdc``` - usually device context or something where to draw. For example HDC in windows. This parameter will be passed into all draw functions of [litehtml::document_container](document_container.md).
* ```int x, int y``` - position where to draw HTML.
* ```const position* clip*``` - clipping area. litehtml does not draw the elements that don't intersect the clipping rectangle. But note, you have to set your own clipping if you want to clip HTML content.

That's all! Your HTML page is painted!

## Fit to the document

If you don't have the fixed size window to draw HTML, you need to get the HTML *best* width. It is straightforward: ```document::render``` returns the best width for you.

So the example looks like this:
```cpp
pixel_t best_width = m_doc->render(max_width);
if(best_width < max_width)
{
	m_doc->render(best_width);
}
```
First, you render document with the maximum possible width and ```document::render``` returns the best width for HTML. If the best width is less then maximum width, you have to render your document with the returned *best width*. Now you can use ```document::width``` to get the actual document width.

You can use this technique to show HTML tooltips in your application or to create the HTML widgets.

## Re-rendering

```document::render``` lays the document out every time it is called. Laying out a large document
is expensive, and a widget resize that keeps the render width does not change the layout at all.
For those cases litehtml offers ```document::render_if_needed```:

```cpp
pixel_t render_if_needed(pixel_t max_width, render_type rt = render_all);
```

It has the same signature and return value as ```render``` (the best width), but it returns the
result of the previous render when the render width, the viewport height and the layout state are
unchanged. Otherwise it renders exactly like ```render```. Only complete renders are reusable, so
a ```render_type``` other than ```render_all``` is always executed:

```cpp
// in a resize handler: only the window geometry changed
m_doc->render_if_needed(window_width);
```

The render is repeated when:

* the render width or the viewport height (```document_container::get_viewport```) changed;
* a style change that affects the layout happened, for example through ```on_mouse_over```,
  ```on_lbutton_down```, ```set_focus``` or ```update_focused``` (paint-only changes are redrawn
  through the redraw callbacks and do not need a new layout);
* the media features or the language changed (```media_changed```, ```lang_changed```) and the
  styles had to be re-applied - this also rebuilds the render tree;
* a table resolved different collapsed borders, because the intrinsic sizes of its cells depend
  on them;
* the layout cache was invalidated with ```document::invalidate_layout_cache()```, for example
  because an image used by the layout finished loading.

The shortcuts rely on litehtml knowing about the change. If your application modifies the element
tree directly (for example with ```element::set_attr``` followed by ```refresh_styles```), the
document cannot see it: call ```render``` instead of ```render_if_needed```, or use the document
functions listed above, which track the changes for you.

```render``` itself reuses the intrinsic sizes cached by the previous render, so a change litehtml
cannot observe must also be announced with ```document::invalidate_layout_cache()```:

```cpp
void invalidate_layout_cache();
```

It marks the cached intrinsic sizes and the last render state stale, so the next ```render```
recomputes the intrinsic sizes and the next ```render_if_needed``` cannot return the previous
result. Call it for changes made outside litehtml's update functions; the most common case is an
image used by the layout that finished loading asynchronously. Replaced elements are sized from
the decoded image dimensions, and without the invalidation floats, inline blocks, table cells and
flex items keep the dimensions of the previous render. A lazily loaded image that was laid out as
0x0, for example, leaves zero-width floats that all overlap and hide each other:

```cpp
// the image requested with redraw_on_ready=false is decoded now
m_doc->invalidate_layout_cache();
m_doc->render(window_width);
```

A redraw-only image (```redraw_on_ready=true```, for example a CSS background) does not change the
layout: update it and redraw. Style, DOM (through the document functions above), media and font
changes invalidate the cache themselves. See [Images](#images) for the container side.

```render``` always lays the document out again, so it is also the right call when you measure or
profile the layout itself.

If you need a valid layout without forcing a full re-render, call `document::ensure_layout()`. It
reuses the previous layout when still valid; otherwise it lays out with `render_if_needed()` at the
width of the last render, or at the container viewport width before the first render.

## Scrolling and Clipping

Scrolling of html document is released via x,y parameters of the document::draw function. For example, if you want to scroll document on 50px horizontally and 100px vertically:
```cpp
m_doc->draw(hdc, -50, -100, litehtml::position(50, 100, window_width, window_height));
```

Note, the ```x``` and ```y``` parameters are screen relative. The ```clip``` parameter is always document relative. Also note, defining the ```clip``` parameter in ```draw``` does not guarantee the valid clipping. Some elements can be drawn out off the clipping area. litehtml just checks if the element's bounding rectangle is intersected with clipping rectangle to draw elements. So you must implement your own clipping.

## Scrolling of the internal elements

`document::on_scroll` scrolls the innermost scrollable element under the given point in each axis
whose computed overflow is `auto` or `scroll`. If nothing was scrolled and that element is in the
normal flow, its scrollable ancestors are tried in turn. The existing
`element::h_scroll` and `element::v_scroll` functions also allow programmatic scrolling on a
`hidden` axis. Neither path scrolls a `visible` or `clip` axis.

`element::ensure_visible()` scrolls the applicable scrollable overflow ancestors of an element so the
element becomes visible. It scrolls nested containers from the innermost to the outermost and only
scrolls horizontally when the element is outside the scroll container. Vertical scrolling depends on
the `scroll_alignment` argument: the default `top` aligns the element's top with each scroll
container's top (used for URL fragment navigation), while `nearest` scrolls the minimum needed to
reveal the element — nothing when it is fully visible, aligning the bottom edge when it is below the
scroll container and the top edge when it is above (used for keyboard focus). It does nothing when no
scrollable ancestor applies. The returned rectangle list contains the padding boxes of the scroll
containers whose offsets changed, in document coordinates, so the host can invalidate them for
repainting.
```cpp
scroll_values on_scroll(pixel_t dx, pixel_t dy, pixel_t x, pixel_t y, pixel_t client_x, pixel_t client_y) const;
```

Arguments:

* **dx, dy** - number of pixels to scroll horizontally and/or vertically
* **x, y** - cursor position in the document coordinates
* **client_x, client_y** - cursor position in the window/view port coordinates (for fixed elements)

The function returns a ```scroll_values``` structure describing the scroll. When nothing was scrolled,
`dx` and `dy` are zero. The structure ```scroll_values``` is defined as:
```cpp
struct scroll_values
{
    pixel_t  dx;
    pixel_t  dy;
    position scroll_box;
    bool     prevent_document_scroll;
};
```

Members:

* **dx, dy** - number of pixels scrolled horizontally and/or vertically. Note, these values can differ from arguments with the same names.
* **scroll_box** - padding box of the element that has been scrolled, in document coordinates.
* **prevent_document_scroll** - `true` when the scrollable element is out of the normal flow
  (for example an absolutely or fixed-positioned menu or sidebar). The scrollable ancestors of an
  out-of-flow element are not tried. The client must not scroll the document when this field is
  `true`, even if `dx` and `dy` are zero. It is `false` for in-flow elements, so the client scrolls
  the document when nothing was scrolled as before. Out-of-flow elements are usually menus or
  sidebars, and scrolling the document when such an element cannot scroll is not required.

## Keyboard scrolling of the internal elements

The document tracks the *current scrollable element*: the innermost scrollable overflow container
(`overflow: auto` or `overflow: scroll` with a non-zero scroll range on some axis) that was clicked
inside or that contains the focused element. A click inside a scrollable element makes it current;
a click outside every scrollable element clears it. Focusing an element makes its innermost
scrollable overflow ancestor current, and focusing an element outside every scrollable container
clears it. `overflow: hidden` and `overflow: clip` containers are never keyboard-scrollable and
are never tracked.

The keyboard navigation keys are applied with:
```cpp
enum class litehtml::scroll_type
{
    up, down, left, right, page_up, page_down, home, end
};

bool litehtml::document::scroll(scroll_type type,
                                const std::function<void(const litehtml::position&)>& redraw_box);
```

`scroll` scrolls the current scrollable element. Up/Down/Left/Right scroll by 40 pixels,
Page Up/Page Down by the scrollport height, and Home/End move vertically to the top/bottom of the
range. Each axis is only scrolled when its computed overflow is `auto` or `scroll`, matching
`document::on_scroll`. The `redraw_box` callback is called with the padding box of the scrolled
container (in document coordinates) when the element moved.

The function returns `true` when the scrollable element scrolled. It returns `false` when no
scrollable element is tracked, when the tracked element cannot scroll further in the requested
direction (the end of its range), or when the key has no effect on the element (for example Home or
End on a horizontal-only container). In that case the host should scroll the whole document
viewport instead. `document` itself never scrolls the outer viewport: the application owns the
document scroll offset.

## Handling the mouse
If you want to handle the mouse you have call some functions from ```litehtml::document```:
```cpp
bool litehtml::document::on_mouse_over( pixel_t x,
                                        pixel_t y,
                                        pixel_t client_x,
                                        pixel_t client_y,
                                        mouse_modifiers modifiers,
                                        const std::function<void(const litehtml::position&)>& redraw_box );
bool litehtml::document::on_lbutton_down( pixel_t x, 
                                         pixel_t y,
                                         pixel_t client_x,
                                         pixel_t client_y,
                                         mouse_modifiers modifiers,
                                         const std::function<void(const litehtml::position&)>& redraw_box );
bool litehtml::document::on_lbutton_up( pixel_t x, 
                                        pixel_t y,
                                        pixel_t client_x,
                                        pixel_t client_y,
                                        mouse_modifiers modifiers,
                                        const std::function<void(const litehtml::position&)>& redraw_box );
bool litehtml::document::on_lbutton_double_click( pixel_t x,
                                                  pixel_t y,
                                                  pixel_t client_x,
                                                  pixel_t client_y,
                                                  mouse_modifiers modifiers,
                                                  const std::function<void(const litehtml::position&)>& redraw_box );
bool litehtml::document::on_mouse_leave( const std::function<void(const litehtml::position&)>& redraw_box );
bool litehtml::document::on_button_cancel( const std::function<void(const litehtml::position&)>& redraw_box );
```

`on_button_cancel` cancels an active mouse press: it clears the active element, stops a scrollbar
thumb drag, ends an in-progress text selection gesture, and otherwise behaves like
`on_mouse_leave` (including clearing hover state and the hover tooltip).

The ```mouse_modifiers``` argument is a bitmask of the keyboard modifiers held during the event
(```mouse_modifier_none```, ```mouse_modifier_shift```, ```mouse_modifier_ctrl```). The compatibility overloads
without the argument forward with no modifiers.

Over selectable text the document calls ```document_container::set_cursor``` with ```"text"``` unless a CSS
```cursor``` was specified (links keep ```"pointer"```).

All these functions accept the ```redraw_box``` function to be called when you need to redraw some part of the document.
The parameter of the ```redraw_box``` is the rectangle that you need to redraw. Functions call ```redraw_box``` multiple
times if you need to redraw several rectangles. Please note, you should queue the redraw of the rectangles and call the
actual redraw after functions are called.

A style change that affects layout is applied before the functions return. The document is laid out again, and the
changed element is reported both with the boxes it had before the change and with the boxes it has afterwards. So it is
normal to receive overlapping rectangles for the same element; they do not need to be merged, just repainted.

All functions returns the ```bool``` to indicate that you have to redraw something. Also note the ```x``` and ```y```
are relative to the HTML layout. So ```0,0``` is the top-left corner.
The parameters ```client_x``` and ```client_y``` are the mouse position in the client area (draw area). These parameters
are used to handle the elements with **fixed** position.

## Tooltips

litehtml implements the global `title` attribute as a tooltip: when the pointer rests on an element with advisory
information, `document::on_mouse_over` resolves the tooltip and notifies the container through
`document_container::show_tooltip(element, pos, text)`; when the pointer leaves that element, the container receives
`document_container::close_tooltip(element, pos, text)` (see [document_container.md](document_container.md#show_tooltip)).

Resolution rules:

* the tooltip element is the hovered element or its nearest ancestor that has a `title` attribute; the text is that
  attribute's value;
* an empty `title=""` cancels the inherited advisory information of the ancestors and shows no tooltip;
* U+000A LINE FEED characters in the value represent line breaks in the tooltip;
* `pos` is the tooltip element's border box in client (viewport) coordinates, so the container can keep the tooltip
  shown only while the pointer is inside the element's area;
* hovered elements over the overlay scrollbars show no tooltip.

Notification rules:

* `show_tooltip` is called once when the pointer enters the tooltip element (or moves to a different tooltip element,
  in which case `close_tooltip` for the old one is called first); moving inside the same element does not notify the
  container again;
* `close_tooltip` is called when the pointer moves to an element without a tooltip, when the pointer leaves the
  document (`document::on_mouse_leave`) and when a mouse button is pressed (`document::on_lbutton_down`, browsers hide
  tooltips on click).

The document does not display the tooltip itself: both callbacks are optional (their default implementations do
nothing) and the container implements the presentation. For example, the gtkmm4 `html_widget` stores the text and
the tip area in `show_tooltip`, clears them in `close_tooltip` and returns the stored text from the
`query-tooltip` handler; GTK shows the tooltip after the pointer has been stationary for 0.5 seconds and hides it
when the pointer moves out of the tip area, on click, scroll, or when it leaves the widget.

## Text selection

litehtml implements word-level text selection over the text elements of the document. The text nodes are split into
words by `document_container::split_text`, so every selectable word is one `el_text` element; whitespace between the
selected words is part of the selection.

Mouse behavior:

* a plain left click clears the previous selection and stores the clicked word as the anchor; dragging selects the
  word range between the anchor and the word under the cursor;
* a double click (`document::on_lbutton_double_click`) selects the word under the cursor;
* Shift+click extends the selection from the current anchor; Ctrl is accepted in `mouse_modifiers` but does not change
  the selection behavior yet;
* clicking outside text clears the selection;
* the selection is finished on `on_lbutton_up` (or cancelled with `on_button_cancel`).

Containers are notified through three callbacks (all have empty default implementations):
`document_container::on_selection_start()`, `on_selection_change()` and `on_selection_end()`.

The selected text can be read and changed programmatically:
```cpp
std::string litehtml::document::get_selection() const;
bool litehtml::document::select_all_text( const std::function<void(const litehtml::position&)>& redraw_box = nullptr );
bool litehtml::document::clear_selection( const std::function<void(const litehtml::position&)>& redraw_box = nullptr );
bool litehtml::document::is_selected( const litehtml::element* el ) const;
```
`get_selection` returns plain text: words are separated by single spaces, `<br>` and block boundaries become `'\n'`.
`select_all_text` is what a browser should call for Ctrl+A. Both functions return whether the selection changed and call
`redraw_box` for the area to repaint.

Selection can be disabled for content that must not be selectable:
```cpp
void litehtml::document::allow_selection( bool allow );
```
Selection is enabled by default. Disabling clears the current selection (reported through `on_selection_change`) and stops
clicks, dragging, double click and `select_all_text`; the text cursor is not shown over text while selection is disabled.

Selected text is painted from the `::selection` pseudo-element. Only `color`, `background-color` and `text-decoration`
apply to `::selection`; other declarations are ignored. Universal rules (`::selection`, `*::selection`) apply to the whole
document and scoped rules such as `p::selection` apply to the matching subtree. The built-in stylesheet provides a default
highlight (`background-color: #b4d5ff`), which author rules can override. The selection background spans both the
selected words and the whitespace between them.

## Keyboard navigation and focus

litehtml keeps the focus state of the document and can move it in the sequential focus navigation order
(Tab and Shift+Tab):
```cpp
std::optional<litehtml::position> litehtml::document::focus_next(
    const std::function<void(const litehtml::position&)>& redraw_box);
std::optional<litehtml::position> litehtml::document::focus_prev(
    const std::function<void(const litehtml::position&)>& redraw_box);
```

Both functions focus the next/previous focusable element and return its document relative position. The applicable
scrollable overflow ancestors are scrolled with ```element::ensure_visible(scroll_alignment::nearest)``` to reveal the
focused element before the position is returned, so the position can be used to scroll the document viewport to it. The
scroll containers move only as much as needed: a container does not scroll when the focused element is already fully
visible, scrolls to align the element's bottom with the container bottom when the element is below the scrollport, and
scrolls to align the element's top with the container top when it is above. The value is empty when the document has no
focusable elements. Like the mouse functions, they accept the ```redraw_box``` callback, which is called for the areas
that need to be repainted when the focus state changes the element styles and for the scroll containers whose offsets
changed.

The sequential focus navigation order is:

* elements with a positive ```tabindex```, in ascending order,
* elements with ```tabindex="0"``` or without a ```tabindex``` (links with ```href```), in document order.

Elements with a negative ```tabindex``` can be focused by a mouse click or programmatically, but are skipped by
```focus_next```/```focus_prev```. Elements with ```display: none``` or ```visibility: hidden```, and elements inside a
subtree with the ```inert``` attribute are skipped as well. The focus wraps around: Tab on the last element focuses the
first one and Shift+Tab on the first element focuses the last one.

When a scrollable overflow container is tracked for keyboard scrolling (a click inside it or the focus inside it, see
*Keyboard scrolling of the internal elements*), Tab and Shift+Tab are scoped to the elements inside it. If the focus
is outside the container (for example after clicking the container's non-focusable content), Tab focuses the first
focusable element inside the container; further Tab and Shift+Tab presses walk the elements inside it, and tabbing
past the last (or before the first) element leaves the container through the document-wide order.

By default only ```<a href>``` elements can be focused. Any element can be made focusable with the ```tabindex```
attribute. Applications that create custom element types can override ```litehtml::element::can_be_focused()``` (the
default implementation returns ```false```).

The focus can also be changed programmatically:
```cpp
bool litehtml::document::set_focus(const std::shared_ptr<litehtml::element>& el,
                                   bool focus_visible,
                                   const std::function<void(const litehtml::position&)>& redraw_box);
std::shared_ptr<litehtml::element> litehtml::document::get_focused_element() const;
```
**set_focus** focuses the element (```nullptr``` removes the focus) and returns whether the focus changed. The
```redraw_box``` callback is called for the areas that need to be repainted. **focus_visible** controls the
```:focus-visible``` pseudo class and should be ```true``` when the focus was moved with the keyboard. When
```focus_visible``` is ```true```, applicable scrollable overflow ancestors are also scrolled with
```element::ensure_visible()``` to reveal the focused element, and the scroll containers are reported to
```redraw_box```. Mouse-origin focus passes ```focus_visible = false``` and does not scroll, even for text controls
that match ```:focus-visible``` automatically.

The document maintains the focus pseudo classes:

* ```:focus``` matches the focused element.
* ```:focus-visible``` matches the focused element when the focus was set by the keyboard, or when **set_focus** was
  called with ```focus_visible = true```. A mouse focus does not match it.
* ```:focus-within``` matches the focused element and all of its ancestors.

```document::on_lbutton_down``` focuses the nearest focusable ancestor of the clicked element, without
```:focus-visible```, and a click outside any focusable element removes the focus. The ```inert``` attribute makes an
element and its descendants non-focusable and non-clickable.

## Forms and controls

litehtml creates form elements for `<form>`, `<input>` (button, checkbox, hidden, image, number,
password, radio, reset, search, submit, text), `<textarea>`, `<select>`, `<option>`,
`<optgroup>`, `<label>`, `<fieldset>`, `<legend>` and `<button>`. Default styles are part of the
built-in master stylesheet.

A `<button>` lays out both text and child elements as normal content, including whitespace,
wrapping, line-height and generated content. Empty buttons have no fallback label or text-line
height; `value` is used for submission, not display. Ordinary button content is centered vertically
when it fits, while flex/grid buttons use their own alignment rules. See the HTML standard's
[button rendering rules](https://html.spec.whatwg.org/multipage/rendering.html#button-layout).

A `<fieldset>` establishes an independent formatting context for its contents, so floated
descendants contribute to its auto height. Like `<button>`, its display is blockified per the HTML
standard's [fieldset rendering rules](https://html.spec.whatwg.org/multipage/rendering.html#the-fieldset-and-legend-elements):
an inline fieldset behaves as `inline-block`, block displays establish a block formatting context
(flow-root), and flex/grid displays keep their own layout.

A `<details>` element hides its direct element children other than the first `<summary>` while the
`open` attribute is absent. Clicking that first `<summary>` toggles the `open` attribute, showing or
hiding the remaining children and reflowing the document; `[open]` attribute selectors are
re-evaluated after the toggle. The default disclosure marker and keyboard focus/activation are not
implemented.

Buttons, inputs, selects and textareas default to 13.333333px Arial unless styled by the author.
The default button style approximates Chrome's Linux light theme. Its one-pixel painted border
and extra padding reserve the same space as Chrome's native two-pixel border area (an empty button
is 16 by 6 CSS pixels). Native painting and font rasterization remain container-dependent.
Author styles override these defaults; button-like inputs retain their separate control rendering.

Controls use `appearance: auto` by default. `auto` keeps the built-in checkbox/radio painting and
combobox marker; the container draws full checkbox/radio controls through
[document_container::draw_checkbox](document_container.md#draw_checkbox) and
[document_container::draw_radio](document_container.md#draw_radio), with default intrinsic sizes
from [get_checkbox_size](document_container.md#get_checkbox_size) and
[get_radio_size](document_container.md#get_radio_size) when CSS width/height is `auto`.
`appearance: none` skips the native checkbox/radio callbacks and uses CSS styling instead. The
built-in stylesheet supplies no border, background, width or height for checkbox/radio, so an
unstyled `appearance: none` control is invisible; author border/background/width/height style the
full CSS box. Text, placeholders, button content, caret/selection and listbox rows remain. Only
`none` and `auto` are supported; legacy keywords are ignored, `initial`/`unset` resolve to `auto`,
and `inherit` takes the parent's value.

Controls are focused with the same navigation as links. The container receives the control through
[document_container::on_focus_change](document_container.md#on_focus_change) with its type and
current data.

When the user edits a control, the container applies the new state with:
```cpp
bool litehtml::document::update_focused(const litehtml::control_data& data,
                                        const std::function<void(const litehtml::position&)>& redraw_box);
```
The payload is `bool` for checkbox/radio, `text_control_data` for text-like controls and
`select_control_data` for select. The document updates the focused element, applies `:checked`
or other state pseudo classes and calls `redraw_box` for the control. Value changes are also
reported through [document_container::on_change](document_container.md#on_change).

Some control actions that do not change styles (for example a form reset) request a full redraw
through `document::request_redraw()`. `document::flush_redraw(redraw_box)` reports a pending
full-area rectangle and clears the request; `update_focused()` and the mouse-release path already
flush it.

Text controls ask the container for the text state while drawing through
[document_container::get_text_data](document_container.md#get_text_data). The control draws the
text, selection and caret itself using the container drawing functions.

Text-like `<input>` controls (`text`, `search`, `password`; not `number`) and `<textarea>` render
their `placeholder` attribute while the value is empty. Placeholder text is paint-only: it creates no
box and does not affect layout. It is styled through `::placeholder`, which the built-in stylesheet
gives `color: darkgray`; author rules such as `input::placeholder { color: #757575 }` (including
`:focus::placeholder`) override it. The control matches `:placeholder-shown` while the attribute is
present and the value is empty. Single-line text inputs apply `text-indent` (with percentages resolved
against the content width) to their placeholder, value, selection, caret and horizontal scroll;
`::placeholder` can override the indent used for placeholder text.

The select dropdown marker and the checkbox/radio controls are drawn by the container through
[document_container::draw_combobox_marker](document_container.md#draw_combobox_marker),
[document_container::draw_checkbox](document_container.md#draw_checkbox) and
[document_container::draw_radio](document_container.md#draw_radio), so they do not depend on the
control font containing those glyphs. The checkbox/radio callbacks are used only for
`appearance: auto`; `appearance: none` leaves native controls undrawn and relies on CSS.

A single-line select is a dropdown: a click calls
[document_container::show_select_popup](document_container.md#show_select_popup). The container shows the
option list and applies the result with `document::update_focused`. The dropdown marker is anchored to the
select's padding-box right edge and centred in its border box, so author padding does not move it.

A select with `multiple` or `size > 1` is a listbox. litehtml draws its option rows inline (including
`<optgroup>` labels, disabled options and the selected rows), selects a row directly on click (in a multiple
listbox a click toggles that row), and scrolls the rows with the mouse wheel when they do not fit. Listboxes
never call `show_select_popup`. Listbox keyboard navigation (arrows, Home/End, Page Up/Page Down, Shift/Ctrl
modifiers, Space toggling and type-ahead) is implemented by the container; see the
[gtkmm4 widget](../support/gtkmm4/README.md) and [webpage](../support/webpage/README.md) guides.

Submitting a form (submit button, image button or Enter) calls
[document_container::on_submit](document_container.md#on_submit) with a `litehtml::form_data`
object containing the form attributes and the ordered list of successful fields. Like
`on_anchor_click`, do not destroy the document inside `on_submit`; start navigation after the
document mouse/key event function returns. Programmatic submission is available with:
```cpp
bool litehtml::document::submit_form(const std::shared_ptr<litehtml::element>& form,
                                     const std::shared_ptr<litehtml::element>& submitter = nullptr);
bool litehtml::document::submit_focused_form(const std::function<void(const litehtml::position&)>& redraw_box);
```

## Processing anchor click

If you process the mouse, the clicking on anchor tag will call the function [document_container::on_anchor_click](document_container.md#on_anchor_click). This function gets the url of the anchor as parameter and pointer to litehtml::element. You can open the new document at this point.

**NOTE:** Don't delete the document inside [document_container::on_anchor_click](document_container.md#on_anchor_click), this will cause the crash. The [document_container::on_anchor_click](document_container.md#on_anchor_click) is generated by ```document::on_lbutton_up```, so it is safe to delete old document and show new one after ```document::on_lbutton_up``` is finished.

## Processing named anchors

litehtml does not have the special handling of the named anchors. But it is easy to process the named anchors manually. You get the url with the anchor name into [document_container::on_anchor_click](document_container.md#on_anchor_click). Find the hash char (\#) and extract the name. In the example below, the variable ```anchor_name``` contains the anchor name:
```cpp
if(!anchor_name.empty())
{
    std::string selector = "#" + anchor_name;
    litehtml::element::ptr el = m_html->root()->select_one(selector);
    if (!el)
    {
        selector = "[name=" + anchor_name + "]";
        el = m_html->root()->select_one(selector);
    }
    if (el)
    {
        el->ensure_visible();
        litehtml::position pos = el->get_placement();
        m_html_host->scroll_to(0, pos.top());
    }
}
```
The function ```element::select_one``` returns the first element for the CSS selector. So ```select_one("#name")``` returns the element with attribute ```id="name"```. ```el->ensure_visible()``` scrolls any applicable nested overflow containers first, so the anchor becomes visible inside them. Then ```el->get_placement()``` returns the absolute position of the element (document relative coordinates).

So, you have the position of the named anchor and now you can scroll your document into this position.

## Extracting rendered text

`element::get_inner_text` returns the text of an element's contents as it is rendered, following the
`HTMLElement.innerText` semantics:

- the content of `display:none` subtrees and of `visibility:hidden` boxes is left out (a
  `visibility:visible` descendant is still included);
- collapsible white space is merged and removed at line and block boundaries according to the computed
  `white-space` value, and `text-transform` is applied by the container;
- `<br>`, block-level boxes and table rows produce line breaks (`<p>` produces two) and table cells are
  separated by tabs;
- an element that is not being rendered returns its text content, like `innerText` does.

The document is laid out on demand, so the function can be called without a prior `document::render`:

```cpp
litehtml::element::ptr el = m_html->root()->select_one("#content");
std::string text = el->get_inner_text();
```

## Images

Image resources belong to the container. In
[document_container::load_image](document_container.md#load_image), resolve the
`const std::string& src` and `const std::string& baseurl` parameters and return
a stable `uint_ptr` image ID. An empty base URL selects the container's current
base URL. Repeated loads of the same resolved URL reuse the ID, even while
loading or after failure. Always return an ID; litehtml treats every value,
including 0, as opaque and retains it for later use.

[get_image_size](document_container.md#get_image_size) and
[draw_image](document_container.md#draw_image) receive that saved ID instead of
source/base URLs. List markers and mask layers also carry saved IDs. Keep IDs
valid for the container's lifetime, and look up the decoded resource by ID
without re-resolving URLs during layout or drawing.

For delayed loading, reserve the ID before starting the download. Until ready,
report zero or placeholder dimensions and draw nothing or a placeholder. Update
the same entry when decoding completes. If any caller passed
`redraw_on_ready=false`, call `document::invalidate_layout_cache()` and then
`document::render`, and redraw; otherwise a redraw is sufficient. The
invalidation is required because `document::render` reuses the intrinsic sizes
cached by the previous render: without it, floats, inline blocks, table cells
and flex items keep the placeholder dimensions, so an image laid out as 0x0
leaves zero-width floats that overlap. The separate inline SVG callbacks retain
their existing contract.

## Support for CSS media features

litehtml supports CSS ```@media``` at-rule as well are ```media``` attribute in the ```<link>``` and ```<style>``` html tags. To make CSS media support you need:

1. Implement [document_container::get_media_features](document_container.md#get_media_features) function and fill the ```media``` parameter with valid media features (like width, height etc.). Set ```hover```/```any_hover``` and ```pointer```/```any_pointer``` to describe the input device, otherwise ```@media (hover:hover)``` and similar blocks are ignored.
2. Call ```document::media_changed``` function when any media feature is changed (for example user is changed the window size).
3. Call ```document::lang_changed``` when the user's language or culture changes; litehtml reads the new values from `document_container::get_language` and reapplies styles and the render tree if the root exists.
