#ifndef LITEHTML_DOCUMENT_H
#define LITEHTML_DOCUMENT_H

#include "stylesheet.h"
#include "encodings.h"
#include "font_description.h"
#include "master_css.h"
#include "controls.h"
#include "types.h"

#include <functional>
#include <optional>
#include <unordered_set>
#include <vector>

using GumboOutput = struct GumboInternalOutput;

namespace litehtml
{
    struct css_text
    {
        using vector = std::vector<css_text>;

        std::string text;
        std::string baseurl;
        std::string media;
        std::string url; // source URL of a linked stylesheet; empty for inline styles

        css_text() = default;

        css_text(const char* txt, const char* base_url, const char* media_str, const char* src_url = nullptr) :
            text(txt ? txt : ""),
            baseurl(base_url ? base_url : ""),
            media(media_str ? media_str : ""),
            url(src_url ? src_url : "")
        {
        }
    };

    class dumper
    {
      public:
        virtual ~dumper()                                                        = default;
        virtual void begin_node(const std::string& descr)                        = 0;
        virtual void end_node()                                                  = 0;
        virtual void begin_attrs_group(const std::string& descr)                 = 0;
        virtual void end_attrs_group()                                           = 0;
        virtual void add_attr(const std::string& name, const std::string& value) = 0;
    };

    class html_tag;
    class render_item;
    class css_properties;
    struct styles_update;

    class document : public std::enable_shared_from_this<document>
    {
      public:
        using ptr      = std::shared_ptr<document>;
        using weak_ptr = std::weak_ptr<document>;

      private:
        std::shared_ptr<element>      m_root;
        std::shared_ptr<render_item>  m_root_render;
        document_container*           m_container;
        fonts_map                     m_fonts;
        css_text::vector              m_css;
        litehtml::css                 m_styles;
        litehtml::web_color           m_def_color;
        std::shared_ptr<const litehtml::css> m_master_css;
        std::shared_ptr<const litehtml::css> m_user_css;
        litehtml::size                m_size;
        std::optional<pixel_t>        m_render_width;
        position::vector              m_fixed_boxes;
        std::shared_ptr<element>      m_over_element;
        std::shared_ptr<element>      m_active_element;
        std::weak_ptr<element>        m_focused_element;
        // Element carrying the title attribute currently shown as a tooltip (the hovered element
        // or its nearest ancestor with a title) and the tooltip text; empty when no tooltip is
        // active.
        std::shared_ptr<element>      m_tooltip_element;
        std::string                   m_tooltip_text;
        // Overlay scrollbars: the scroll container under the pointer shows thin bars; the bar
        // whose strip contains the pointer (or whose thumb is being dragged) shows the default
        // style with a track while the other axis stays thin.
        std::weak_ptr<element> m_scroll_over_el;
        // Scrollable overflow container that keyboard scrolling targets. Set by clicks inside a
        // scrollable element and by focus moving into one; cleared when a click or focus lands
        // outside every scrollable container.
        std::weak_ptr<element>        m_current_scroll_el;
        bool                   m_scrollbar_default  = false;
        bool                   m_scrollbar_vertical = false;
        bool                   m_thumb_dragging     = false;
        bool                   m_drag_vertical      = false;
        std::weak_ptr<element> m_drag_scroll_el;
        pixel_t                m_drag_grab_offset = 0_px;
        media_query_list_list::vector m_media_lists;
        media_features                m_media;
        std::string                   m_lang;
        std::string                   m_culture;
        std::string                   m_text;
        document_mode                 m_mode              = no_quirks_mode;
        bool                          m_finalized         = false;
        bool                          m_focus_visible     = false;
        bool                          m_redraw_requested  = false;
        uint64_t                      m_layout_generation = 0;

        // Cached state of the last render. The intrinsic sizes depend only on the computed styles,
        // the text, the font metrics and the dimensions of the loaded images, not on the render
        // width, so the whole-tree walk that recomputes them runs only after the styles, the DOM,
        // the media, the fonts or the available images changed.
        bool m_intrinsic_sizes_valid = false;
        // Layout feature flags, maintained while the intrinsic sizes are recomputed: they let
        // render() skip the post-layout passes that would otherwise walk the tree for nothing.
        bool m_has_transforms  = false;
        bool m_has_fixed_boxes = false;
        // Non-zero translations are part of m_pos after a render with transforms.
        bool m_translations_applied = false;
        // Number of container paint transforms currently active while drawing. It is updated by
        // render_item::draw_element_layer around push_transform()/pop_transform() and is copied
        // into clipping regions so a container can clip in the establishing element's coordinate space.
        int m_paint_transform_depth = 0;
        // Bumped by every change that can affect the layout, the bounds or the drawing order.
        uint64_t m_state_generation = 0;
        // Inputs and result of the last successful render, used by render_if_needed().
        struct render_state
        {
            pixel_t  width           = 0;
            pixel_t  viewport_height = 0;
            uint64_t generation      = 0;
            pixel_t  result          = 0;
            bool     valid           = false;
        };
        render_state m_last_render;

