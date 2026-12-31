#ifndef LITEHTML_FORMATTING_CONTEXT_H
#define LITEHTML_FORMATTING_CONTEXT_H

#include "types.h"

#include <optional>

namespace litehtml
{
    class formatting_context
    {
      public:
        struct new_position
        {
            bool    found    = false; // true if position found else use the suplied position
            bool    new_line = false; // true if element was moved to new line
            pixel_t top;              // element top position
            pixel_t left;             // element left position
            pixel_t width;            // maximum width available for element
            pixel_t available_width;  // line width between floats, excluding element margins
        };

        struct el_position
        {
            margins  el_margins;      // element margins
            position el_pos;          // element position including margins
            pixel_t  container_width; // maximum width on containing block
        };

        struct float_snapshot
        {
            std::vector<const render_item*> left;
            std::vector<const render_item*> right;
        };

      private:
        std::vector<floated_box> m_floats_left;
        std::vector<floated_box> m_floats_right;
        pixel_pixel_cache      m_cache_line_left;
        pixel_pixel_cache      m_cache_line_right;
        pixel_t                m_current_top;
        pixel_t                m_current_left;

      public:
        formatting_context() :
            m_current_top(0),
            m_current_left(0)
        {
        }

        void push_position(pixel_t x, pixel_t y)
        {
            m_current_left += x;
            m_current_top  += y;
        }
        void pop_position(pixel_t x, pixel_t y)
        {
            m_current_left -= x;
            m_current_top  -= y;
        }

        void add_float(const std::shared_ptr<render_item>& el, int context);
        void clear_floats(int context);
        float_snapshot snapshot_floats() const;
        void           shift_floats_since(const float_snapshot& snapshot, pixel_t dy);
        bool has_floats() const
        {
            return !m_floats_left.empty() || !m_floats_right.empty();
        }
        new_position place_to_left(const el_position& el_pos) const;
        new_position place_to_right(const el_position& el_pos) const;
        pixel_t      get_floats_height(element_float el_float = float_none) const;
        pixel_t      get_left_floats_height() const;
        pixel_t      get_right_floats_height() const;
        pixel_t      get_line_left(pixel_t y);
        void         get_line_left_right(pixel_t y, pixel_t def_right, pixel_t& ln_left, pixel_t& ln_right)
        {
            ln_left  = get_line_left(y);
            ln_right = get_line_right(y, def_right);
        }
        pixel_t get_line_right(pixel_t y, pixel_t def_right);
        std::optional<pixel_t> get_clearance_bottom(element_clear clear) const;
        pixel_t get_cleared_top(const std::shared_ptr<render_item>& el, pixel_t line_top) const;
        void    update_floats(pixel_t dy, const std::shared_ptr<render_item>& parent);
        void    apply_relative_shift(const containing_block_context& containing_block_size);
    };
} // namespace litehtml

#endif // LITEHTML_FORMATTING_CONTEXT_H
