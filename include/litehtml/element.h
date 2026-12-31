#ifndef LITEHTML_ELEMENT_H
#define LITEHTML_ELEMENT_H

#include "html.h"
#include "types.h"
#include "controls.h"
#include "css_properties.h"
#include "stylesheet.h"
#include <functional>
#include <memory>
#include <tuple>
#include <vector>

namespace litehtml
{
    class clipping;
    class line_box;
    class dumper;
    class render_item;

    // Result of element::find_styles_changes: what changed in the computed styles and which
    // render items have to be redrawn/laid out again.
    struct styles_update;

    class element : public std::enable_shared_from_this<element>
    {
        friend class line_box;
        friend class html_tag;
        friend class el_table;
        friend class document;
        friend class el_text;

      public:
        using ptr       = std::shared_ptr<element>;
        using const_ptr = std::shared_ptr<const element>;
        using weak_ptr  = std::weak_ptr<element>;

      protected:
        std::weak_ptr<element>  m_parent;
        std::weak_ptr<document> m_doc;
        elements_list           m_children;
        // Computed styles. Owned by this element, except for text nodes, which all share one object per parent
        // (see m_text_css): their styles only depend on the parent chain, so siblings would hold identical copies.
        std::shared_ptr<css_properties> m_css;
        // Computed styles shared by this element's text children. Created on demand by el_text::compute_styles.
        std::shared_ptr<css_properties>         m_text_css;
        std::vector<std::weak_ptr<render_item>> m_renders;
        used_selector::vector                   m_used_styles;
        // True when this element or one of its ancestors has display:none, so it is not rendered.
        bool m_in_display_none_subtree = false;

        virtual void select_all(const css_selector& selector, elements_list& res);
        element::ptr _add_before_after(int type, const style& style);

      private:
        std::map<string_id, int> m_counter_values;

      public:
        explicit element(const std::shared_ptr<document>& doc);
        // For subclasses that provide their own (possibly shared) css_properties instead of allocating one
        element(const std::shared_ptr<document>& doc, std::shared_ptr<css_properties> css);
        virtual ~element() = default;

        const css_properties& css() const;
        css_properties&       css();

        bool in_normal_flow() const;
        bool is_in_display_none_subtree() const
        {
            return m_in_display_none_subtree;
        }
        bool     is_inline() const;     // returns true if element is inline
        bool     is_inline_box() const; // returns true if element is inline box (inline-table, inline-box, inline-flex)
        bool     is_block_box() const;
        position get_placement() const;
        bool     is_positioned() const;
        bool     is_float() const;
        bool     is_block_formatting_context() const;
        bool     is_flex_item() const;
        bool     is_grid_item() const;

        // Scrolls the nearest applicable scrollable overflow ancestors so this element is visible.
        // Horizontal scrolling moves only when the element is outside the scrollport. Vertical
        // scrolling depends on the alignment: top aligns the element's border box with the
        // scrollport top (URL fragment navigation); nearest scrolls the minimum needed to reveal
        // the element (keyboard focus). Returns the padding boxes of the scroll containers whose
        // offsets changed, in document coordinates, for repainting.
        position::vector ensure_visible(scroll_alignment alignment = scroll_alignment::top);

        pixel_t v_scroll(pixel_t dy) const;
        pixel_t h_scroll(pixel_t dx) const;
        // Replaced controls that keep their own scroll position (listbox selects) report and apply scrolling
        // through these hooks. dy is the requested scroll delta; scroll_content returns the consumed delta.
        virtual bool    can_scroll_content(pixel_t dy) const;
        virtual bool    can_scroll_content() const;
        virtual pixel_t scroll_content(pixel_t dy);

        bool         is_root() const;
        element::ptr parent() const;
        element::ptr layout_parent() const;
        void         parent(const element::ptr& par);
        // returns true for elements inside a table (but outside cells) that don't participate in table rendering
        bool is_table_skip() const;

        std::shared_ptr<document>                    get_document() const;
        const std::vector<std::shared_ptr<element>>& children() const;

        std::shared_ptr<render_item> get_render_item();

        virtual elements_list select_all(const std::string& selector);
        virtual elements_list select_all(const css_selector& selector);

        virtual element::ptr select_one(const std::string& selector);
        virtual element::ptr select_one(const css_selector& selector);

