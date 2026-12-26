#ifndef LITEHTML_RENDER_MULTICOL_H
#define LITEHTML_RENDER_MULTICOL_H

#include "render_block_context.h"

namespace litehtml
{
    /**
     * A multi-column container: a block container whose content is flowed into several column boxes.
     * https://drafts.csswg.org/css-multicol-1/
     *
     * The content is laid out once in a single virtual column of the used column width and the
     * atomic pieces of that flow (line boxes and unbreakable boxes) are then distributed into the
     * real columns. Line breaking only depends on the inline size, which is the same in both
     * layouts. Distribution also reserves cloned block-start/end decorations at column breaks.
     */
    class render_item_multicol : public render_item_block_context
    {
      protected:
        // Used values of the column layout, in the content box coordinate space.
        int              m_column_count = 1;    // N
        pixel_t          m_column_width = 0_px; // W
        pixel_t          m_column_gap   = 0_px; // the used column-gap
        position::vector m_rule_boxes;          // left border box of every column rule

        pixel_t _render_content(pixel_t x, pixel_t y, bool second_pass, const containing_block_context& self_size,
                                formatting_context* fmt_ctx) override;
        void    calc_intrinsic_size() override;

        // Lays out the children in one virtual column and moves their content into the columns.
        // Returns the block position after the segment. A `balanced` segment ignores column-fill:
        // the content before a column-span: all element is always balanced.
        pixel_t layout_columns(bool second_pass, const containing_block_context& self_size, formatting_context* fmt_ctx,
                               pixel_t top, bool balanced = false);
        // Lays out a column-span: all child across the whole content width.
        pixel_t layout_spanner(bool second_pass, const containing_block_context& self_size, formatting_context* fmt_ctx,
                               pixel_t top);
        // The used column height for a balanced or sequentially filled segment.
        pixel_t calc_column_height(const std::vector<fragment_atom>& atoms, pixel_t definite_height) const;
        // Moves every atom into its column; returns the number of columns used.
        int distribute_atoms(const std::vector<fragment_atom>& atoms, pixel_t column_height, pixel_t top,
                             fragment_shifts& shifts) const;
        // Fills m_fragment_boxes of the boxes the content of which spans several columns.
        void build_fragment_boxes(render_item& item, const fragment_shifts& shifts, pixel_t x, pixel_t y, pixel_t top,
                                  pixel_t column_height) const;

        void calc_used_columns(const containing_block_context& self_size);

        // The x offset of a column in the content box coordinate space. Columns are ordered from the
        // inline-start edge, so the first column is the rightmost one in RTL.
        pixel_t column_left(int column) const;
        // The column the shift `dx` moves an atom into.
        int column_of_shift(pixel_t dx) const;

      public:
        explicit render_item_multicol(std::shared_ptr<element> src_el) :
            render_item_block_context(std::move(src_el))
        {
        }

        std::shared_ptr<render_item> clone() override
        {
            return std::make_shared<render_item_multicol>(src_el());
        }

        const position::vector* column_rule_boxes() const override
        {
            return &m_rule_boxes;
        }

        // A multi-column container establishes its own formatting context, so it is an unbreakable
        // atom for an enclosing multi-column container.
        void fragment_atoms(pixel_t /*x*/, pixel_t y, std::vector<fragment_atom>& atoms) const override
        {
            push_self_fragment_atom(y, atoms);
        }
    };
} // namespace litehtml

#endif // LITEHTML_RENDER_MULTICOL_H
