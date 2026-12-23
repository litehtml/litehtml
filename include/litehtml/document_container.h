#ifndef LITEHTML_DOCUMENT_CONTAINER_H
#define LITEHTML_DOCUMENT_CONTAINER_H

#include "types.h"
#include "web_color.h"
#include "background.h"
#include "borders.h"
#include "box_shadow.h"
#include "transform.h"
#include "clipping.h"
#include "controls.h"
#include "element.h"
#include "font_description.h"
#include "mask.h"
#include "svg_paint.h"
#include <memory>
#include <functional>
#include <optional>

namespace litehtml
{
    struct list_marker
    {
        std::optional<uint_ptr> image_id;
        list_style_type         marker_type;
        web_color               color;
        position                pos;
        int                     index;
        uint_ptr                font;
    };

    // Options of one text drawing call. `direction` holds the resolved bidi direction of the run; it is
    // unset when litehtml has no resolved direction for the run and the container detects it on its own.
    struct draw_text_opt
    {
        uint_ptr                     font = 0;
        web_color                    color;
        position                     pos;
        const clipping*              clip = nullptr;
        std::optional<css_direction> direction;
    };

    enum mouse_event
    {
        mouse_event_enter,
        mouse_event_leave,
    };

    // Orientation and style of an overlay scrollbar, see document_container::draw_scrollbar().
    enum scrollbar_type
    {
        scrollbar_vertical,
        scrollbar_horizontal,
        scrollbar_vertical_thin,
        scrollbar_horizontal_thin
    };

    // call back interface to draw text, images and other elements
    class document_container
    {
      public:
        virtual litehtml::uint_ptr create_font(const font_description& descr, const document* doc,
                                               litehtml::font_metrics* fm)                                       = 0;
        virtual void               delete_font(litehtml::uint_ptr hFont)                                         = 0;
        virtual pixel_t            text_width(const char* text, litehtml::uint_ptr hFont)                        = 0;
        virtual void               draw_text(litehtml::uint_ptr hdc, const char* text,
                                             const litehtml::draw_text_opt& opt)                                 = 0;
        // Draws one text shadow behind text. Default no-op for containers without shadow support.
        virtual void draw_text_shadow(litehtml::uint_ptr /*hdc*/, const char* /*text*/,
                                      const litehtml::text_shadow_paint& /*shadow*/,
                                      const litehtml::draw_text_opt& /*opt*/)
        {
        }
        virtual pixel_t            pt_to_px(float pt) const                                                      = 0;
        virtual pixel_t            get_default_font_size() const                                                 = 0;
        virtual const char*        get_default_font_name() const                                                 = 0;
        virtual void               draw_list_marker(litehtml::uint_ptr hdc, const litehtml::list_marker& marker,
                                                    const litehtml::clipping* clip)                              = 0;
        virtual litehtml::uint_ptr load_image(const std::string& src, const std::string& baseurl,
                                              bool redraw_on_ready)                                              = 0;
        virtual void               get_image_size(litehtml::uint_ptr image_id, litehtml::size& sz)               = 0;
        virtual void draw_image(litehtml::uint_ptr hdc, const background_layer& layer, litehtml::uint_ptr image_id,
                                const litehtml::clipping* clip)                                                  = 0;
        virtual void draw_solid_fill(litehtml::uint_ptr hdc, const background_layer& layer, const web_color& color,
                                     const litehtml::clipping* clip)                                             = 0;
        virtual void draw_linear_gradient(litehtml::uint_ptr hdc, const background_layer& layer,
                                          const background_layer::linear_gradient& gradient,
                                          const litehtml::clipping*                clip)                         = 0;
        virtual void draw_radial_gradient(litehtml::uint_ptr hdc, const background_layer& layer,
                                          const background_layer::radial_gradient& gradient,
                                          const litehtml::clipping*                clip)                         = 0;
        virtual void draw_conic_gradient(litehtml::uint_ptr hdc, const background_layer& layer,
                                         const background_layer::conic_gradient& gradient,
                                         const litehtml::clipping*               clip)                           = 0;
        virtual void draw_borders(litehtml::uint_ptr hdc, const litehtml::borders& borders,
                                  const litehtml::position& draw_pos, bool root, const litehtml::clipping* clip) = 0;

