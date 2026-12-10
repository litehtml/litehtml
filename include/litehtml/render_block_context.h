#ifndef LITEHTML_RENDER_BLOCK_CONTEXT_H
#define LITEHTML_RENDER_BLOCK_CONTEXT_H

#include "render_block.h"

namespace litehtml
{
    /**
     * In a block formatting context, boxes are laid out one after the other, vertically, beginning at the top of a
     * containing block.
     * https://www.w3.org/TR/CSS22/visuren.html#block-formatting
     */
    class render_item_block_context : public render_item_block
    {
      protected:
        void    calc_intrinsic_size() override;
        pixel_t _render_content(pixel_t x, pixel_t y, bool second_pass, const containing_block_context& self_size,
                                formatting_context* fmt_ctx) override;

      public:
        bool height_affects_margin_collapse() const override
        {
            return collapse_bottom_margin();
        }

        explicit render_item_block_context(std::shared_ptr<element> src_el) :
            render_item_block(std::move(src_el))
        {
        }

        std::shared_ptr<render_item> clone() override
        {
            return std::make_shared<render_item_block_context>(src_el());
        }
        pixel_t get_first_baseline() override;
        pixel_t get_last_baseline() override;
        bool    has_in_flow_line_boxes() const override;
        void    apply_vertical_align(vertical_align va, pixel_t baseline_shift = -1_px) override;

        void fragment_atoms(pixel_t x, pixel_t y, std::vector<fragment_atom>& atoms) const override;
        bool first_fragment_shift(const fragment_shifts& shifts, fragment_shift& shift) const override;
        bool last_fragment_shift(const fragment_shifts& shifts, fragment_shift& shift) const override;
        void apply_fragment_shifts(const fragment_shifts& shifts, const fragment_shift& parent_shift) override;
        void clip_to_first_column(const fragment_shifts& shifts, pixel_t x, pixel_t y, pixel_t column_bottom) override;
    };
} // namespace litehtml

#endif // LITEHTML_RENDER_BLOCK_CONTEXT_H