        // Text selection. A word is an el_text element that is neither a space nor a break.
        std::weak_ptr<element> m_sel_anchor;              // word where the current gesture started
        std::weak_ptr<element> m_sel_start;               // first word of the selection in document order
        std::weak_ptr<element> m_sel_end;                 // last word of the selection in document order
        bool                   m_sel_gesture     = false; // left button is down and selecting
        bool                   m_allow_selection = true;  // selection is enabled by default
        // Text and space elements that belong to the selection; rebuilt when the range changes.
        std::unordered_set<const element*> m_selected_text;
        // Universal ::selection declarations (::selection, *::selection), collected from the
        // stylesheets once so the default rule does not allocate a style object per element.
        style                m_selection_style;
        css_selector::vector m_selection_selectors;

      public:
        document(document_container* objContainer);
        virtual ~document();

        document_container* container() const
        {
            return m_container;
        }
        document_mode mode() const
        {
            return m_mode;
        }
        uint64_t layout_generation() const
        {
            return m_layout_generation;
        }
        uint_ptr get_font(const font_description& descr, font_metrics* fm);
        pixel_t  render(pixel_t max_width, render_type rt = render_all);
        // Like render(), but returns the previous result when nothing that affects the layout changed
        // since the last render: same render width, same viewport height and no style, DOM, media or
        // font change. render() always lays the document out again.
        pixel_t render_if_needed(pixel_t max_width, render_type rt = render_all);
        // Lays the document out if its layout is missing or stale, using the width of the last render
        // or, before the first render, the width of the container viewport.
        void ensure_layout();
        // Called for every render item while the intrinsic sizes are recomputed; keeps the layout
        // feature flags that let render() skip unnecessary post-layout passes up to date.
        void note_layout_features(const css_properties& style);
        // True when some render item carries a css transform or may be a viewport fixed box.
        bool layout_has_transforms() const
        {
            return m_has_transforms;
        }
        bool layout_has_fixed_boxes() const
        {
            return m_has_fixed_boxes;
        }
        // Marks the cached layout state stale after a style, DOM, media or font change, or after an
        // image used by the layout finished loading.
        void      invalidate_layout_cache();
        void      draw(uint_ptr hdc, pixel_t x, pixel_t y, const position* clip);
        // Number of container paint transforms active for the subtree being drawn.
        int paint_transform_depth() const noexcept
        {
            return m_paint_transform_depth;
        }
        void enter_paint_transform() noexcept
        {
            ++m_paint_transform_depth;
        }
        void exit_paint_transform() noexcept
        {
            --m_paint_transform_depth;
        }
        web_color get_def_color() const
        {
            return m_def_color;
        }
        void    cvt_units(css_length& val, const font_metrics& metrics, pixel_t size) const;
        pixel_t to_pixels(const css_length& val, const font_metrics& metrics, pixel_t size) const;
        pixel_t width() const;
        pixel_t height() const;
        pixel_t content_width() const;
        pixel_t content_height() const;
        void    add_stylesheet(const char* str, const char* baseurl, const char* media, const char* url = nullptr);
        bool    on_mouse_over(pixel_t x, pixel_t y, pixel_t client_x, pixel_t client_y, mouse_modifiers modifiers,
                              const std::function<void(const position&)>& redraw_box);
        // Compatibility overload: no keyboard modifiers are pressed.
        bool on_mouse_over(pixel_t x, pixel_t y, pixel_t client_x, pixel_t client_y,
                           const std::function<void(const position&)>& redraw_box)
        {
            return on_mouse_over(x, y, client_x, client_y, mouse_modifier_none, redraw_box);
        }
        std::vector<scroll_values> on_scroll(pixel_t dx, pixel_t dy, pixel_t x, pixel_t y, pixel_t client_x,
                                             pixel_t client_y) const;
        // Scrolls the current scrollable element (the innermost scrollable overflow container clicked
        // inside or containing the focused element). Arrow keys scroll by 40px, Page Up/Down by the
        // scrollport height, Home/End move vertically to the top/bottom. Returns true when the element
        // scrolled; returns false when nothing is tracked or the element is at the end of its range, so
        // the host can scroll the whole document instead. redraw_box is called for the repaint area.
        bool scroll(scroll_type type, const std::function<void(const position&)>& redraw_box);
        bool on_lbutton_down(pixel_t x, pixel_t y, pixel_t client_x, pixel_t client_y, mouse_modifiers modifiers,
                             const std::function<void(const position&)>& redraw_box);
        bool on_lbutton_down(pixel_t x, pixel_t y, pixel_t client_x, pixel_t client_y,
                             const std::function<void(const position&)>& redraw_box)
        {
            return on_lbutton_down(x, y, client_x, client_y, mouse_modifier_none, redraw_box);
        }
        bool on_lbutton_up(pixel_t x, pixel_t y, pixel_t client_x, pixel_t client_y, mouse_modifiers modifiers,
                           const std::function<void(const position&)>& redraw_box);
        bool on_lbutton_up(pixel_t x, pixel_t y, pixel_t client_x, pixel_t client_y,
                           const std::function<void(const position&)>& redraw_box)
        {
            return on_lbutton_up(x, y, client_x, client_y, mouse_modifier_none, redraw_box);
        }
        // Double click on the primary button: selects the word under the cursor.
        bool on_lbutton_double_click(pixel_t x, pixel_t y, pixel_t client_x, pixel_t client_y,
                                     mouse_modifiers modifiers, const std::function<void(const position&)>& redraw_box);
        bool on_button_cancel(const std::function<void(const position&)>& redraw_box);
        bool on_mouse_leave(const std::function<void(const position&)>& redraw_box);
        // Move the focus to the next/previous focusable element in the sequential focus navigation order.
        // When a scrollable overflow container is tracked for keyboard scrolling, Tab from outside it focuses
        // its first focusable element, Tab/Shift+Tab walk the elements inside it, and tabbing past the last
        // (first) one leaves the container through the document-wide order. Applicable scrollable overflow
        // ancestors are scrolled minimally to reveal the focused element (nothing when it is fully visible,
        // aligning the bottom edge when it is below and the top edge when it is above). The returned position
        // is the document relative position of the focused element after that scrolling, so the caller can
        // scroll it into the viewport. The optional is empty when the document has no focusable elements.
        std::optional<position> focus_next(const std::function<void(const position&)>& redraw_box);
        std::optional<position> focus_prev(const std::function<void(const position&)>& redraw_box);
        // Focus el (nullptr removes the focus). focus_visible controls the :focus-visible pseudo class and
        // should be true when the focus was moved by the keyboard; keyboard-origin focus also scrolls
        // applicable scrollable overflow ancestors minimally to reveal the element. Returns true when the
        // focus state changed; redraw_box is called for the areas that need to be repainted, including
        // scrolled containers.
        bool set_focus(const std::shared_ptr<element>& el, bool focus_visible,
                       const std::function<void(const position&)>& redraw_box);
        // Applies a control state change to the focused element and repaints its box. Returns true
        // when there is a focused element that accepted the update.
        bool update_focused(const control_data& data, const std::function<void(const position&)>& redraw_box);
        // Submits the given form. submitter is the button that triggered the submission (may be
        // nullptr). Returns false when form is not a form element.
        bool submit_form(const std::shared_ptr<element>& form, const std::shared_ptr<element>& submitter = nullptr);
        // Submits the form that contains the focused element (Enter key).
        bool submit_focused_form(const std::function<void(const position&)>& redraw_box);
        // Requests a full redraw on the next control update (used when a value changes without a
        // style change, for example a form reset).
        void request_redraw()
        {
            m_redraw_requested = true;
        }
        // Reports and clears a pending full redraw. Returns true when redraw_box was called.
        bool                     flush_redraw(const std::function<void(const position&)>& redraw_box);
        std::shared_ptr<element> get_focused_element() const
        {
            return m_focused_element.lock();
        }
        // Returns the text of the current selection; empty when nothing is selected.
        std::string get_selection() const;
        // Selects all text in the document. The redraw_box callback (may be empty) is called for
        // the area to repaint. Returns true when the selection changed.
        bool select_all_text(const std::function<void(const position&)>& redraw_box = nullptr);
        // Clears the text selection. Returns true when something was selected.
        bool clear_selection(const std::function<void(const position&)>& redraw_box = nullptr);
        // True when the element is part of the current text selection.
        bool is_selected(const element* el) const;
        // Enables or disables text selection. Disabling clears the current selection and stops
        // selection gestures (click, drag, double click, select_all_text); the text cursor is not
        // shown over text while selection is disabled. Selection is enabled by default.
        void allow_selection(bool allow);
        // Declarations of the universal ::selection rules (::selection, *::selection).
        const style& get_selection_style() const
        {
            return m_selection_style;
        }
        std::shared_ptr<element>       create_element(const char* tag_name, const string_map& attributes);
        std::shared_ptr<element>       root();
        std::shared_ptr<render_item>   root_render();
        void                           get_fixed_boxes(position::vector& fixed_boxes);
        void                           add_fixed_box(const position& pos);
        void                           add_media_list(const media_query_list_list::ptr& list);
        bool                           media_changed();
        bool                           lang_changed();
        bool                           match_lang(const std::string& lang);
        std::shared_ptr<const element> get_over_element() const
        {
            return m_over_element;
        }

