#ifndef LITEHTML_RENDER_CONTROL_H
#define LITEHTML_RENDER_CONTROL_H

#include "render_image.h"
#include <algorithm>

namespace litehtml
{
    // Replaced render item used by form controls. It shares the intrinsic-size and CSS box
    // handling of render_item_image, but has no image-specific drawing of its own.
    class render_item_control : public render_item_image
    {
      public:
        explicit render_item_control(std::shared_ptr<element> src_el) :
            render_item_image(std::move(src_el))
        {
        }

        std::shared_ptr<render_item> clone() override
        {
            return std::make_shared<render_item_control>(src_el());
        }

        pixel_t v_scroll(pixel_t dy) override
        {
            return src_el()->scroll_content(dy);
        }

        bool is_v_scrollable(const pixel_t dy) const override
        {
            return src_el()->can_scroll_content(dy);
        }

        bool can_scroll_vertically() const override
        {
            return src_el()->can_scroll_content();
        }

        // A control that paints a vertically centred text label (a button, a text-like input or a
        // combobox) is aligned by the text baseline of that label, not by the bottom of its box. The
        // label is centred in the content box (see el_button::draw, el_input::draw and el_select::draw),
        // so its baseline is the content top offset, plus the centring offset, plus the font ascent.
        pixel_t get_first_baseline() override
        {
            const auto fm     = css().get_font_metrics();
            const auto line_h = src_el()->centered_text_line_height();
            if(line_h <= 0_px || fm.ascent <= 0_px)
            {
                return height();
            }
            return content_offset_top() + std::max(0_px, (m_pos.height - line_h) / 2_px) + fm.ascent;
        }

        pixel_t get_last_baseline() override
        {
            return get_first_baseline();
        }

      protected:
        pixel_t _render(pixel_t x, pixel_t y, const containing_block_context& containing_block_size,
                        formatting_context* fmt_ctx, bool second_pass) override
        {
            // render_item_image uses the element height as the line height, which is right for
            // images but would collapse multi-line controls into one line.
            auto&         line_height = src_el()->css().line_height().computed_value;
            const pixel_t saved       = line_height;
            const pixel_t result      = render_item_image::_render(x, y, containing_block_size, fmt_ctx, second_pass);
            line_height               = saved;
            return result;
        }
    };
} // namespace litehtml

#endif // LITEHTML_RENDER_CONTROL_H