        // Draws one overlay scrollbar. `pos` is the track strip rectangle along the edge of the
        // scrollport, `thumb_pos` is the thumb rectangle inside it. The thin types draw the thumb
        // only; the other types draw the track with color_track and the thumb with color_thumb on
        // top of it. Both rectangles are in the coordinate space of hdc and must honour `clip`.
        virtual void draw_scrollbar(litehtml::uint_ptr /*hdc*/, litehtml::scrollbar_type /*type*/,
                                    const litehtml::position& /*pos*/, const litehtml::position& /*thumb_pos*/,
                                    const litehtml::web_color& /*color_track*/,
                                    const litehtml::web_color& /*color_thumb*/, const litehtml::clipping* /*clip*/)
        {
        }

        // The document starts and stops dragging a scrollbar thumb. On start_thumb_drag() the
        // container must capture the mouse and keep passing every mouse move to
        // document::on_mouse_over() until stop_thumb_drag() is called.
        virtual void start_thumb_drag() {}
        virtual void stop_thumb_drag() {}

        // Draws one box shadow. `box` is the border box for outset shadows and the padding box for
        // inset shadows; `radius` is the border radius of that box. `shadow` holds pixel offsets.
        // An outset shadow paints outside the rounded `box` only and must be clipped out of it;
        // an inset shadow paints inside the rounded `box`. Both must honour `clip`.
        virtual void draw_box_shadow(litehtml::uint_ptr /*hdc*/, const litehtml::position& /*box*/,
                                     const litehtml::border_radiuses& /*radius*/,
                                     const litehtml::shadow_paint& /*shadow*/, const litehtml::clipping* /*clip*/)
        {
        }

        // Opacity compositing (https://drafts.csswg.org/css-color-4/#propdef-opacity). litehtml
        // calls push_opacity() before drawing everything an element paints (its own box and its
        // whole subtree) when the computed opacity is less than 1, and pop_opacity() after it.
        // The container must paint everything drawn between the two calls into an isolated surface
        // and composite that surface onto the page with the given opacity. Calls nest, so nested
        // layers multiply. A container that cannot composite may ignore both calls; such elements
        // are then drawn fully opaque. Opacity never affects layout, hit testing or focus.
        virtual void push_opacity(litehtml::uint_ptr /*hdc*/, float /*opacity*/) {}
        virtual void pop_opacity(litehtml::uint_ptr /*hdc*/) {}

        // CSS masking (https://drafts.csswg.org/css-masking-1/). litehtml calls push_mask() before
        // drawing everything an element paints (its own box and its whole subtree) when the
        // computed mask has at least one non-none layer, and pop_mask() after it. The container
        // must paint everything drawn between the two calls into an isolated surface and composite
        // that surface through the given mask layers. Layers are ordered from the topmost layer to
        // the bottom one; each layer's composite operator combines it with the layers below it (the
        // bottom layer's operator is ignored). A container that cannot composite masks may ignore
        // both calls; masked elements are then drawn unmasked. Masking never affects layout, hit
        // testing or focus.
        virtual void push_mask(litehtml::uint_ptr /*hdc*/, const std::vector<mask_layer>& /*layers*/) {}
        virtual void pop_mask(litehtml::uint_ptr /*hdc*/) {}

        // Blending (https://drafts.fxtf.org/compositing-1/#mix-blend-mode). litehtml calls
        // push_blend() before drawing everything an element paints (its own box and its whole
        // subtree, after its opacity and mask are applied) when its mix-blend-mode is not normal,
        // and pop_blend() after it. The container must paint everything drawn between the two
        // calls into an isolated surface and composite that surface onto what is below it with the
        // given blend mode. Calls nest. A container that cannot blend may ignore both calls; such
        // elements are then drawn normally. Blending never affects layout, hit testing or focus.
        virtual void push_blend(litehtml::uint_ptr /*hdc*/, litehtml::mix_blend_mode /*mode*/) {}
        virtual void pop_blend(litehtml::uint_ptr /*hdc*/) {}