        virtual bool appendChild(const ptr& el);
        virtual bool removeChild(const ptr& el);
        virtual void clearRecursive();

        virtual string_id   id() const;
        virtual string_id   tag() const;
        virtual const char* get_tagName() const;
        virtual void        set_tagName(const char* tag);
        virtual void        set_data(const char* data);
        // Sets the source markup for an SVG element.
        // Keep the owning setter signature used by el_svg.
        // NOLINTNEXTLINE(performance-unnecessary-value-param)
        virtual void set_svg_source(std::string /*source*/) {}

        virtual void        set_attr(const char* name, const char* val);
        virtual void        remove_attr(const char* name);
        virtual const char* get_attr(const char* name, const char* def = nullptr) const;
        virtual void        apply_stylesheet(const litehtml::css& stylesheet);
        virtual void        refresh_styles(bool recursive = true);
        virtual bool        is_white_space() const;
        virtual bool        is_space() const;
        virtual bool        is_comment() const;
        virtual bool        is_body() const;
        virtual bool        is_break() const;
        virtual bool        is_text() const;
        // True when a split text run created a soft-wrap opportunity immediately before this piece.
        virtual bool allows_soft_wrap_before() const;

        // Returns true when the element's kind and attributes allow it to receive the focus. The document
        // additionally requires the element to generate a visible box. Override this in elements that can
        // be focused.
        virtual bool can_be_focused() const;
        // Returns whether the element is checked (checkbox, radio, selected option).
        virtual bool is_checked() const;
        // Returns whether the element is disabled, including by a disabled ancestor fieldset.
        virtual bool is_disabled() const;
        // Returns whether the element is currently showing its placeholder text.
        virtual bool is_placeholder_shown() const;
        // Kind of the form control (control_type::none for non-control elements).
        virtual control_type get_control_type() const;
        // Appends this control's successful form fields; `submitted` identifies the submitter.
        virtual void append_form_fields(std::vector<form_field>& /*fields*/, bool /*submitted*/) {}
        // Restores this control to its initial state.
        virtual void reset() {}
        // Returns whether this control can submit a form.
        virtual bool is_submit_control() const
        {
            return false;
        }
        // Submits this element as a form, returning false when it is not a form.
        virtual bool submit_form(const ptr& /*submitter*/)
        {
            return false;
        }
        // Unchecks this radio control if its name matches `name`; returns whether it changed.
        virtual bool uncheck_radio(const std::string& /*name*/)
        {
            return false;
        }
        // Returns selectable-option data, or an empty optional when this is not an option.
        virtual std::optional<select_option_data> get_option_data() const
        {
            return std::nullopt;
        }
        // Sets the selected state of an option.
        virtual void set_selected(bool /*selected*/) {}
        // Returns this option group's label, falling back to its label attribute.
        virtual std::string get_option_group_label() const;
        // Center in-flow content in spare block height, independently of outer vertical-align.
        virtual bool centers_in_flow_content() const
        {
            return false;
        }
        // Line height of the single line of text a form control paints vertically centred in its content
        // box. Zero for controls without such a line, which are aligned by their bottom margin edge.
        virtual pixel_t centered_text_line_height() const;
        // Whether the element accepts keyboard text input. Such elements always match
        // :focus-visible while focused, regardless of how the focus was moved.
        bool accepts_keyboard_input() const;
        // Current state of the control (see control_data).
        virtual control_data get_control_data() const;
        // Applies a state change delivered by the container (document::update_focused).
        // Returns true when the change affected styles.
        virtual bool update_focused(const control_data& data);
        // Returns the value of the tabindex attribute, or an empty optional when the element has no valid
        // tabindex. The document uses it to order the sequential focus navigation.
        virtual std::optional<int> tab_index() const;
        // Returns true if the element or one of its ancestors has the inert attribute. Inert elements and
        // their descendants cannot be focused and do not receive clicks.
        bool is_inert() const;