        void append_children_from_string(element& parent, const char* str, bool replace_existing);
        void dump(dumper& cout);

        // see doc/document_createFromString.md
        static document::ptr createFromString(const estring& str, document_container* container,
                                              const std::string& master_styles = litehtml::master_css,
                                              const std::string& user_styles   = {});
        static document::ptr createFromString(const estring& str, document_container* container,
                                              const std::shared_ptr<css>& master_css,
                                              const std::shared_ptr<css>& user_css = nullptr);

        // The mode must be set before any element is created, because it is used in html_tag::set_attr.
        void set_document_mode(document_mode mode);
        // Finish a document whose element tree was built by the caller with create_element() and
        // element::appendChild() instead of being parsed from an HTML string. Runs the same
        // finalization sequence createFromString() runs after parsing. A document is finalized
        // once, when its tree is complete; any further call does nothing.
        void finalize_from_external_root(const std::shared_ptr<element>& root,
                                         const std::string&              master_styles = litehtml::master_css,
                                         const std::string&              user_styles   = {});
        void finalize_from_external_root(const std::shared_ptr<element>& root,
                                         const std::shared_ptr<css>&     master_css,
                                         const std::shared_ptr<css>&     user_css = nullptr);

      private:
        static std::pair<document::ptr, std::shared_ptr<element>> parse_document_from_string(const estring&      str,
                                                                                             document_container* container);
        uint_ptr add_font(const font_description& descr, font_metrics* fm);