        // 2D CSS transforms (https://drafts.csswg.org/css-transforms-1/). litehtml calls push_transform()
        // before drawing a transformed element and its stacking context subtree, and pop_transform() after.
        virtual void push_transform(litehtml::uint_ptr /*hdc*/, const litehtml::transform_matrix& /*matrix*/) {}
        virtual void pop_transform(litehtml::uint_ptr /*hdc*/) {}

        // Draw the dropdown marker of a one-line select (a down-pointing chevron) inside pos.
        virtual void draw_combobox_marker(litehtml::uint_ptr hdc, const litehtml::position& pos,
                                          const litehtml::web_color& color, const litehtml::clipping* clip) = 0;
        // Draw a checkbox control inside pos. pos is the control's CSS border box; when the
        // control is stretched, the container must center a square of the smaller side inside
        // pos before painting. Called only when the checkbox computes to appearance:auto.
        virtual void draw_checkbox(litehtml::uint_ptr hdc, const litehtml::position& pos, bool checked, bool disabled,
                                   const litehtml::clipping* clip) = 0;
        // Draw a radio control inside pos. pos is the control's CSS border box; when the
        // control is stretched, the container must center a circle of the smaller side inside
        // pos before painting. Called only when the radio computes to appearance:auto.
        virtual void draw_radio(litehtml::uint_ptr hdc, const litehtml::position& pos, bool checked, bool disabled,
                                const litehtml::clipping* clip) = 0;

        // Default intrinsic sizes used for checkbox/radio controls when their CSS width/height
        // is auto. Containers may override these to match their platform theme.
        virtual litehtml::size get_checkbox_size() const
        {
            return {13_px, 13_px};
        }
        virtual litehtml::size get_radio_size() const
        {
            return {13_px, 13_px};
        }

        virtual void set_caption(const char* caption)                                                       = 0;
        virtual void set_base_url(const char* base_url)                                                     = 0;
        virtual void link(const std::shared_ptr<litehtml::document>& doc, const litehtml::element::ptr& el) = 0;
        virtual void on_anchor_click(const char* url, const litehtml::element::ptr& el)                     = 0;
        virtual bool on_element_click(const litehtml::element::ptr& /*el*/)
        {
            return false;
        };
        virtual void on_mouse_event(const litehtml::element::ptr& el, litehtml::mouse_event event)    = 0;
        virtual void set_cursor(const char* cursor)                                                   = 0;

        // Tooltips for the global title attribute (https://html.spec.whatwg.org/multipage/dom.html#the-title-attribute).
        // show_tooltip() is called once when the pointer enters an element with advisory information
        // (or moves to another element with different advisory information); the element is the one
        // that carries the resolved title attribute and text is its value, with U+000A LINE FEED
        // characters representing line breaks. close_tooltip() is called when the pointer leaves
        // that element. pos is the element's border box in client (viewport) coordinates. Containers
        // that do not show tooltips can keep the default empty implementations.
        virtual void show_tooltip(const litehtml::element::ptr& /*element*/, const litehtml::position& /*pos*/,
                                  const std::string& /*text*/)
        {
        }
        virtual void close_tooltip(const litehtml::element::ptr& /*element*/, const litehtml::position& /*pos*/,
                                   const std::string& /*text*/)
        {
        }
        virtual void transform_text(std::string& text, litehtml::text_transform tt)                   = 0;
        virtual void import_css(std::string& text, const std::string& url, std::string& baseurl)      = 0;
        virtual void get_viewport(litehtml::position& viewport) const                                 = 0;
        virtual litehtml::element::ptr create_element(const char* tag_name, const litehtml::string_map& attributes,
                                                      const std::shared_ptr<litehtml::document>& doc) = 0;

