# litehtml::document_container

```litehtml::document_container``` class draws the HTML elements and perform some actions depended of the platform. This is the only class you should implement in your application.

```cpp
class document_container
{
public:
    virtual litehtml::uint_ptr  create_font(const font_description& descr, const document* doc, litehtml::font_metrics* fm) = 0;
    virtual void                delete_font(litehtml::uint_ptr hFont) = 0;
    virtual pixel_t             text_width(const char* text, litehtml::uint_ptr hFont) = 0;
    virtual void                draw_text(litehtml::uint_ptr hdc, const char* text, const litehtml::draw_text_opt& opt) = 0;
    virtual void                draw_text_shadow(litehtml::uint_ptr hdc, const char* text, const litehtml::text_shadow_paint& shadow, const litehtml::draw_text_opt& opt) {}
    virtual pixel_t             pt_to_px(float pt) const = 0;
    virtual pixel_t             get_default_font_size() const = 0;
    virtual const char*         get_default_font_name() const = 0;
    virtual void                draw_list_marker(litehtml::uint_ptr hdc, const litehtml::list_marker& marker, const litehtml::clipping* clip) = 0;
    virtual litehtml::uint_ptr   load_image(const std::string& src, const std::string& baseurl, bool redraw_on_ready) = 0;
    virtual void                get_image_size(litehtml::uint_ptr image_id, litehtml::size& sz) = 0;
    virtual void                draw_image(litehtml::uint_ptr hdc, const background_layer& layer, litehtml::uint_ptr image_id, const litehtml::clipping* clip) = 0;
    virtual litehtml::uint_ptr svg_load(const char* svg_code) { return 0; }
    virtual litehtml::size svg_size(litehtml::uint_ptr svg_id) { return {}; }
    virtual void svg_draw(litehtml::uint_ptr hdc, litehtml::uint_ptr svg_id, const litehtml::position& pos, const litehtml::web_color& current_color, const litehtml::svg_paint& fill, const litehtml::clipping* clip) {}
    virtual void                draw_solid_fill(litehtml::uint_ptr hdc, const background_layer& layer, const web_color& color, const litehtml::clipping* clip) = 0;
    virtual void                draw_linear_gradient(litehtml::uint_ptr hdc, const background_layer& layer, const background_layer::linear_gradient& gradient, const litehtml::clipping* clip) = 0;
    virtual void                draw_radial_gradient(litehtml::uint_ptr hdc, const background_layer& layer, const background_layer::radial_gradient& gradient, const litehtml::clipping* clip) = 0;
    virtual void                draw_conic_gradient(litehtml::uint_ptr hdc, const background_layer& layer, const background_layer::conic_gradient& gradient, const litehtml::clipping* clip) = 0;
    virtual void                draw_borders(litehtml::uint_ptr hdc, const litehtml::borders& borders, const litehtml::position& draw_pos, bool root, const litehtml::clipping* clip) = 0;
    virtual void                draw_box_shadow(litehtml::uint_ptr hdc, const litehtml::position& box, const litehtml::border_radiuses& radius, const litehtml::shadow_paint& shadow, const litehtml::clipping* clip) {}
    virtual void                draw_scrollbar(litehtml::uint_ptr hdc, litehtml::scrollbar_type type,
                                               const litehtml::position& pos, const litehtml::position& thumb_pos,
                                               const litehtml::web_color& color_track,
                                               const litehtml::web_color& color_thumb, const litehtml::clipping* clip) {}
    virtual void                start_thumb_drag() {}
    virtual void                stop_thumb_drag() {}
    virtual void                push_opacity(litehtml::uint_ptr hdc, float opacity) {}
    virtual void                pop_opacity(litehtml::uint_ptr hdc) {}
    virtual void                push_mask(litehtml::uint_ptr hdc, const std::vector<litehtml::mask_layer>& layers) {}
    virtual void                pop_mask(litehtml::uint_ptr hdc) {}
    virtual void                push_blend(litehtml::uint_ptr hdc, litehtml::mix_blend_mode mode) {}
    virtual void                pop_blend(litehtml::uint_ptr hdc) {}
    virtual void                push_transform(litehtml::uint_ptr hdc, const litehtml::transform_matrix& matrix) {}
    virtual void                pop_transform(litehtml::uint_ptr hdc) {}
    virtual void                draw_combobox_marker(litehtml::uint_ptr hdc, const litehtml::position& pos,
                                                     const litehtml::web_color& color, const litehtml::clipping* clip) = 0;
    virtual void                draw_checkbox(litehtml::uint_ptr hdc, const litehtml::position& pos, bool checked,
                                              bool disabled, const litehtml::clipping* clip) = 0;
    virtual void                draw_radio(litehtml::uint_ptr hdc, const litehtml::position& pos, bool checked,
                                           bool disabled, const litehtml::clipping* clip) = 0;
    virtual litehtml::size      get_checkbox_size() const;
    virtual litehtml::size      get_radio_size() const;

    virtual void                set_caption(const char* caption) = 0;
    virtual void                set_base_url(const char* base_url) = 0;
    virtual void                link(const std::shared_ptr<litehtml::document>& doc, const litehtml::element::ptr& el) = 0;
    virtual void                on_anchor_click(const char* url, const litehtml::element::ptr& el) = 0;
    virtual bool                on_element_click(const litehtml::element::ptr& /*el*/) { return false; };
    virtual void                on_mouse_event(const litehtml::element::ptr& el, litehtml::mouse_event event) = 0;
    virtual void                set_cursor(const char* cursor) = 0;
    virtual void                show_tooltip(const litehtml::element::ptr& element, const litehtml::position& pos,
                                             const std::string& text) {}
    virtual void                close_tooltip(const litehtml::element::ptr& element, const litehtml::position& pos,
                                              const std::string& text) {}
    virtual void                transform_text(std::string& text, litehtml::text_transform tt) = 0;
    virtual void                import_css(std::string& text, const std::string& url, std::string& baseurl) = 0;
    virtual void                get_viewport(litehtml::position& viewport) const = 0;
    virtual litehtml::element::ptr create_element( const char* tag_name,
                                                   const litehtml::string_map& attributes,
                                                   const std::shared_ptr<litehtml::document>& doc) = 0;

    virtual void                get_media_features(litehtml::media_features& media) const = 0;
    virtual void                get_language(std::string& language, std::string& culture) const = 0;
    virtual std::string    resolve_color(const std::string& /*color*/) const { return std::string(); }
    virtual void                split_text(const char* text, const std::function<void(const char*)>& on_word, const std::function<void(const char*)>& on_space);

    virtual void                on_selection_start() {}
    virtual void                on_selection_change() {}
    virtual void                on_selection_end() {}

    virtual void                on_focus_change(const litehtml::element::ptr& el, const char* element_id,
                                                litehtml::control_type type, const litehtml::control_data& data) {}
    virtual void                get_text_data(const litehtml::element::ptr& el, litehtml::text_control_data& data) {}
    virtual void                on_change(const litehtml::element::ptr& el, const char* element_id,
                                          const litehtml::control_data& data) {}
    virtual void                on_submit(const litehtml::form_data& data) {}
    virtual bool                show_select_popup(const litehtml::element::ptr& el, const char* element_id,
                                                  const litehtml::select_control_data& data) { return false; }

protected:
    virtual ~document_container() = default;
};

```