        GumboOutput* parse_html(estring str);
        void         create_node(void* gnode, elements_list& elements, bool parseTextNode, bool process_root,
                                 const std::string* source);
        std::shared_ptr<element> create_gumbo_element(void* gnode, bool& parseTextNode, const std::string* source);
        void         append_node_to_parent(void* gnode, element& parent, bool parseTextNode, const std::string* source);
        bool         update_media_lists(const media_features& features);
        bool         update_styles(const std::function<void(const position&)>& redraw_box);
        bool         change_focus(const std::shared_ptr<element>& el, bool focus_visible);
        bool         is_focusable(const std::shared_ptr<element>& el) const;
        // Sets the keyboard scroll target to el's innermost scrollable overflow ancestor (or el
        // itself), or clears it when el has none.
        void                                  update_current_scroll_element(const std::shared_ptr<element>& el);
        void         collect_tabbable(const std::shared_ptr<element>& el, bool inert,
                                      std::vector<std::shared_ptr<element>>& result) const;
        std::vector<std::shared_ptr<element>> tabbable_elements() const;
        position                              element_document_position(const std::shared_ptr<element>& el) const;
        std::optional<position> focus_step(bool forward, const std::function<void(const position&)>& redraw_box);

        // Resolves the title attribute of over_el (or its nearest ancestor with a title) and
        // notifies the container when the tooltip element changes. nullptr closes the tooltip.
        void update_tooltip_state(const std::shared_ptr<element>& over_el);

        // Text selection helpers.
        static bool is_selectable_word(const std::shared_ptr<element>& el);