        virtual bool on_mouse_over();
        virtual bool on_mouse_leave();
        virtual bool on_lbutton_down();
        // Pointer position aware variant, in document coordinates. The default implementation ignores the
        // position and calls on_lbutton_down().
        virtual bool on_lbutton_down_at(pixel_t x, pixel_t y);
        virtual bool on_lbutton_up(bool is_click = true);
        virtual void on_click();
        virtual bool set_pseudo_class(string_id cls, bool add);
        virtual bool set_class(const char* pclass, bool add);
        virtual bool is_replaced() const;
        // Whether get_content_size()'s dimensions define an intrinsic ratio (CSS 2.1 10.3.2).
        virtual bool has_intrinsic_ratio() const;
        virtual void compute_styles(bool recursive = true);
        virtual void draw(uint_ptr hdc, pixel_t x, pixel_t y, const position* clip, const clipping* clip_chain,
                          const std::shared_ptr<render_item>& ri);
        virtual void draw_outline(uint_ptr hdc, pixel_t x, pixel_t y, const position* clip, const clipping* clip_chain,
                                  const std::shared_ptr<render_item>& ri);
        virtual void draw_background(uint_ptr hdc, pixel_t x, pixel_t y, const position* clip,
                                     const clipping* clip_chain, const std::shared_ptr<render_item>& ri);
        virtual void draw_inline_box_background(uint_ptr hdc, size_t box_index, pixel_t x, pixel_t y,
                                                const position* clip, const clipping* clip_chain,
                                                const std::shared_ptr<render_item>& ri);

        virtual void get_text(std::string& text) const;
        // Returns the text of this element's contents as it is rendered, following the semantics of
        // HTMLElement.innerText: CSS display and visibility, white-space and text-transform are
        // respected, <br> and block-level boxes produce line breaks and table cells are separated by
        // tabs. Lays the document out when its layout is missing or stale. An element that is not
        // being rendered returns its descendant text content.
        virtual std::string get_inner_text();
        // Returns the text as rendered (text-transform, whitespace collapsing and tab expansion
        // applied), or nullptr when the element is not a text node.
        virtual const std::string* rendered_text() const
        {
            return nullptr;
        }
        virtual void         parse_attributes();
        virtual int          select(const css_selector::vector& selector_list, bool apply_pseudo = true);
        virtual int          select(const std::string& selector);
        virtual int          select(const css_selector& selector, bool apply_pseudo = true);
        virtual int          select(const css_element_selector& selector, bool apply_pseudo = true);
        virtual element::ptr find_ancestor(const css_selector& selector, bool apply_pseudo = true,
                                           bool* is_pseudo = nullptr);
        virtual bool         is_ancestor(const ptr& el) const;
        virtual element::ptr find_adjacent_sibling(const element::ptr& el, const css_selector& selector,
                                                   bool apply_pseudo = true, bool* is_pseudo = nullptr);
        virtual element::ptr find_sibling(const element::ptr& el, const css_selector& selector,
                                          bool apply_pseudo = true, bool* is_pseudo = nullptr);
        virtual void         get_content_size(size& sz, pixel_t max_width);
        virtual bool         is_nth_child(const element::ptr& el, int num, int off, bool of_type,
                                          const css_selector::vector& selector_list = {}) const;
        virtual bool         is_nth_last_child(const element::ptr& el, int num, int off, bool of_type,
                                               const css_selector::vector& selector_list = {}) const;
        virtual bool         is_only_child(const element::ptr& el, bool of_type) const;
        virtual void         add_style(const style& style);
        // Returns the declarations of the element-scoped ::selection rules that match this element
        // (for example p::selection), or nullptr. Universal ::selection rules are kept by the document.
        virtual const style* get_selection_style() const
        {
            return nullptr;
        }
        virtual const background* get_background(bool own_only = false);
        // Gets the computed custom property tokens, including inherited values; returns false if unavailable.
        virtual bool get_custom_property(string_id /*name*/, css_token_vector& /*result*/) const
        {
            return false;
        }
        // Returns the computed quotes value, inheriting from the parent when appropriate.
        virtual css_quotes get_quotes() const
        {
            return {};
        }
        // Resolves generated quote content and updates the nesting depth; returns true if content changed.
        virtual bool resolve_quotes(int& /*quote_depth*/)
        {
            return false;
        }

        virtual std::string                                       dump_get_name();
        virtual std::vector<std::tuple<std::string, std::string>> dump_get_attrs();
        void                                                      dump(litehtml::dumper& cout);

        std::tuple<element::ptr, element::ptr, element::ptr> split_inlines();
        virtual std::shared_ptr<render_item> create_render_item(const std::shared_ptr<render_item>& parent_ri);

        bool requires_styles_update();
        void add_render(const std::shared_ptr<render_item>& ri);
        bool find_styles_changes(const std::function<void(const position&)>& redraw_box,
                                 bool*                                       render_tree_changed = nullptr);
        bool find_styles_changes(const std::function<void(const position&)>& redraw_box, styles_update& update);

