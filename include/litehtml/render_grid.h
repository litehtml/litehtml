#ifndef LITEHTML_RENDER_GRID_H
#define LITEHTML_RENDER_GRID_H

#include "render_flex.h"

namespace litehtml
{
    class render_item_grid : public render_item_flex
    {
        std::optional<grid_inherited_axis> m_inherited_columns;
        std::optional<grid_inherited_axis> m_inherited_rows;
        std::vector<grid_area>             m_placed_areas;

        struct positioned_axis
        {
            grid_track_list      names;
            int                  explicit_tracks = 0;
            int                  first_track     = 0;
            std::vector<pixel_t> starts;
            std::vector<pixel_t> ends;
        };
        std::optional<positioned_axis> m_positioned_columns;
        std::optional<positioned_axis> m_positioned_rows;
        std::optional<pixel_t>         m_first_baseline;
        std::optional<pixel_t>         m_last_alignment_baseline;

        std::optional<position> positioned_grid_area(const std::shared_ptr<render_item>& el,
                                                     const position&                     padding_box) const override;
        void                    calc_intrinsic_size() override;
        pixel_t _render_content(pixel_t x, pixel_t y, bool second_pass, const containing_block_context& self_size,
                                formatting_context* fmt_ctx) override;

      public:
        bool is_subgrid(bool columns) const override
        {
            return (columns ? css().get_grid_template_columns() : css().get_grid_template_rows()).is_subgrid();
        }
        void set_grid_axes(const std::function<grid_inherited_axis(bool)>& make_axis) override
        {
            m_inherited_columns = make_axis(true);
            m_inherited_rows    = make_axis(false);
        }
        const std::vector<grid_area>* subgrid_row_areas() const override
        {
            return is_subgrid(false) ? &m_placed_areas : nullptr;
        }

        std::optional<pixel_t> get_first_in_flow_baseline() override;
        pixel_t                get_first_baseline() override;
        pixel_t                get_last_baseline() override;
        pixel_t                get_last_baseline_for_alignment() override;
        bool                   has_in_flow_line_boxes() const override
        {
            return m_first_baseline.has_value();
        }

        explicit render_item_grid(std::shared_ptr<element> src_el) :
            render_item_flex(std::move(src_el))
        {
        }
        std::shared_ptr<render_item> init() override
        {
            auto result = render_item_flex::init();
            src_el()->add_render(result);
            return result;
        }
        std::shared_ptr<render_item> clone() override
        {
            return std::make_shared<render_item_grid>(src_el());
        }
    };
} // namespace litehtml

#endif // LITEHTML_RENDER_GRID_H