        virtual void        get_media_features(litehtml::media_features& media) const       = 0;
        virtual void        get_language(std::string& language, std::string& culture) const = 0;
        virtual std::string resolve_color(const std::string& /*color*/) const
        {
            return {};
        }
        virtual void split_text(const char* text, const std::function<void(const char*)>& on_word,
                                const std::function<void(const char*)>& on_space);

        // Text selection. litehtml calls on_selection_start when a selection gesture begins on
        // selectable text, on_selection_change whenever the selected range changes, and
        // on_selection_end when the gesture is finished (the mouse button is released or the
        // gesture is cancelled). document::get_selection() returns the selected text. Containers
        // that do not need these notifications can keep the default empty implementations.
        virtual void on_selection_start() {}
        virtual void on_selection_change() {}
        virtual void on_selection_end() {}

        // Form controls integration. All of these functions have default implementations, so
        // containers that do not support controls keep working.

        // Called when the focused element changes. el is nullptr when the focus is removed.
        // element_id is nullptr when the element has no id attribute. control_data contains the
        // current state of the control: bool for checkbox/radio, text_control_data for text-like
        // controls, select_control_data for select and monostate for other elements.
        virtual void on_focus_change(const litehtml::element::ptr& /*el*/, const char* /*element_id*/,
                                     litehtml::control_type /*type*/, const litehtml::control_data& /*data*/)
        {
        }

        // Lets the container provide the authoritative text state of a text-like control. The
        // control fills data with its cached state before the call; the container may replace it.
        virtual void get_text_data(const litehtml::element::ptr& /*el*/, litehtml::text_control_data& /*data*/) {}

        // Called when the value of a control changes (not when only the caret moves). The payload is
        // bool for checkbox/radio, text_control_data for text-like controls and select_control_data
        // for select.
        virtual void on_change(const litehtml::element::ptr& /*el*/, const char* /*element_id*/,
                               const litehtml::control_data& /*data*/)
        {
        }

        // Called when a form is submitted.
        virtual void on_submit(const litehtml::form_data& /*data*/) {}

        // Requests the container to show the option list of a one-line select (dropdown). Listbox selects
        // (multiple or size > 1) are rendered inline and select their rows directly, so they never call this.
        // Returns true when the popup was shown; the container applies the chosen item with
        // document::update_focused.
        virtual bool show_select_popup(const litehtml::element::ptr& /*el*/, const char* /*element_id*/,
                                       const litehtml::select_control_data& /*data*/)
        {
            return false;
        }

        // Inline SVG images (<svg> elements). litehtml passes the SVG source to svg_load(), which parses it
        // and returns an opaque image id (0 on failure). svg_size() returns the intrinsic size in CSS pixels;
        // svg_draw() paints the image scaled into pos. current_color is the computed CSS color of the element
        // and should be used to resolve SVG currentColor values in the markup. fill is the computed CSS fill
        // of the <svg> element with currentColor already resolved against current_color; it applies to the
        // root of the image and is inherited by the shapes that don't specify their own fill (use it to
        // override the root fill of the markup). A container that does not implement these callbacks leaves
        // inline SVG elements blank.
        virtual uint_ptr svg_load(const char* /*svg_code*/)
        {
            return 0;
        }
        virtual litehtml::size svg_size(uint_ptr /*svg_id*/)
        {
            return {};
        }
        virtual void svg_draw(uint_ptr /*hdc*/, uint_ptr /*svg_id*/, const litehtml::position& /*pos*/,
                              const litehtml::web_color& /*current_color*/, const litehtml::svg_paint& /*fill*/,
                              const litehtml::clipping* /*clip*/)
        {
        }

      protected:
        virtual ~document_container() = default;
    };
} // namespace litehtml

#endif // LITEHTML_DOCUMENT_CONTAINER_H