        element::ptr add_pseudo_before(const style& style)
        {
            return _add_before_after(0, style);
        }
        element::ptr add_pseudo_after(const style& style)
        {
            return _add_before_after(1, style);
        }

        std::string get_counter_value(const std::string& counter_name);
        std::string get_counters_value(const std::vector<std::string>& parameters);
        void        increment_counter(const string_id& counter_name_id, int increment = 1);
        void        reset_counter(const string_id& counter_name_id, int value = 0);

        void run_on_renderers(const std::function<bool(const std::shared_ptr<render_item>&)>& func);

      private:
        void                      append_render_item(const std::shared_ptr<render_item>& parent_ri);
        void                      clear_renders();
        std::vector<element::ptr> get_siblings_before() const;
        bool find_counter(string_id counter_name_id, std::map<string_id, int>::iterator& map_iterator);
        void parse_counter_tokens(const std::vector<std::string>& tokens, int default_value,
                                  const std::function<void(string_id, int)>& handler) const;
    };

    // Result of element::find_styles_changes: what changed in the computed styles and which
    // render items have to be redrawn/laid out again.
    struct styles_update
    {
        // The element tree or the render tree structure changed; the render tree must be rebuilt.
        bool render_tree_changed = false;
        // A property that can change layout changed; the affected subtrees must be laid out again.
        bool layout_changed = false;
        // A paint-only property (such as text-shadow) changed visual paint bounds without changing layout.
        bool bounds_changed = false;
        // A paint-only property (opacity, mask) changed whether an element establishes a stacking context.
        // The stacking tree must be refreshed without laying out again.
        bool stacking_changed = false;
        // Elements whose computed style changed.
        std::vector<element::ptr> changed_elements;
        // Render items of the elements whose computed style changed. They are reported before the
        // styles are recomputed and are still the current items after an in-place re-layout.
        std::vector<std::shared_ptr<render_item>> changed_renders;
    };

    //////////////////////////////////////////////////////////////////////////
    //							INLINE FUNCTIONS							//
    //////////////////////////////////////////////////////////////////////////

    inline bool litehtml::element::in_normal_flow() const
    {
        return css().get_position() != element_position_absolute && css().get_display() != display_none &&
               css().get_position() != element_position_fixed;
    }

    inline bool litehtml::element::is_root() const
    {
        return m_parent.expired();
    }

    inline element::ptr litehtml::element::parent() const
    {
        return m_parent.lock();
    }

    inline element::ptr litehtml::element::layout_parent() const
    {
        auto par = parent();
        while(par && par->css().get_display() == display_contents)
        {
            par = par->parent();
        }
        return par;
    }

    inline void litehtml::element::parent(const element::ptr& par)
    {
        m_parent = par;
    }

    inline bool litehtml::element::is_positioned() const
    {
        return (css().get_position() > element_position_static);
    }

    inline bool litehtml::element::is_float() const
    {
        return (css().get_float() != float_none);
    }

    inline bool litehtml::element::is_flex_item() const
    {
        auto par = layout_parent();
        if(par)
        {
            return is_one_of(par->css().get_display(), display_flex, display_inline_flex);
        }
        return false;
    }

    inline bool litehtml::element::is_grid_item() const
    {
        auto par = layout_parent();
        if(par)
        {
            return is_one_of(par->css().get_display(), display_grid, display_inline_grid);
        }
        return false;
    }

    inline std::shared_ptr<document> element::get_document() const
    {
        return m_doc.lock();
    }

    inline const css_properties& element::css() const
    {
        return *m_css;
    }

    inline css_properties& element::css()
    {
        return *m_css;
    }

    inline bool element::is_block_box() const
    {
        return css().get_display() == display_block || css().get_display() == display_flex ||
               css().get_display() == display_grid || css().get_display() == display_table ||
               css().get_display() == display_list_item;
    }

    inline const std::vector<std::shared_ptr<element>>& element::children() const
    {
        return m_children;
    }

    inline std::shared_ptr<render_item> element::get_render_item()
    {
        if(m_renders.empty())
        {
            return nullptr;
        }
        return m_renders.front().lock();
    }
} // namespace litehtml

#endif // LITEHTML_ELEMENT_H