Below is the list of member functions of the interface. Functions marked `= 0` in the class
declaration are required; the others have default implementations and only need to be overridden
when the container supports the corresponding feature.

1. **Font Management**
  - [create_font](#create_font)
  - [delete_font](#delete_font)
  - [text_width](#text_width)
  - [draw_text](#draw_text)
  - [draw_text_shadow](#draw_text_shadow)
  - [pt_to_px](#pt_to_px)
  - [get_default_font_size](#get_default_font_size)
  - [get_default_font_name](#get_default_font_name)

2. **Drawing**
  - [draw_list_marker](#draw_list_marker)
  - [draw_image](#draw_image)
  - [draw_solid_fill](#draw_solid_fill)
  - [draw_linear_gradient](#draw_linear_gradient)
  - [draw_radial_gradient](#draw_radial_gradient)
  - [draw_conic_gradient](#draw_conic_gradient)
  - [draw_borders](#draw_borders)
  - [draw_box_shadow](#draw_box_shadow)
  - [draw_scrollbar](#draw_scrollbar)
  - [start_thumb_drag](#start_thumb_drag)
  - [stop_thumb_drag](#stop_thumb_drag)
  - [push_opacity](#push_opacity)
  - [pop_opacity](#pop_opacity)
  - [push_mask](#push_mask)
  - [pop_mask](#pop_mask)
  - [push_blend](#push_blend)
  - [pop_blend](#pop_blend)
  - [push_transform](#push_transform)
  - [pop_transform](#pop_transform)

3. **Image Handling**
  - [load_image](#load_image)
  - [get_image_size](#get_image_size)
  - [svg_load](#svg_load)
  - [svg_size](#svg_size)
  - [svg_draw](#svg_draw)

4. **HTML Element Interaction**
  - [link](#link)
  - [on_anchor_click](#on_anchor_click)
  - [on_element_click](#on_element_click)
  - [on_mouse_event](#on_mouse_event)
  - [show_tooltip](#show_tooltip)
  - [close_tooltip](#close_tooltip)
  - [on_selection_start](#on_selection_start)
  - [on_selection_change](#on_selection_change)
  - [on_selection_end](#on_selection_end)

5. **CSS and Styling**
  - [import_css](#import_css)
  - [transform_text](#transform_text)
  - [set_cursor](#set_cursor)

6. **Clipping**
  - [clipping](#clipping)

7. **Viewport and Media**
  - [get_viewport](#get_viewport)
  - [get_media_features](#get_media_features)

8. **Custom Elements**
  - [create_element](#create_element)

9. **Localization**
  - [get_language](#get_language)

10. **Miscellaneous**
  - [set_caption](#set_caption)
  - [set_base_url](#set_base_url)
  - [resolve_color](#resolve_color)
  - [split_text](#split_text)

11. **Forms and controls**
  - [on_focus_change](#on_focus_change)
  - [get_text_data](#get_text_data)
  - [on_change](#on_change)
  - [on_submit](#on_submit)
  - [show_select_popup](#show_select_popup)
  - [get_checkbox_size](#get_checkbox_size)
  - [get_radio_size](#get_radio_size)
  - [draw_checkbox](#draw_checkbox)
  - [draw_radio](#draw_radio)
  - [draw_combobox_marker](#draw_combobox_marker)


### create_font

```cpp
virtual litehtml::uint_ptr create_font(const font_description& descr, const document* doc, litehtml::font_metrics* fm);
```

This function called by litehtml to create the font. ```create_font``` returns ```uint_ptr``` that must identify the created font.
Parameters:
* ```const font_description& descr``` - the description of the font. This structure contains the font face name, size, weight and decoration.

```font_description``` definition:
```cpp
struct font_description
{
    std::string             family;
    pixel_t                 size;
    font_style              style;
    int                     weight;
    int                     decoration_line;
    css_length              decoration_thickness;
    text_decoration_style   decoration_style;
    web_color               decoration_color;
    std::string             emphasis_style;
    web_color               emphasis_color;
    int                     emphasis_position;
};
```
* ```family``` - Font family name as described in [CSS specifications](https://developer.mozilla.org/en-US/docs/Web/CSS/font-family). You have to select the proper font.
* ```size``` - Font size in pixels.
* ```style``` - Font style:
    * ```font_style_normal``` - normal font style.
    * ```font_style_italic``` - italic font style.
* ```weight``` - Font weight. Numerical value from 1 to 1000. 400 is the same as normal, and 700 is the same as bold. See [CSS specifications](https://developer.mozilla.org/en-US/docs/Web/CSS/font-weight).
* ```decoration_line``` - one or more flags:
    * ```const unsigned int text_decoration_line_none=0x00;```
    * ```const unsigned int text_decoration_line_underline=0x01;```
    * ```const unsigned int text_decoration_line_line_through=0x02;```
    * ```const unsigned int text_decoration_line_overline=0x04;```
* ```decoration_thickness``` - the thickness of the decoration line in pixels. See predefined values in enum text_decoration_thickness.
* ```decoration_style``` - the style of the decoration line. See enum text_decoration_style.
* ```decoration_color``` - the color of the decoration line.
* ```emphasis_style``` - the emphasis style.
* ```emphasis_color``` - the emphasis color.
* ```emphasis_position``` - the emphasis position.

---
* ```litehtml::font_metrics* fm``` Defines the font metrics. This is the output format so you  have to fill this structure with the font metrics:

```cpp
struct font_metrics
{
    pixel_t font_size;
    pixel_t height;
    pixel_t ascent;
    pixel_t descent;
    pixel_t x_height;
    pixel_t ch_width;
    pixel_t line_height;
    bool    draw_spaces;
    pixel_t sub_shift;
    pixel_t super_shift;
};
```
* ```font_size``` - the font size in pixels. The same as size argument of the create_font function.
* ```height``` - the recommended vertical distance between baselines when setting consecutive lines of text with the font. This is greater than ```ascent+descent``` by a quantity known as the line spacing or external leading. When space is at a premium, most fonts can be set with only a distance of ```ascent+descent``` between lines.
* ```ascent``` - the distance from the baseline to the top of a line of text.
* ```descent``` - the distance from the baseline to the bottom of a line of text.
* ```x_height``` - height of the symbol x.
* ```ch_width``` - width of the symbol 0.
* ```line_height``` - computed line height in pixels, used by the CSS `lh` and `rlh` units.
* ```draw_spaces``` - true to call draw text function for spaces. If false, just use space width without draw.
* ```sub_shift``` - the baseline shift for subscripts.
* ```super_shift``` - the baseline shift for superscripts.

### delete_font
```cpp
virtual void delete_font(uint_ptr hFont);
```

delete the font created in [create_font](#create_font) function

### text_width
```cpp
virtual pixel_t text_width(const char* text, uint_ptr hFont);
```

Returns the text width.

### draw_text
```cpp
virtual void draw_text(uint_ptr hdc, const char* text, const litehtml::draw_text_opt& opt);
```

Draws one text run. The run is described by `draw_text_opt`:

```cpp
struct draw_text_opt
{
    uint_ptr                     font = 0;       // font handle created by create_font
    web_color                    color;          // text color
    position                     pos;            // run box, baseline at the bottom
    const clipping*              clip = nullptr; // clip chain
    std::optional<css_direction> direction;      // resolved bidi direction of the run, unset if unknown
};
```

`direction` is the resolved bidi direction litehtml computed for the run (`css_direction_ltr` or
`css_direction_rtl`). A container that shapes text should shape the run in that direction, so embedded RTL
runs, neutral runs and UAX #9 glyph mirroring (a generated `[` is drawn as `]` in an RTL run) match a
browser. List markers are drawn as runs in the list item's direction, which reorders the neutral `"."`
suffix of ordered list counters in RTL (`.1` instead of `1.`). When `direction` is unset, the container
keeps its own direction detection, as for form control text.

### draw_text_shadow
```cpp
virtual void draw_text_shadow(uint_ptr hdc, const char* text, const litehtml::text_shadow_paint& shadow, const litehtml::draw_text_opt& opt);
```

Draws one `text-shadow` (CSS example: `text-shadow: 2px 2px 4px rgba(0, 0, 0, 0.5);`). This function has a default empty implementation, so containers without shadow support keep working.

litehtml calls this once per shadow, back to front (the first shadow in the CSS list is painted last, on top), before the matching [draw_text](#draw_text) call. `text` and `opt` are the same as for `draw_text` (`opt.color` is unused, the shadow has its own color), and `shadow` holds the shadow in pixels:

```cpp
struct text_shadow_paint
{
    pixel_t   x;      // horizontal offset
    pixel_t   y;      // vertical offset
    pixel_t   blur;   // blur radius (>= 0)
    web_color color;
};
```

A shadow may paint outside `pos`; the container must honour `clip`. Blur is approximated by the container (the Cairo/Pango container uses a triple box blur).

### pt_to_px
```cpp
virtual pixel_t pt_to_px(float pt) const;
```

Convert **points** into **pixels**.

### get_default_font_size
```cpp
virtual pixel_t get_default_font_size() const;
```

Returns the default font size in pixels.

### get_default_font_name
```cpp
virtual const char* get_default_font_name() const;
```

Returns the default font face name.

### draw_list_marker
```cpp
virtual void draw_list_marker(uint_ptr hdc, const litehtml::list_marker& marker, const litehtml::clipping* clip);
```

Draws the list marker. Use the parameter **marker** to find the marker type and position.
`marker.image_id` is an `std::optional<uint_ptr>` containing the ID returned by
[load_image](#load_image) for an image marker. An empty optional means no image;
a contained value of 0 is still an image ID. Retrieve the image by ID, not by URL.

### load_image
```cpp
virtual litehtml::uint_ptr load_image(const std::string& src, const std::string& baseurl, bool redraw_on_ready);
```

Resolve **src** against **baseurl** (or the container's current base URL when
**baseurl** is empty), reserve a container-owned image entry, and return its ID.
Repeated loads of the same resolved URL must reuse the same ID. Always return an
ID, even for invalid URLs, pending downloads, or failed decoding. litehtml stores
and forwards IDs without interpreting their values, including 0.

IDs must remain valid for the container's lifetime. Keep the entry's identity
when its decoded image becomes available; do not use a pending or replaceable
decoded-surface pointer as the ID. The container owns image resources; litehtml
only retains IDs, not the image data.

Loading may be synchronous or delayed. **redraw_on_ready** is true when a redraw
is sufficient, and false when the image's intrinsic dimensions require a new
layout. For shared asynchronous loads, re-layout takes precedence if any caller
passes false. On completion, update the resource associated with the same ID and
notify the host to render/redraw as appropriate. A layout-affecting completion
must also invalidate the cached layout state with
`document::invalidate_layout_cache()` before the next render, because the
document reuses the intrinsic sizes computed by the previous render; see
[Images](using.md#images).

### get_image_size
```cpp
virtual void get_image_size(litehtml::uint_ptr image_id, litehtml::size& sz);
```

Fill **sz** with the width and height of the image identified by **image_id**,
the value previously returned by [load_image](#load_image). Do not resolve URLs
again. For unavailable images, return zero dimensions or the container's
placeholder dimensions; an ID itself does not indicate load success.

### svg_load
```cpp
virtual litehtml::uint_ptr svg_load(const char* svg_code);
```

Called for each inline `<svg>` element. The **svg_code** parameter is the element's source
markup. Parse it and return a non-zero image id, or 0 to leave the element blank. The default
implementation returns 0, so containers that do not support SVG keep working. `svg_load` is
also called for SVG markup added with `document::append_children_from_string`.

### svg_size
```cpp
virtual litehtml::size svg_size(litehtml::uint_ptr svg_id);
```

Return the intrinsic size of the image in CSS pixels. litehtml uses it for replaced-element
sizing exactly like an image size from [get_image_size](#get_image_size).

### svg_draw
```cpp
virtual void svg_draw(litehtml::uint_ptr hdc, litehtml::uint_ptr svg_id, const litehtml::position& pos, const litehtml::web_color& current_color, const litehtml::svg_paint& fill, const litehtml::clipping* clip);
```

Draw the SVG identified by **svg_id** into **pos**. **current_color** is the computed CSS
`color` of the SVG element and should be used to resolve SVG `currentColor` values in the
markup. **fill** is the computed CSS `fill` of the `<svg>` element with `currentColor`
already resolved against the element color: either a color, `svg_paint::paint_none`, or
`svg_paint::paint_url` with the `url()` argument. It belongs to the
root of the image and is inherited by the shapes that don't set their own `fill`, so a container
should replace the root element's fill in the markup with **fill** before parsing or drawing it.
The `fill` presentation attribute of the element is already part of the computed value, so it
must not be applied a second time. A color's alpha is not part of the `fill` the image is parsed
with; apply it as opacity, e.g. through the root's `fill-opacity`. SVG has no
equivalent of `draw_image`'s `background_layer`; the container is responsible for scaling the
document into `pos` and honouring the element's `viewBox`/`preserveAspectRatio`. Apply
**clip** as with the other draw callbacks. A container may treat `svg_draw` as a no-op when it
does not support SVG.

## Draw Background members

There are five functions to draw the background:
* [draw_image](#draw_image) draw the image background. CSS example: ```background: no-repeat url("image.png");```. Also this function is used to draw the ```<img>``` tags.
* [draw_solid_fill](#draw_solid_fill) draw the solid color background. CSS example: ```background-color: #FF0000;```.
* [draw_linear_gradient](#draw_linear_gradient) draw the linear gradient background. CSS example: ```background: linear-gradient(to right, #FF0000, #00FF00);```.
* [draw_radial_gradient](#draw_radial_gradient) draw the radial gradient background. CSS example: ```background: radial-gradient(circle, #FF0000, #00FF00);```.
* [draw_conic_gradient](#draw_conic_gradient) draw the conic gradient background. CSS example: ```background: conic-gradient(#FF0000, #00FF00);```.

All background functions accept the ```background_layer``` parameter. This structure defines the position and size of the background.
The definition of the ```background_layer``` structure:
```cpp
class background_layer
{
public:
    position border_box;
    border_radiuses border_radius;
    position clip_box;
    position origin_box;
    background_attachment attachment;
    background_repeat repeat;
    bool is_root;
}
```
* ```border_box``` - defines the draw boundary. Everything must be drawn inside this rectangle only.
* ```border_radius``` - defines the radius of the border_box.
* ```clip_box``` - defines the clipping rectangle. Works like border_box. Container must set additional clipping.
* ```origin_box``` - defines the origin rectangle.
* ```attachment``` - defines the background attachment:
  * ```background_attachment_fixed``` - fixed background.
  * ```background_attachment_scroll``` - scroll background.
* ```repeat``` - defines the background repeat:
  * ```background_repeat_no_repeat``` - no repeat.
  * ```background_repeat_repeat``` - repeat.
  * ```background_repeat_repeat_x``` - repeat horizontally.
  * ```background_repeat_repeat_y``` - repeat vertically.
* ```is_root``` - is true for a root element. Container can use this flag to apply background to the top window.

The gradient related functions accept the parameter based on the ```background_layer::gradient_base``` structure:
```cpp
class gradient_base
{
public:
    vector<color_point>  color_points;
    color_space_t        color_space       = color_space_none;
    hue_interpolation_t  hue_interpolation = hue_interpolation_none;
};
```
* ```color_points``` - the color points of the gradient. Each point is defined by the color and position.
* ```color_space``` - the color space of the gradient. See enum ```color_space_t```
* ```hue_interpolation``` - the hue interpolation of the gradient. See enum ```hue_interpolation_t```.

### draw_image
```cpp
virtual void draw_image(litehtml::uint_ptr hdc, const background_layer& layer, litehtml::uint_ptr image_id, const litehtml::clipping* clip);
```

Draw the image identified by **image_id**, previously returned by
[load_image](#load_image). The parameter **layer** describes its position and
size. Retrieve the resource by ID without resolving its URL again; unavailable
images may draw nothing or a placeholder. Apply **clip** as with other draw
callbacks. This callback also paints `<input type="image">` images.


### draw_solid_fill
```cpp
virtual void draw_solid_fill(uint_ptr hdc, const background_layer& layer, const web_color& color, const litehtml::clipping* clip);
```

Draw the solid color in the background. The ```layer``` parameter defines the position and size of the rectangle. The ```color``` parameter is the color to fill.

### draw_linear_gradient
```cpp
virtual void draw_linear_gradient(uint_ptr hdc, const background_layer& layer, const background_layer::linear_gradient& gradient, const litehtml::clipping* clip);
```
Draw the linear gradient in the background. The ```layer``` parameter defines the position and size of the rectangle. The ```gradient``` parameter is the gradient to fill.

The definition of the ```background_layer::linear_gradient``` structure:
```cpp
class linear_gradient : public gradient_base
{
public:
    pointF start;
    pointF end;
};
```
* ```start``` - the start point of the gradient.
* ```end``` - the end point of the gradient.

### draw_radial_gradient
```cpp
virtual void draw_radial_gradient(uint_ptr hdc, const background_layer& layer, const background_layer::radial_gradient& gradient, const litehtml::clipping* clip);
```
Draw the radial gradient in the background. The ```layer``` parameter defines the position and size of the rectangle. The ```gradient``` parameter is the gradient to fill.

The definition of the ```background_layer::radial_gradient``` structure:
```cpp
class radial_gradient : public gradient_base
{
public:
    pointF position;
    pointF radius;
};
```
* ```position``` - the center of the gradient.
* ```radius``` - the radius of the gradient.

### draw_conic_gradient
```cpp
virtual void draw_conic_gradient(uint_ptr hdc, const background_layer& layer, const background_layer::conic_gradient& gradient, const litehtml::clipping* clip);
```
Draw the conic gradient in the background. The ```layer``` parameter defines the position and size of the rectangle. The ```gradient``` parameter is the gradient to fill.

The definition of the ```background_layer::conic_gradient``` structure:
```cpp
class conic_gradient : public gradient_base
{
public:
    pointF position;
    float  angle;
    float  radius;
};
```
* ```position``` - the center of the conic gradient
* ```angle``` - the angle of the gradient in degrees, starting from 0 at the top and going clockwise
* ```radius``` - the distance from the center to the farthest corner of the background box

### draw_borders
```cpp
virtual void draw_borders(uint_ptr hdc, const litehtml::borders& borders, const litehtml::position& draw_pos, bool root, const litehtml::clipping* clip);
```

Draw the element borders here. The parameter ```root``` is ```true``` if you have to draw the borders for the root element (usually this is ```<html>```).

### draw_box_shadow
```cpp
virtual void draw_box_shadow(uint_ptr hdc, const litehtml::position& box, const litehtml::border_radiuses& radius, const litehtml::shadow_paint& shadow, const litehtml::clipping* clip);
```

Draws one `box-shadow` (CSS example: `box-shadow: 4px 4px 8px 2px rgba(0, 0, 0, 0.4);`). This function has a default empty implementation, so containers that do not support shadows keep working.

litehtml calls this once per shadow, back to front (the first shadow in the CSS list is painted last, on top). Outset shadows are drawn before the element background; inset shadows are drawn after it and before the borders.

* `box` - the border box for an outset shadow, or the padding box for an inset shadow.
* `radius` - the border radius of `box`.
* `shadow` - the shadow parameters in pixels:

```cpp
struct shadow_paint
{
    pixel_t   x;      // horizontal offset
    pixel_t   y;      // vertical offset
    pixel_t   blur;   // blur radius (>= 0)
    pixel_t   spread;
    web_color color;
    bool      inset;
};
```

An outset shadow is painted outside `box` only: it must be clipped out of the rounded `box` (the area behind the element stays unpainted), while still honouring `clip`. An inset shadow is painted inside `box` and must be clipped to the rounded `box`.

### draw_scrollbar
```cpp
virtual void draw_scrollbar(uint_ptr hdc, litehtml::scrollbar_type type, const litehtml::position& pos,
                            const litehtml::position& thumb_pos, const litehtml::web_color& color_track,
                            const litehtml::web_color& color_thumb, const litehtml::clipping* clip);
```

Draws one overlay scrollbar of an element with `overflow: auto`/`overflow: scroll`. litehtml computes the geometry and the colors (from the `scrollbar-color`, `-litehtml-thin-width` and `-litehtml-default-width` properties) and calls this after the whole document is painted, so the bar overlays the content. This function has a default empty implementation, so containers that do not draw scrollbars keep working.

* `type` - the orientation and style of the bar:

```cpp
enum scrollbar_type
{
    scrollbar_vertical,          // vertical bar with a track
    scrollbar_horizontal,        // horizontal bar with a track
    scrollbar_vertical_thin,     // vertical bar drawn as the thumb only
    scrollbar_horizontal_thin    // horizontal bar drawn as the thumb only
};
```

* `pos` - the track strip rectangle along the edge of the scrollport (the right edge for vertical bars, the left edge of RTL boxes; the bottom edge for horizontal bars).
* `thumb_pos` - the thumb rectangle inside `pos`.
* `color_track`, `color_thumb` - the `scrollbar-color` colors of the element.
* `clip` - the clipping chain to honour, may be `nullptr`. It contains the document clip (when one was passed to `document::draw()`) followed by every ancestor overflow clip that applies to the scroll container and the scrollport's own clip, in the coordinate space of `hdc`. Apply every node of the chain as described under [clipping](#clipping).

The thin types must draw only `thumb_pos`; the other types draw the `pos` track with `color_track` and
then `thumb_pos` with `color_thumb` on top of it. The reference Cairo container fills `pos` as a plain
rectangle spanning the whole strip and draws `thumb_pos` as a rounded pill.

### start_thumb_drag
```cpp
virtual void start_thumb_drag();
```

Called when the user starts dragging a scrollbar thumb. The container must capture the mouse and keep passing every mouse move to [document::on_mouse_over](https://github.com/litehtml/litehtml/blob/master/include/litehtml/document.h) (and the button release to `document::on_lbutton_up`) until [stop_thumb_drag](#stop_thumb_drag) is called, even when the pointer leaves the widget. The default implementation does nothing.

### stop_thumb_drag
```cpp
virtual void stop_thumb_drag();
```

Called when the scrollbar thumb drag ends. The container can release the mouse capture here. The default implementation does nothing.

### push_opacity
```cpp
virtual void push_opacity(uint_ptr hdc, float opacity);
```

Called before drawing everything an element paints (its own background, borders, shadows, markers and its whole subtree) when the element's computed `opacity` is less than `1`. The container must start painting into an isolated surface and composite that surface onto the page with `opacity` when [pop_opacity](#pop_opacity) is called. Calls nest, so an inner layer is composited inside the outer one and the opacities multiply.

The default implementation does nothing, so a container that cannot composite draws such elements fully opaque.

### pop_opacity
```cpp
virtual void pop_opacity(uint_ptr hdc);
```

Ends the layer started by the matching [push_opacity](#push_opacity) call. With Cairo, `push_opacity` maps to `cairo_push_group()` and `pop_opacity` to `cairo_pop_group_to_source()` followed by `cairo_paint_with_alpha()`; see `containers/cairo/container_cairo.cpp`.

`opacity` affects painting only: layout, hit testing and focus are unchanged, and an element with `opacity: 0` can still be focused.

### push_mask
```cpp
virtual void push_mask(uint_ptr hdc, const std::vector<mask_layer>& layers);
```

Called before drawing everything an element paints when its computed `mask-image` has at least one non-`none` layer (https://drafts.csswg.org/css-masking-1/). The container must paint everything drawn between this call and [pop_mask](#pop_mask) into an isolated surface and composite that surface through the given mask layers.

`mask_layer` is defined in `include/litehtml/mask.h` and describes one resolved layer:
* `origin_box` — mask positioning area after `mask-size` and `mask-position` are applied (the mask image box).
* `clip_box` — mask painting area from `mask-clip`; ignored when `no_clip` is true.
* `border_box` — border box of the masked element.
* `repeat` — `mask-repeat` (`background_repeat_*` values).
* `source` — URL image, gradient image, or `none` for a transparent layer.
  For a URL image, `source.image_id` contains the saved opaque ID returned by
  `load_image` (including a possible value of 0). Use it to retrieve the image;
  an empty optional means no image was loaded. `source.url` is source metadata,
  not a resource lookup key. A missing or failed mask image remains transparent
  black.
* `mode` — `mask_mode_alpha`, `mask_mode_luminance` or `mask_mode_match_source` (which is alpha for image sources).
* `composite` — `mask_composite_add`, `mask_composite_subtract`, `mask_composite_intersect` or `mask_composite_exclude`.

Layers are listed topmost first. Each layer's `composite` operator combines it with the layers below it; the bottom layer's operator is ignored. The default implementation does nothing, so a container that cannot composite ignores masks and draws the element unmasked.

### pop_mask
```cpp
virtual void pop_mask(uint_ptr hdc);
```

Ends the layer started by the matching [push_mask](#push_mask) call. With Cairo, `push_mask` maps to `cairo_push_group()`, the layers are rendered to alpha masks and composited, and the element group is painted with `cairo_mask_surface()`; see `containers/cairo/container_cairo.cpp`.

Masking affects painting only: layout, hit testing and focus are unchanged.

### push_blend
```cpp
virtual void push_blend(uint_ptr hdc, mix_blend_mode mode);
```

Called before drawing everything an element paints (its own background, borders, shadows, markers and its whole subtree) when the element's computed `mix-blend-mode` is not `normal` (https://drafts.fxtf.org/compositing-1/#mix-blend-mode). The container must paint everything drawn between this call and [pop_blend](#pop_blend) into an isolated surface, and composite that surface onto what was painted below it using the blend mode **mode**.

`mix_blend_mode` is defined in `include/litehtml/css_values.h`: `mix_blend_mode_multiply`, `mix_blend_mode_screen`, `mix_blend_mode_overlay`, `mix_blend_mode_darken`, `mix_blend_mode_lighten`, `mix_blend_mode_color_dodge`, `mix_blend_mode_color_burn`, `mix_blend_mode_hard_light`, `mix_blend_mode_soft_light`, `mix_blend_mode_difference`, `mix_blend_mode_exclusion`, `mix_blend_mode_hue`, `mix_blend_mode_saturation`, `mix_blend_mode_color`, `mix_blend_mode_luminosity`, `mix_blend_mode_plus_darker` and `mix_blend_mode_plus_lighter` (`mix_blend_mode_normal` is never passed).

An element with a blend mode other than `normal` creates a stacking context. `push_blend` is the outermost layer of the element: it is called before [push_opacity](#push_opacity) and [push_mask](#push_mask), and `pop_blend` after [pop_opacity](#pop_opacity) and [pop_mask](#pop_mask), so the element is masked and made transparent first and then blended. Calls nest: when the element is inside a layer started by an ancestor's `push_opacity`, `push_mask` or `push_blend`, "below it" means what was painted earlier into that layer.

The default implementation does nothing, so a container that cannot blend draws such elements normally. A container that supports only some modes may draw the others normally as well.

### pop_blend
```cpp
virtual void pop_blend(uint_ptr hdc);
```

Ends the layer started by the matching [push_blend](#push_blend) call. With Cairo, `push_blend` maps to `cairo_push_group()` and `pop_blend` to `cairo_pop_group_to_source()` followed by `cairo_paint()` with the Cairo operator of the mode (`CAIRO_OPERATOR_MULTIPLY`, `CAIRO_OPERATOR_SCREEN`, ..., `CAIRO_OPERATOR_HSL_LUMINOSITY`; `CAIRO_OPERATOR_ADD` for `plus-lighter`). Cairo has no operator for `plus-darker`, so such an element is drawn normally; see `containers/cairo/container_cairo.cpp`.

Blending affects painting only: layout, hit testing and focus are unchanged.

### push_transform
```cpp
virtual void push_transform(uint_ptr hdc, const transform_matrix& matrix);
```

Called before drawing everything an element paints (its own backgrounds, borders, shadows, markers
and its whole subtree) when the element's computed `transform` contains a function other than
`translate*` (https://drafts.csswg.org/css-transforms-1/). The container must compose **matrix** with
the current transformation matrix, so everything drawn until [pop_transform](#pop_transform) is
transformed. Pure `translate*` transforms do not call this hook: litehtml applies them to the element
position after layout, so hit testing and clipping follow the moved element.

`push_transform` is the outermost compositing hook: it is called before [push_blend](#push_blend),
[push_opacity](#push_opacity) and [push_mask](#push_mask), and `pop_transform` after their matching
pop calls, so the compositing layers themselves are painted in the transformed coordinate system.
Calls nest for transformed ancestors, and each matrix applies on top of the ones already pushed.

`transform_matrix` is defined in `include/litehtml/transform.h` and is a 2D affine matrix in the
Cairo/CSS convention:

```cpp
struct transform_matrix
{
    double xx = 1.0;
    double yx = 0.0;
    double xy = 0.0;
    double yy = 1.0;
    double x0 = 0.0;
    double y0 = 0.0;
};
```

It maps `(x, y)` to `(xx * x + xy * y + x0, yx * x + yy * y + y0)`. The matrix already includes the
`transform-origin` translation and is expressed in document coordinates; it has no 3D or perspective
component.

The default implementation does nothing, so a container that cannot transform draws such elements
untransformed. Clip regions passed to draw callbacks remain in document coordinates and carry
`clipping::transform_depth()`, the number of transforms that were active when the region was
established. A container that implements `push_transform` must apply every clip region in the
coordinate space of that depth: the coordinates of `clipping::pos()` are not affected by a
descendant's paint transform. Remember the CTM that is active before every push (a simple stack
makes `stack[depth]` the space of each region) and build each clip path under the remembered CTM
of the region's depth, then restore the current CTM (see the [clipping](#clipping) example).

### pop_transform
```cpp
virtual void pop_transform(uint_ptr hdc);
```

Ends the transformation started by the matching [push_transform](#push_transform) call and restores
the drawing state saved by it. With Cairo, `push_transform` maps to `cairo_get_matrix()` (remembering
the CTM for clipping), `cairo_save()`, `cairo_matrix_init()` and `cairo_transform()` with
`(xx, yx, xy, yy, x0, y0)`, and `pop_transform` to `cairo_restore()` and dropping the remembered CTM;
see `containers/cairo/container_cairo.cpp`.

A painted transform affects painting only: layout and hit testing keep using the untransformed box,
and redraw culling is disabled for the transformed element's subtree. Only the pure `translate*` path
moves hit targets.

### set_caption
```cpp
virtual void set_caption(const char* caption);
```

litehtml calls this function with ```<title>``` html tag text. You can use the ```caption``` parameter to set the window caption text into the html page title.

### set_base_url
```cpp
virtual void set_base_url(const char* base_url);
```

litehtml calls this function for the ```<base>``` html tag to set the base url. Save this string for future use in the functions that get the ```baseurl``` parameter.

### link
```cpp
virtual void link(const std::shared_ptr<litehtml::document>& doc, const litehtml::element::ptr& el);
```

This function is used to process the ```<link>``` html tags. Note, litehtml processes the stylesheets references automatically and calls import_css function to load CSS file.

### on_anchor_click
```cpp
virtual void on_anchor_click(const char* url, const litehtml::element::ptr& el);
```

litehtml calls this function on anchor element click. You can open new website or do something other here.

### on_element_click
```cpp
virtual bool on_element_click(const litehtml::element::ptr& el)
```
litehtml calls this function on element click. Return `true` when the click was handled; this stops
propagation to ancestor elements. The default implementation returns `false`, so the click
continues to the parent element's `on_click()`.

### on_mouse_event
```cpp
virtual void on_mouse_event(const litehtml::element::ptr& el, litehtml::mouse_event event);
```
litehtml calls this function on mouse event. The parameter **el** is the element that received the event. The **event** parameter is the type of the event:
- ```mouse_event_enter``` - mouse over the element.
- ```mouse_event_leave``` - mouse leave the element.

### set_cursor
```cpp
virtual void set_cursor(const char* cursor);
```
Define this function to handle the CSS cursor property. litehtml passes `"text"` when the pointer is over selectable
text, unless the element has an explicit CSS `cursor`.

### show_tooltip
```cpp
virtual void show_tooltip(const litehtml::element::ptr& element, const litehtml::position& pos,
                          const std::string& text);
```
Called when the pointer enters an element with advisory information (the global `title` attribute) or moves to
another element with different advisory information. litehtml calls it once per hovered element; moving the pointer
inside the same element does not call it again.

- **element** — the element that carries the `title` attribute providing the tooltip. It is the hovered element or
  its nearest ancestor that has a `title` attribute; an empty `title=""` cancels the inherited value and shows no
  tooltip.
- **text** — the value of that `title` attribute. U+000A LINE FEED characters represent line breaks in the tooltip.
- **pos** — the border box of the element in client (viewport) coordinates. It can be used to keep the tooltip only
  while the pointer is inside the element's area.

The document does not display the tooltip itself: the container decides the delay and presentation (browsers show
the tooltip after the pointer has been stationary for about 0.5 seconds). The default implementation does nothing.

### close_tooltip
```cpp
virtual void close_tooltip(const litehtml::element::ptr& element, const litehtml::position& pos,
                           const std::string& text);
```
Called when the pointer leaves the element that provided the tooltip — when it moves to an element without advisory
information, when the pointer leaves the document, or when a mouse button is pressed. The parameters describe the
tooltip that was shown: the same **element** and **text** as in the matching `show_tooltip` call, and **pos** as the
element's current border box in client (viewport) coordinates. The default implementation does nothing.

### on_selection_start
```cpp
virtual void on_selection_start();
```
Called when a text selection gesture begins on selectable text. The default implementation does nothing.

### on_selection_change
```cpp
virtual void on_selection_change();
```
Called whenever the selected text range changes. The new text can be read with `document::get_selection()`. The default
implementation does nothing.

### on_selection_end
```cpp
virtual void on_selection_end();
```
Called when the selection gesture is finished (the left button is released or the gesture is cancelled). The default
implementation does nothing.

### transform_text
```cpp
virtual void transform_text(std::string& text, litehtml::text_transform tt);
```
Transform the ```text``` parameter according the ```tt``` value:
- ```text_transform_capitalize``` - make the first char upper case.
- ```text_transform_uppercase``` - make all chars upper case.
- ```text_transform_lowercase``` - make all chars lower case.

### import_css
```cpp
virtual void import_css(std::string& text, const std::string& url, std::string& baseurl);
```

litehtml calls this function to load stylesheet. You have to download CSS file referred by **url** and **baseurl** parameters and copy content into **text** parameter. Set **baseurl** to the resolved URL of the loaded stylesheet so relative URLs inside it resolve against the stylesheet rather than the document.

### clipping

Every drawing function receives a ```const litehtml::clipping* clip``` argument instead of the
former ```set_clip```/```del_clip``` pair. It is a non-owning, stack allocated one-way linked list of
clipping regions. Each node describes a rounded rectangle or an unrounded band that clips only one
axis. Use the current drawing bounds on an unclipped axis:

```cpp
class clipping
{
public:
    using apply_func_t = std::function<void(const clipping&)>;

    clipping() = default;
    explicit clipping(const position& pos, const border_radiuses& bdr_radius, const clipping* parent = nullptr,
                      bool clip_x = true, bool clip_y = true, int transform_depth = 0) noexcept;

    const position&        pos() const noexcept;
    const border_radiuses& radius() const noexcept;
    int                    transform_depth() const noexcept;
    const clipping*        parent() const noexcept;
    bool                   clips_x() const noexcept;
    bool                   clips_y() const noexcept;

    // Calls func for every clipping region, innermost first.
    void apply(const apply_func_t& func) const;
    static void apply(const clipping* clip, const apply_func_t& func); // null-safe
};
```

The pointer is ```nullptr``` when nothing has to be clipped. The chain is only valid for the duration
of the draw call. `pos()` and `radius()` are in document coordinates. `transform_depth()` is the
number of transforms that were active (through `push_transform()`) when the region was established:
a transformed child must not distort an ancestor's clip box, while the clip box of a transformed
element must move with that element. A typical implementation clips the Cairo context with every
node of the chain in the coordinate space the container had at that depth:

```cpp
void container::apply_clip(cairo_t* cr, const litehtml::clipping* clip)
{
    litehtml::clipping::apply(clip, [cr, this](const litehtml::clipping& region) {
        // m_ctm_stack is filled in push_transform(): m_ctm_stack[depth] is the CTM that was
        // active when regions of that transform depth were established.
        cairo_matrix_t saved;
        const bool use_snapshot = region.transform_depth() < m_ctm_stack.size();
        if (use_snapshot) {
            cairo_get_matrix(cr, &saved);
            cairo_set_matrix(cr, &m_ctm_stack[region.transform_depth()]);
        }

        const auto& pos = region.pos();
        if (region.clips_x() && region.clips_y()) {
            rounded_rectangle(cr, pos, region.radius());
        } else {
            double left, top, right, bottom;
            cairo_clip_extents(cr, &left, &top, &right, &bottom);
            cairo_new_path(cr);
            cairo_rectangle(cr, region.clips_x() ? pos.x.value() : left, region.clips_y() ? pos.y.value() : top,
                            region.clips_x() ? pos.width.value() : right - left,
                            region.clips_y() ? pos.height.value() : bottom - top);
        }
        cairo_clip(cr);

        if (use_snapshot) {
            cairo_set_matrix(cr, &saved);
        }
    });
}
```

Do not use `cairo_save()`/`cairo_restore()` around the temporary matrix change: restoring the Cairo
state also restores the clip. `cairo_set_matrix()` restores the CTM without removing the clip, which
Cairo stores in device space. A container that does not implement `push_transform()` never fills
the stack, so every region is applied in the current CTM as before.

Note that litehtml already accounts for CSS overflow and containing block rules: an element with
```position:absolute``` is not clipped by the overflow of ancestors between it and its containing
block, and a ```position:fixed``` element is not clipped by ancestors at all.

### get_viewport
```cpp
virtual void get_viewport(litehtml::position& viewport) const;
```

Fill the parameter **viewport** with the viewport position and size. Usually this is the size of the client rectangle of the window where you want to draw html.

### create_element
```cpp
virtual litehtml::element::ptr create_element(const char* tag_name,
                                              const litehtml::string_map& attributes,
                                              const std::shared_ptr<litehtml::document>& doc);
```

Using this function, you can process custom tags. Just make your own ```litehtml::element``` and return it from this function. Parameter ```tag_name``` is the HTML tag (a, p, table etc.); ```attributes``` is the map of the element's attributes, and ```doc``` is the owning document.

### get_media_features
```cpp
virtual void get_media_features(litehtml::media_features& media) const
```

Fill the ```media``` with the parameters of media where you render HTML. litehtml process stylesheets using the media features. Call ```document::media_changed``` function when any media feature is changed (for example user is changed the window size).

The definition of the ```media_features``` structure:
```cpp
struct media_features
{
    media_type    type;
    pixel_t       width;
    pixel_t       height;
    pixel_t       device_width;
    pixel_t       device_height;
    int           color;
    int           color_index;
    int           monochrome;
    pixel_t       resolution;
    media_hover   hover;
    media_hover   any_hover;
    media_pointer pointer;
    media_pointer any_pointer;
};
```
* ```type``` - the type of the media. See enum ```media_type```.
* ```width``` - (pixels) For continuous media, this is the width of the viewport including the size of a rendered scroll bar (if any). For paged media, this is the width of the page box.
* ```height``` - (pixels) The height of the targeted display area of the output device. For continuous media, this is the height of the viewport including the size of a rendered scroll bar (if any). For paged media, this is the height of the page box.
* ```device_width``` - (pixels) The width of the rendering surface of the output device. For continuous media, this is the width of the screen. For paged media, this is the width of the page sheet size.
* ```device_height``` - (pixels) The height of the rendering surface of the output device. For continuous media, this is the height of the screen. For paged media, this is the height of the page sheet size.
* ```color``` - The number of bits per color component of the output device. If the device is not a color device, the value is zero.
* ```color_index``` - The number of entries in the color lookup table of the output device. If the device does not use a color lookup table, the value is zero.
* ```monochrome``` - The number of bits per pixel in a monochrome frame buffer. If the device is not a monochrome device, the output device value will be 0.
* ```resolution``` - The resolution of the output device (in DPI).
* ```hover``` - Whether the primary pointing device can hover. See enum ```media_hover``` (```media_hover_none``` or ```media_hover_hover```). Defaults to ```media_hover_none```, so set it to ```media_hover_hover``` for devices with a mouse or trackpad, otherwise ```@media (hover:hover)``` blocks are ignored.
* ```any_hover``` - Same as ```hover```, but for any pointing device.
* ```pointer``` - The accuracy of the primary pointing device. See enum ```media_pointer``` (```media_pointer_none```, ```media_pointer_coarse``` or ```media_pointer_fine```).
* ```any_pointer``` - Same as ```pointer```, but for any pointing device.

### get_language
```cpp
virtual void get_language(std::string& language, std::string& culture) const;
```

Fill the **language** and **culture** parameters with the language and culture of the user. This is used to process the ```lang``` attribute of the HTML tags.

### resolve_color
```cpp
virtual std::string resolve_color(const std::string& color) const;
```
Resolve the color name to the color value. For example, ```red``` will be resolved to ```#FF0000```. If you don't need this, just return the empty string.

**Note**: The standard colors are resolved in the litehtml library. You can use the ```resolve_color``` function to resolve the custom colors.

### split_text
```cpp
virtual void split_text(const char* text, const std::function<void(const char*)>& on_word, const std::function<void(const char*)>& on_space);
```
This function is used to split the text into words and spaces. The ```text``` parameter is the text to split. The ```on_word``` and ```on_space``` parameters are the functions to call for each word and space respectively. The functions are called with the pointer to the word or space.

**Note**: The default implementation splits the text with this condition:
```cpp
if (c <= ' ' && (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'))
```

## Forms and controls

litehtml implements `<form>`, `<input>` (button, checkbox, hidden, image, number, password, radio, reset,
search, submit and text), `<textarea>`, `<select>`, `<option>`, `<optgroup>`, `<label>`, `<fieldset>`,
`<legend>`, `<button>`, `<details>` and `<summary>`.

A `<button>` lays out its text and child elements as normal content, with an independent formatting
context and centered content by default. Flex/grid display uses the corresponding layout engine.
The container receives ordinary [draw_text](#draw_text) calls for its text runs, not a flattened
control label. An empty button displays no default Submit/Reset text; its `value` attribute is only
used for submission. Button-like inputs retain their label-based rendering.
Interactive descendants are not allowed by the HTML specification, but a button tree that
contains them is still laid out rather than rejected.

A `<fieldset>` establishes an independent formatting context and is blockified per the HTML
standard, so floated descendants contribute to its auto height.

A `<details>` hides its direct element children other than the first `<summary>` while closed.
Clicking the first `<summary>` toggles the `open` attribute and reflows the document; no container
callback is needed. The native disclosure marker and keyboard activation are not implemented.

The callbacks below have default implementations, so existing containers keep working. A container
that supports form controls should implement them. The select combobox marker and the full native
checkbox/radio controls are drawn by the container through [draw_combobox_marker](#draw_combobox_marker),
[draw_checkbox](#draw_checkbox) and [draw_radio](#draw_radio), which are required. Checkbox/radio draw
callbacks are called only for `appearance: auto`; `appearance: none` uses CSS styling instead.

```cpp
struct text_control_data
{
    std::string text;
    size_t      caret           = 0; // byte offset into text
    size_t      selection_start = 0;
    size_t      selection_end   = 0;
    bool        caret_visible   = true;
};

struct select_option_data
{
    std::string value;
    std::string label;
    int         index    = -1; // document order index of the option
    bool        disabled = false;
    bool        selected = false;
};

struct select_group_data
{
    std::string                     label; // empty for ungrouped options
    bool                            disabled = false;
    std::vector<select_option_data> options;
};

struct select_control_data
{
    std::vector<select_group_data> groups;
    bool                           multiple = false;
    int                            size     = 1;
};

using control_data = std::variant<std::monostate, bool, text_control_data, select_control_data>;
```

### on_focus_change
```cpp
virtual void on_focus_change(const litehtml::element::ptr& el, const char* element_id,
                             litehtml::control_type type, const litehtml::control_data& data);
```
Called when the focused element changes. `el` is `nullptr` when the focus is removed and `element_id`
is `nullptr` when the element has no `id` attribute. `type` is `control_type::none` for non-control
elements. The `data` payload is:

* `bool` for checkbox and radio,
* `text_control_data` for text, number, password, search and textarea,
* `select_control_data` for select.

The container usually starts native editing or remembers the control state in this function.

### get_text_data
```cpp
virtual void get_text_data(const litehtml::element::ptr& el, litehtml::text_control_data& data);
```
Called by text controls while drawing and while collecting form values. The control fills `data` with
its cached state first, so a container that does not implement editing can leave the function empty.
A container that owns the editing state replaces `data` with its current text, caret and selection.
The control draws the resulting text, selection and caret.

### on_change
```cpp
virtual void on_change(const litehtml::element::ptr& el, const char* element_id,
                       const litehtml::control_data& data);
```
Called when a value changes, not when only the caret moves. The payload follows `on_focus_change`.
`on_change` is reported for checkbox, radio, number, password, search, text, textarea and select.

### on_submit
```cpp
virtual void on_submit(const litehtml::form_data& data);
```
Called when a form is submitted by a submit button, an image button or the Enter key. `form_data`
contains `id`, `action`, `method`, `target`, `enctype` and the ordered `fields` (name/value pairs)
of all successful controls. The container resolves relative actions and performs the request.

### show_select_popup
```cpp
virtual bool show_select_popup(const litehtml::element::ptr& el, const char* element_id,
                               const litehtml::select_control_data& data);
```
Called when the user activates a one-line select (dropdown). Return `true` when a popup was shown. The
container applies the chosen item by calling `document::update_focused` with the updated
`select_control_data` (the `selected` flags changed).

Listbox selects (`multiple` or `size > 1`) are drawn and selected inline by litehtml; they do not call this
function.

### get_checkbox_size
```cpp
virtual litehtml::size get_checkbox_size() const;
```
Returns the default intrinsic size of a checkbox when its CSS width/height is `auto`. The default
implementation returns `{13_px, 13_px}`. A CSS-defined width or height overrides the corresponding
default dimension independently.

### get_radio_size
```cpp
virtual litehtml::size get_radio_size() const;
```
Returns the default intrinsic size of a radio when its CSS width/height is `auto`. The default
implementation returns `{13_px, 13_px}`. A CSS-defined width or height overrides the corresponding
default dimension independently.

### draw_checkbox
```cpp
virtual void draw_checkbox(litehtml::uint_ptr hdc, const litehtml::position& pos,
                           bool checked, bool disabled, const litehtml::clipping* clip);
```
Draws the complete checkbox control for an `appearance: auto` input. `pos` is the control's CSS
border box; when it is not square, the container must center a square of the smaller side inside
`pos` before painting (matching native control painting). `checked` and `disabled` carry the
control state. Do not draw a checkbox for `appearance: none`; litehtml does not call this callback
then, and the control is styled entirely through CSS. Keep the painting inside `pos` and honour
`clip`.

### draw_radio
```cpp
virtual void draw_radio(litehtml::uint_ptr hdc, const litehtml::position& pos,
                        bool checked, bool disabled, const litehtml::clipping* clip);
```
Draws the complete radio control for an `appearance: auto` input. `pos` is the control's CSS
border box; when it is not square, the container must center a circle of the smaller side inside
`pos` before painting. `checked` and `disabled` carry the control state. As with
[draw_checkbox](#draw_checkbox), it is not called for `appearance: none`, and the whole control is
painted inside `pos` honouring `clip`.

### draw_combobox_marker
```cpp
virtual void draw_combobox_marker(litehtml::uint_ptr hdc, const litehtml::position& pos,
                                  const litehtml::web_color& color, const litehtml::clipping* clip);
```
Draw the dropdown marker of a one-line select (a down-pointing chevron) inside `pos` using `color`.
litehtml calls it after drawing the control background, borders and text. It is not called when
the select computes to `appearance: none`; the selected text then uses the full content width. The
marker rectangle is anchored to the select's padding-box right edge and centred in its border box,
independent of author padding. Draw the marker as a shape, not as a font glyph: the control font
may not contain the arrow character. Keep the stroke inside `pos` (inset the path by half of the
stroke width) and honour `clip`.

### Updating a control from the container

When the user edits a control, the container updates the state and reports it back:
```cpp
bool litehtml::document::update_focused(const litehtml::control_data& data,
                                        const std::function<void(const litehtml::position&)>& redraw_box);
```
The document forwards the data to the focused element, applies style changes (for example
`:checked`) and calls `redraw_box` for the focused control.