        // Overlay scrollbar helpers.
        struct scrollbar_hit
        {
            std::shared_ptr<element> el;                // scroll container under the pointer (thin bars)
            bool                     on_strip = false;  // the pointer is inside a scrollbar strip (default bar)
            bool                     vertical = false;  // orientation of the strip under the pointer
        };
        scrollbar_hit scrollbar_hit_test(pixel_t x, pixel_t y, pixel_t client_x, pixel_t client_y) const;
        bool          update_scrollbar_state(const scrollbar_hit&                        hit,
                                             const std::function<void(const position&)>& redraw_box);
        bool          start_scrollbar_drag(const scrollbar_hit& hit, pixel_t x, pixel_t y,
                                           const std::function<void(const position&)>& redraw_box);
        bool          update_scrollbar_drag(pixel_t x, pixel_t y,
                                            const std::function<void(const position&)>& redraw_box);
        void          stop_scrollbar_drag();
        void          scroll_container_redraw_box(const std::shared_ptr<element>&             el,
                                                  const std::function<void(const position&)>& redraw_box) const;
        void          draw_scrollbars(uint_ptr hdc, pixel_t x, pixel_t y, const position* clip);

        void collect_text_elements(const std::shared_ptr<element>&        root,
                                   std::vector<std::shared_ptr<element>>& texts) const;
        void collect_words(const std::shared_ptr<element>&                             root,
                           const std::function<bool(const std::shared_ptr<element>&)>& process) const;

        std::shared_ptr<render_item> text_part_at(const std::shared_ptr<element>& parent, pixel_t x, pixel_t y) const;
        std::shared_ptr<element>     word_at(pixel_t x, pixel_t y, const std::shared_ptr<element>& over_el) const;
        std::shared_ptr<element>     adjacent_word(const std::shared_ptr<element>& el, bool forward) const;

        void collect_selection_styles(const css& stylesheet);
        void rebuild_selection_style();
        void redraw_element(const std::shared_ptr<element>&             el,
                            const std::function<void(const position&)>& redraw_box) const;
        bool set_selection_range(const std::vector<std::shared_ptr<element>>& texts, size_t first, size_t last,
                                 const std::function<void(const position&)>& redraw_box);
        // Extends the selection from anchor to word and reports the change. Returns true when the
        // selected range changed.
        bool update_selection_range(const std::shared_ptr<element>& word, const std::shared_ptr<element>& anchor,
                                    const std::function<void(const position&)>& redraw_box);
        // Lays out again only the subtrees whose content changed. Returns false when the change
        // cannot be contained in a subtree and the whole document has to be laid out again.
        bool relayout_after_style_change(styles_update& update, const std::function<void(const position&)>& redraw_box);
        std::shared_ptr<render_item> relayout_root_for(const std::shared_ptr<render_item>& item,
                                                       const styles_update&                update) const;
        void                         rebuild_render_tree();
        // Regenerates all ::before/::after content in document order, resolving the quote keywords of the
        // `content` property against the document-wide quote nesting level. Returns true when any content
        // was regenerated.
        bool resolve_generated_quotes();
        void resolve_generated_quotes_in(element* el, int& quote_depth, bool& regenerated);
        void fix_tables_layout();
        // One stage of CSS 2.1 17.2.1 for one box. Each returns true when the tree changed.
        bool drop_irrelevant_table_boxes(const std::shared_ptr<render_item>& box);
        bool fix_table_child_wrappers(const std::shared_ptr<render_item>& box);
        bool fix_table_cell_rows(const std::shared_ptr<render_item>& box);
        bool fix_table_parents(const std::shared_ptr<render_item>& box);
        bool walk_render_tree(const std::shared_ptr<render_item>&                             box,
                              const std::function<bool(const std::shared_ptr<render_item>&)>& process);
        // Wrappers for the anonymous boxes of CSS 2.1 17.2.1.
        std::shared_ptr<render_item> create_anonymous_table_box(const std::shared_ptr<render_item>& parent,
                                                                style_display                       display);
        bool wrap_children_in_anonymous_box(const std::shared_ptr<render_item>& parent, style_display wrapper_display,
                                            const std::vector<std::shared_ptr<render_item>>& items);
        bool wrap_improper_children(const std::shared_ptr<render_item>&       box,
                                    const std::function<bool(style_display)>& is_content,
                                    style_display                             wrapper_display);
        bool wrap_siblings(const std::shared_ptr<render_item>& el, const std::function<bool(style_display)>& in_run,
                           style_display wrapper_display);
    };

    inline std::shared_ptr<element> document::root()
    {
        return m_root;
    }

    inline std::shared_ptr<render_item> document::root_render()
    {
        return m_root_render;
    }

    inline bool document::match_lang(const std::string& lang)
    {
        return lang == m_lang || lang == m_culture;
    }
} // namespace litehtml

#endif // LITEHTML_DOCUMENT_H
