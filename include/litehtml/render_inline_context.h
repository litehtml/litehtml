#ifndef LITEHTML_RENDER_INLINE_CONTEXT_H
#define LITEHTML_RENDER_INLINE_CONTEXT_H

#include "iterators.h"
#include "render_block.h"

namespace litehtml
{
    /**
     * An inline formatting context is established by a block container box that contains no block-level boxes.
     * https://www.w3.org/TR/CSS22/visuren.html#inline-formatting
     */
    class render_item_inline_context : public render_item_block
    {
        /**
         *	Structure contains elements with display: inline
         *	members:
         *	- element: 		render_item with display: inline
         *	- boxes: 		rectangles represented inline element content. There are can be many boxes if content
         *			 is split into some lines
         *	- start_box:	the start position of currently calculated box
         */
        struct inlines_item
        {
            std::shared_ptr<render_item> element;
            position::vector             boxes;
            position                     start_box;

            explicit inlines_item(const std::shared_ptr<render_item>& el) :
                element(el)
            {
            }
        };

        void for_each_inline(
            const std::function<void(const std::shared_ptr<render_item>& el, iterator_item_type item_type)>& callback,
            bool const_process) const;

      protected:
        template <class Callback> void for_each_inline_impl(Callback&& callback, bool const_process) const;
        void draw_inline_outlines(uint_ptr hdc, pixel_t x, pixel_t y, const position* clip,
                                  const clipping* clip_chain);

        std::vector<litehtml::line_box> m_line_boxes;
        // Line boxes recycled from a previous layout pass, so their item storage is reused.
        std::vector<litehtml::line_box> m_line_pool;
        // Floats that do not fit the current line and are placed below it when the line finishes.
        std::vector<std::shared_ptr<render_item>> m_pending_floats;
        pixel_t                         m_max_line_width;
        // Cleared bottom of a trailing lone clearing <br> line dropped at end of render.
        pixel_t m_trailing_clear_bottom = 0_px;

        void    calc_intrinsic_size() override;
        pixel_t _render_content(pixel_t x, pixel_t y, bool second_pass, const containing_block_context& self_size,
                                formatting_context* fmt_ctx) override;
        void    fix_line_width(element_float flt, const containing_block_context& self_size,
                               formatting_context* fmt_ctx) override;

        std::vector<line_box_item> finish_last_box(bool end_of_render, const containing_block_context& self_size,
                                                    formatting_context* fmt_ctx);
        void flush_pending_floats(pixel_t top, const containing_block_context& self_size,
                                  formatting_context* fmt_ctx);
        void place_inline(line_box_item item, const containing_block_context& self_size, formatting_context* fmt_ctx);
        pixel_t new_box(const line_box_item& el, const containing_block_context& self_size,
                        formatting_context* fmt_ctx);
        void    apply_vertical_align(vertical_align va, pixel_t baseline_shift = -1_px) override;

      public:
        bool fragments_into_lines() const override
        {
            return true;
        }

        explicit render_item_inline_context(std::shared_ptr<element> src_el) :
            render_item_block(std::move(src_el))
        {
        }

        std::shared_ptr<render_item> clone() override
        {
            return std::make_shared<render_item_inline_context>(src_el());
        }

        void draw_children(uint_ptr hdc, pixel_t x, pixel_t y, const position* clip, draw_flag flag, int zindex,
                           const render_item* stacking_context = nullptr, const clipping* cur_clipping = nullptr,
                           const clipping* abs_clipping = nullptr,
                           const clipping* fixed_clipping = nullptr) override;

        std::optional<pixel_t> get_first_in_flow_baseline() override;
        pixel_t                get_first_baseline() override;
        pixel_t                get_last_baseline() override;
        bool                   has_in_flow_line_boxes() const override;

        void fragment_atoms(pixel_t x, pixel_t y, std::vector<fragment_atom>& atoms) const override;
        void apply_fragment_shifts(const fragment_shifts& shifts, const fragment_shift& parent_shift) override;
    };
} // namespace litehtml

#endif // LITEHTML_RENDER_INLINE_CONTEXT_H
