#ifndef LITEHTML_RENDER_TABLE_H
#define LITEHTML_RENDER_TABLE_H

#include "render_item.h"
#include <tuple>

namespace litehtml
{
    class render_item_table_part : public render_item
    {
      protected:
        // Cell areas this part's background is painted over. CSS 2.1 17.5.1 paints the column,
        // column group, row and row group backgrounds behind the cells, in the area of the cells.
        position::vector m_paint_boxes;
        // The part's own box: the background is positioned in it, the cells above clip it.
        position m_background_origin;

        void calc_intrinsic_size() override {}

      public:
        explicit render_item_table_part(std::shared_ptr<element> src_el) :
            render_item(std::move(src_el))
        {
        }

        std::shared_ptr<render_item> clone() override
        {
            return std::make_shared<render_item_table_part>(src_el());
        }
        position::vector& paint_boxes()
        {
            return m_paint_boxes;
        }
        void set_background_origin(const position& box)
        {
            m_background_origin = box;
        }
        bool background_origin_box(position& box) const override
        {
            if(m_background_origin.width <= 0_px || m_background_origin.height <= 0_px)
            {
                return false;
            }
            box = m_background_origin;
            return true;
        }
        bool outline_border_box(position& box) const override;
        bool for_inline_boxes(
            const std::function<bool(const position& box, bool first, bool last)>& process) const override;
    };

    class render_item_table : public render_item
    {
      protected:
        // A table part together with the grid area its background belongs to
        struct part_paint_area
        {
            std::shared_ptr<render_item_table_part> el;
            int                                     first_row;
            int                                     row_count;
            int                                     first_column;
            int                                     column_count;
        };

        // data for table rendering
        std::unique_ptr<table_grid> m_grid;
        pixel_t                     m_border_spacing_x;
        pixel_t                     m_border_spacing_y;
        // Column groups are painted below the columns, so they are kept apart.
        std::vector<part_paint_area> m_column_group_areas;
        std::vector<part_paint_area> m_column_areas;
        std::vector<part_paint_area> m_row_group_areas;

        std::tuple<pixel_t, pixel_t> calc_table_spacings() const;
        // Resolves the collapsed borders and gives the table the half of the outer ones that its box
        // holds (CSS 2.1 17.6.2); restores the style's borders in the separated model.
        void update_collapsed_borders();
        // Gives every cell the outlines of its style again; the previous layout left the cells with
        // the collapsed halves of their borders, which the table's width measurement does not expect.
        void reset_cell_outlines();
        // Sets the box a part's background is positioned in and the cell areas it is painted over
        // (CSS 2.1 17.5.1).
        void fill_part_paint_boxes(const part_paint_area& area, pixel_t top_offset);
        // True when the cell is an empty (or invisible) cell with empty-cells:hide: no borders or
        // background are drawn and its area is transparent down to the table background
        // (CSS 2.1 17.5.1 point 6, 17.6.1.1).
        bool cell_is_transparent(const table_cell& cell) const;
        // True when every grid column the cell covers is collapsed (visibility: collapse).
        bool cell_in_collapsed_columns(int col, int colspan) const;
        void draw_part_background(uint_ptr hdc, const part_paint_area& area, const position& pos, const position* clip,
                                  const clipping* cur_clipping);
        // The borders of the columns and their groups, one entry per column.
        void collect_column_borders(std::vector<borders>& column_borders,
                                    std::vector<borders>& column_group_borders) const;

        void    calc_intrinsic_size() override;
        pixel_t _render(pixel_t x, pixel_t y, const containing_block_context& containing_block_size,
                        formatting_context* fmt_ctx, bool second_pass) override;

      public:
        explicit render_item_table(std::shared_ptr<element> src_el);

        std::shared_ptr<render_item> clone() override
        {
            return std::make_shared<render_item_table>(src_el());
        }
        void draw_children(uint_ptr hdc, pixel_t x, pixel_t y, const position* clip, draw_flag flag, int zindex,
                           const render_item* stacking_context = nullptr, const clipping* cur_clipping = nullptr,
                           const clipping* abs_clipping = nullptr, const clipping* fixed_clipping = nullptr) override;
        std::shared_ptr<element> get_child_by_point(
            pixel_t x, pixel_t y, pixel_t client_x, pixel_t client_y, pixel_t doc_x, pixel_t doc_y, draw_flag flag,
            int zindex, const std::function<bool(const std::shared_ptr<render_item>&)>& check,
            const render_item* stacking_context = nullptr) override;
        pixel_t                      get_draw_vertical_offset() override;
        pixel_t                      get_draw_vertical_bottom_offset() override;
        bool                         paints_collapsed_borders() const override;
        bool                         ignores_padding() const override;
        pixel_t                      captions_height() const override;
        std::shared_ptr<render_item> init() override;
        // CSS 2.1 10.8.1: the baseline of a table is the baseline of its first row.
        std::optional<pixel_t> get_first_in_flow_baseline() override;
        pixel_t                get_first_baseline() override;
        pixel_t                get_last_baseline() override;
    };

    class render_item_table_row : public render_item_table_part
    {
      public:
        explicit render_item_table_row(std::shared_ptr<element> src_el) :
            render_item_table_part(std::move(src_el))
        {
        }

        std::shared_ptr<render_item> clone() override
        {
            return std::make_shared<render_item_table_row>(src_el());
        }
        bool is_point_inside(pixel_t x, pixel_t y) const override;
    };
} // namespace litehtml

#endif // LITEHTML_RENDER_TABLE_H
