#ifndef LITEHTML_LINE_BOX_H
#define LITEHTML_LINE_BOX_H

#include <memory>
#include "css_properties.h"
#include "pixel_type.h"
#include "types.h"

namespace litehtml
{
    class render_item;

    struct line_context
    {
        pixel_t calculatedTop;
        pixel_t top;
        pixel_t left;
        pixel_t right;

        pixel_t width() const
        {
            return right - left;
        }
        void fix_top()
        {
            calculatedTop = top;
        }
        line_context() :
            calculatedTop(0),
            top(0),
            left(0),
            right(0)
        {
        }
    };

    /**
     * An item of a line box. Text parts take their geometry from the render item; inline elements
     * keep the box they occupy on this line, so a wrapped inline element can contribute several
     * boxes on several lines.
     */
    class line_box_item
    {
      public:
        enum element_type
        {
            type_text_part,
            type_inline_start,
            type_inline_continue,
            type_inline_end
        };

        struct text_part
        {
        };

        struct inline_box
        {
            element_type type = type_inline_start;
            position     pos;
            size_t       box_index = 0; // Index of this fragment in the element's inline boxes.
        };

      private:
        std::shared_ptr<render_item>   m_element;
        pixel_t                        m_rendered_min_width = 0_px;
        pixel_t                        m_items_top          = 0_px;
        pixel_t                        m_items_bottom       = 0_px;
        bool                           m_has_items_height   = false;
        bool                           m_allows_wrap        = false;
        variant<text_part, inline_box> m_state;

      public:
        explicit line_box_item(const std::shared_ptr<render_item>& element);
        line_box_item(const std::shared_ptr<render_item>& element, element_type type);

        const std::shared_ptr<render_item>& get_el() const
        {
            return m_element;
        }

        element_type get_type() const;
        bool         is_inline_part() const
        {
            return m_state.is<inline_box>();
        }

        position&       pos();
        const position& pos() const;
        size_t get_inline_box_index() const
        {
            return is_inline_part() ? m_state.get<inline_box>().box_index : 0;
        }
        void set_inline_box_index(size_t index)
        {
            if(is_inline_part())
            {
                m_state.get<inline_box>().box_index = index;
            }
        }
        void            place_to(pixel_t x, pixel_t y);
        pixel_t         width() const;
        pixel_t         top() const;
        pixel_t         bottom() const;
        pixel_t         right() const;
        pixel_t         left() const;
        pixel_t         height() const;

        pixel_t get_rendered_min_width() const;
        void    set_rendered_min_width(pixel_t min_width)
        {
            m_rendered_min_width = min_width;
        }
        bool allows_wrap() const
        {
            return m_allows_wrap;
        }
        void set_allows_wrap(bool value)
        {
            m_allows_wrap = value;
        }
        void y_shift(pixel_t shift);

        // Moves only this item, without moving the boxes of the element it belongs to (a multi-column
        // break can move one line of an inline element and leave the others in place).
        void shift(pixel_t dx, pixel_t dy);

        void reset_items_height()
        {
            m_items_top = m_items_bottom = 0_px;
            m_has_items_height           = false;
        }
        void add_item_height(pixel_t item_top, pixel_t item_bottom)
        {
            m_items_top        = m_has_items_height ? std::min(m_items_top, item_top) : item_top;
            m_items_bottom     = m_has_items_height ? std::max(m_items_bottom, item_bottom) : item_bottom;
            m_has_items_height = true;
        }
        pixel_t get_items_top() const
        {
            return m_items_top;
        }
        pixel_t get_items_bottom() const
        {
            return m_items_bottom;
        }
    };

    white_space line_wrap_white_space(const std::shared_ptr<render_item>& el);

    inline line_box_item lbi_start(const std::shared_ptr<render_item>& element)
    {
        return {element, line_box_item::type_inline_start};
    }

    inline line_box_item lbi_continue(const std::shared_ptr<render_item>& element)
    {
        return {element, line_box_item::type_inline_continue};
    }

    inline line_box_item lbi_end(const std::shared_ptr<render_item>& element)
    {
        return {element, line_box_item::type_inline_end};
    }

    class line_box
    {
        // An inline box (background/border rectangle) added to an element while finishing a line.
        // The index addresses the box inside the element's inline boxes, so the box can be moved
        // when only this line moves to another column.
        struct inline_box_record
        {
            std::shared_ptr<render_item> element;
            size_t                       index = 0;
        };

        struct va_context
        {
            pixel_t               line_height;
            pixel_t               baseline;
            font_metrics          fm;
            std::optional<size_t> start_item; // index of the inline item that opened the context
        };

        pixel_t           m_top;
        pixel_t           m_left;
        pixel_t           m_right;
        pixel_t           m_height;
        pixel_t           m_width;
        css_line_height_t m_default_line_height;
        font_metrics      m_font_metrics;
        pixel_t           m_baseline;
        text_align        m_text_align;
        css_direction     m_direction;
        bool              m_ellipsis = false;
        document_mode     m_mode;
        pixel_t           m_min_width;
        pixel_t           m_align_shift = 0_px;
        // First-line text-indent contribution for rendered-width reporting (absolute values only).
        pixel_t           m_first_line_indent = 0_px;
        bool              m_has_cloned_inlines = false;
        // Index of the first item of the last unbreakable run that can move to a new line.
        std::optional<size_t> m_last_break;

        std::vector<line_box_item>     m_items;
        std::vector<inline_box_record> m_inline_boxes;
        // Nested vertical-align contexts of finish(); kept so repeated lines do not allocate.
        std::vector<va_context> m_contexts;

      public:
        line_box(pixel_t top, pixel_t left, pixel_t right, const css_line_height_t& line_height, const font_metrics& fm,
                 text_align align, document_mode mode, css_direction dir = css_direction_ltr,
                 bool ellipsis = false) :
            m_top(top),
            m_left(left),
            m_right(right),
            m_height(0),
            m_width(0),
            m_default_line_height(line_height),
            m_font_metrics(fm),
            m_baseline(0),
            m_text_align(align),
            m_direction(dir),
            m_ellipsis(ellipsis),
            m_mode(mode),
            m_min_width(0),
            m_first_line_indent(0)
        {
        }

        // Prepares a reused line box for a new line while keeping the item storage it already owns.
        void reset(pixel_t top, pixel_t left, pixel_t right, const css_line_height_t& line_height,
                   const font_metrics& fm, text_align align, document_mode mode,
                   css_direction dir = css_direction_ltr, bool ellipsis = false)
        {
            m_top                 = top;
            m_left                = left;
            m_right               = right;
            m_height              = 0_px;
            m_width               = 0_px;
            m_default_line_height = line_height;
            m_font_metrics        = fm;
            m_baseline            = 0_px;
            m_text_align          = align;
            m_direction           = dir;
            m_ellipsis            = ellipsis;
            m_mode                = mode;
            m_min_width           = 0_px;
            m_align_shift         = 0_px;
            m_first_line_indent   = 0_px;
            m_has_cloned_inlines  = false;
            m_last_break.reset();
            m_items.clear();
            m_inline_boxes.clear();
        }

        pixel_t bottom() const
        {
            return m_top + height();
        }
        pixel_t top() const
        {
            return m_top;
        }
        pixel_t right() const
        {
            return m_left + width();
        }
        pixel_t left() const
        {
            return m_left;
        }
        pixel_t height() const
        {
            return m_height;
        }
        pixel_t width() const
        {
            return m_width;
        }
        pixel_t line_right() const
        {
            return m_right;
        }
        pixel_t min_width() const
        {
            return m_min_width;
        }
        pixel_t align_shift() const
        {
            return m_align_shift;
        }
        pixel_t first_line_indent() const
        {
            return m_first_line_indent;
        }
        void set_first_line_indent(pixel_t indent)
        {
            m_first_line_indent = indent;
        }
        pixel_t available_width() const
        {
            const pixel_t avail = m_right - m_left - m_width - clone_closing_width();
            return avail > 0_px ? avail : 0_px;
        }
        bool can_fit_float(pixel_t width) const;

        void    add_item(line_box_item item);
        bool    can_hold(const line_box_item& item) const;
        bool    can_break_before(const line_box_item& item) const;
        bool    is_empty() const;
        // Whether the line contains content beyond inline-box decorations.
        bool    has_content() const;
        bool    has_only_clearing_break() const;
        pixel_t baseline() const;
        pixel_t top_margin() const;
        pixel_t bottom_margin() const;
        void    y_shift(pixel_t shift);
        // Moves the line and the inline boxes it added by (dx, dy).
        void shift(pixel_t dx, pixel_t dy);

        std::vector<line_box_item>   finish(bool last_box, const containing_block_context& containing_block_size);
        std::vector<line_box_item>   new_width(pixel_t left, pixel_t right);
        std::vector<line_box_item>   take_items_from(size_t index);
        std::optional<size_t>        last_break_opportunity() const
        {
            return m_last_break;
        }
        std::shared_ptr<render_item> get_last_text_part() const;
        std::shared_ptr<render_item> get_first_text_part() const;
        std::vector<line_box_item>&  items()
        {
            return m_items;
        }

      private:
        pixel_t        clone_closing_width() const;
        bool                 have_last_space() const;
        line_box_item*       last_text_item();
        const line_box_item* last_text_item() const;
        static pixel_t calc_va_baseline(const va_context& current, vertical_align va, const font_metrics& new_font,
                                        pixel_t top, pixel_t bottom);
    };
} // namespace litehtml

#endif // LITEHTML_LINE_BOX_H
