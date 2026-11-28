#include "render_table.h"
#include "document.h"
#include "iterators.h"
#include "pixel_type.h"

namespace
{
    // The row group box a table row belongs to, if it is in one.
    std::shared_ptr<litehtml::render_item> find_row_group(const std::shared_ptr<litehtml::render_item>& row)
    {
        for(auto el = row->parent(); el; el = el->parent())
        {
            const auto display = el->src_el()->css().get_display();
            if(litehtml::is_one_of(display, litehtml::display_table_row_group, litehtml::display_table_header_group,
                                   litehtml::display_table_footer_group))
            {
                return el;
            }
            if(litehtml::is_one_of(display, litehtml::display_table, litehtml::display_inline_table))
            {
                break;
            }
        }
        return nullptr;
    }

    // CSS 2.1 17.5.3: in a table cell only top, middle, bottom and baseline apply. sub, super,
    // text-top, text-bottom and <length>/<percentage> values align the cell at the baseline.
    litehtml::vertical_align cell_vertical_align(const litehtml::render_item& cell)
    {
        switch(cell.src_el()->css().get_vertical_align())
        {
        case litehtml::va_top:
            return litehtml::va_top;
        case litehtml::va_middle:
            return litehtml::va_middle;
        case litehtml::va_bottom:
            return litehtml::va_bottom;
        default:
            return litehtml::va_baseline;
        }
    }
} // namespace

litehtml::render_item_table::render_item_table(std::shared_ptr<element> _src_el) :
    render_item(std::move(_src_el)),
    m_border_spacing_x(0),
    m_border_spacing_y(0)
{
}

std::tuple<litehtml::pixel_t, litehtml::pixel_t> litehtml::render_item_table::calc_table_spacings() const
{
    pixel_t table_width_spacing  = 0_px;
    pixel_t table_height_spacing = 0_px;
    if(src_el()->css().get_border_collapse() == border_collapse_separate)
    {
        table_width_spacing  = m_border_spacing_x * pixel_t(m_grid->cols_count() + 1);
        table_height_spacing = m_border_spacing_y * pixel_t(m_grid->rows_count() + 1);
    } else
    {
        // In the collapsing model the grid lines are the center lines of the collapsed borders and
        // the table's box holds half of the outer ones (CSS 2.1 17.6.2).
        std::vector<borders> column_borders;
        std::vector<borders> column_group_borders;
        collect_column_borders(column_borders, column_group_borders);
        m_grid->calc_collapsed_borders(get_styled_borders(), column_borders, column_group_borders);

        if(m_grid->cols_count())
        {
            table_width_spacing =
                (m_grid->collapsed_left() + m_grid->collapsed_right()) / 2 - border_left() - border_right();
        }
        if(m_grid->rows_count())
        {
            table_height_spacing =
                (m_grid->collapsed_top() + m_grid->collapsed_bottom()) / 2 - border_top() - border_bottom();
        }
    }

    return {table_width_spacing, table_height_spacing};
}

void litehtml::render_item_table::collect_column_borders(std::vector<borders>& column_borders,
                                                         std::vector<borders>& column_group_borders) const
{
    const int cols_count = m_grid->cols_count();
    column_borders.assign(static_cast<size_t>(cols_count), borders());
    column_group_borders.assign(static_cast<size_t>(cols_count), borders());

    const auto fill = [cols_count](std::vector<borders>& target, const part_paint_area& area) {
        const borders borders_of_part = area.el->get_styled_borders();
        for(int i = 0; i < area.column_count; i++)
        {
            const int col = area.first_column + i;
            if(col >= 0 && col < cols_count)
            {
                target[col] = borders_of_part;
            }
        }
    };

    for(const auto& area : m_column_areas)
    {
        // A column group without columns is painted as a column area too, but its border competes
        // with the column group priority.
        if(area.el->src_el()->css().get_display() == display_table_column)
        {
            fill(column_borders, area);
        } else
        {
            fill(column_group_borders, area);
        }
    }
    for(const auto& area : m_column_group_areas)
    {
        fill(column_group_borders, area);
    }
}

litehtml::pixel_t litehtml::render_item_table::_render(pixel_t x, pixel_t y,
                                                       const containing_block_context& containing_block_size,
                                                       formatting_context*             fmt_ctx, bool /*second_pass*/)
{
    if(!m_grid)
    {
        return 0_px;
    }

    containing_block_context self_size = calculate_containing_block_context(containing_block_size);

    // Calculate table spacing
    auto [table_width_spacing, table_height_spacing] = calc_table_spacings();

    // If the 'table' or 'inline-table' element's 'width' property has a computed value (W) other than 'auto', the used
    // width is the greater of W, CAPMIN, and the minimum width required by all the columns plus cell spacing or borders
    // (MIN). If the used width is greater than MIN, the extra width should be distributed over the columns.
    //
    // If the 'table' or 'inline-table' element has 'width: auto', the used width is the greater of the table's
    // containing block width, CAPMIN, and MIN. However, if either CAPMIN or the maximum width required by the columns
    // plus cell spacing or borders (MAX) is less than that of the containing block, use max(MAX, CAPMIN).

    pixel_t table_width     = 0_px;
    pixel_t min_table_width = 0_px;
    pixel_t max_table_width = 0_px;

    if(self_size.width.type == containing_block_context::cbc_value_type_absolute)
    {
        table_width = m_grid->calc_table_width(self_size.render_width.value - table_width_spacing, false,
                                               css().get_table_layout(), min_table_width, max_table_width);
    } else
    {
        table_width = m_grid->calc_table_width(self_size.render_width.value - table_width_spacing,
                                               self_size.width.type == containing_block_context::cbc_value_type_auto,
                                               css().get_table_layout(), min_table_width, max_table_width);
    }

    // With no columns there is no grid content to size; a specified table width still applies.
    if(m_grid->cols_count() == 0 && self_size.width.type == containing_block_context::cbc_value_type_absolute)
    {
        table_width = self_size.render_width.value - table_width_spacing;
    }

    min_table_width += table_width_spacing;
    max_table_width += table_width_spacing;
    table_width     += table_width_spacing;

    // CSS 2.1 17.5.2: the used table width is also constrained by CAPMIN, the minimum width required by the
    // caption. Captions are rendered as wide as the table's border box, so widen the table when it is narrower
    // than its caption.
    pixel_t caption_min_width = 0_px;
    for(const auto& caption : m_grid->captions())
    {
        caption_min_width = std::max(caption_min_width, caption->get_intrinsic_min_size().width);
    }
    if(const pixel_t required_width = caption_min_width - (m_padding.width() + m_borders.width());
       required_width > table_width)
    {
        const pixel_t delta = required_width - table_width;
        if(m_grid->cols_count() > 0)
        {
            m_grid->distribute_width(delta, 0, m_grid->cols_count() - 1);
        }
        table_width     = required_width;
        min_table_width = std::max(min_table_width, table_width);
        max_table_width = std::max(max_table_width, table_width);
    }

    m_grid->calc_horizontal_positions(m_borders, src_el()->css().get_border_collapse(), m_border_spacing_x);

    // Widest row of rendered cell contents, used to report the table's real extent
    pixel_t used_content_width = 0_px;
    bool    has_floats         = false;

    // calc_table_spacings() already refreshed the collapsed-border cache above
    // when in the collapsing model.
    const bool collapse = src_el()->css().get_border_collapse() == border_collapse_collapse;
    for(int row = 0; row < m_grid->rows_count(); row++)
    {
        for(int col = 0; col < m_grid->cols_count(); col++)
        {
            table_cell* cell = m_grid->cell(col, row);
            if(!cell->el)
            {
                continue;
            }
            if(collapse)
            {
                // The cell box straddles the grid lines and paints the collapsed borders of its
                // slot; one thinner than its neighbour's lies inside the wider one (CSS 2.1 17.6.2).
                const borders& collapsed = m_grid->collapsed_borders(col, row);
                margins        box_borders;
                box_borders.left   = collapsed.left.width;
                box_borders.right  = collapsed.right.width;
                box_borders.top    = collapsed.top.width;
                box_borders.bottom = collapsed.bottom.width;
                cell->el->override_borders(box_borders);
                cell->el->set_paint_borders(collapsed);
            } else
            {
                cell->el->clear_borders_override(cell->borders);
                cell->el->reset_paint_borders();
            }
        }
    }
    auto cell_height = [&](int col, int row, pixel_t baseline_shift = 0_px) {
        const table_cell* cell   = m_grid->cell(col, row);
        pixel_t           height = cell->el->height() + baseline_shift;
        // On a table cell the height property is a minimum row height, not a
        // replacement for the content height. Baseline alignment moves the
        // content, not this minimum.
        const auto& css_height = cell->el->css().get_height();
        if(!css_height.is_predefined() && !css_height.has_percentage())
        {
            const pixel_t specified =
                src_el()->get_document()->to_pixels(css_height, cell->el->css().get_font_metrics(), 0_px) +
                cell->el->render_offset_height();
            height = std::max(height, specified);
        }
        if(collapse)
        {
            // height() includes the collapsed borders the cell item was given; the row only holds
            // half of them (CSS 2.1 17.6.2).
            const borders& collapsed  = m_grid->collapsed_borders(col, row);
            height                   -= (collapsed.top.width + collapsed.bottom.width) / 2;
        }
        return height;
    };

    // render cells with computed width
    for(int row = 0; row < m_grid->rows_count(); row++)
    {
        m_grid->row(row).height   = 0;
        pixel_t row_content_width = 0_px;
        for(int col = 0; col < m_grid->cols_count(); col++)
        {
            table_cell* cell = m_grid->cell(col, row);
            if(cell->el)
            {
                int span_col = col + cell->colspan - 1;
                if(span_col >= m_grid->cols_count())
                {
                    span_col = m_grid->cols_count() - 1;
                }
                pixel_t box_left  = m_grid->column(col).left;
                pixel_t box_right = m_grid->column(span_col).right;
                if(collapse)
                {
                    const borders& collapsed  = m_grid->collapsed_borders(col, row);
                    box_left                 -= collapsed.left.width / 2;
                    box_right                += collapsed.right.width / 2;
                }
                pixel_t cell_width = box_right - box_left;

                pixel_t cell_ret = cell->el->render(box_left, 0_px, self_size.new_width(cell_width), fmt_ctx, true);
                // A pixel-width cell that was shrunk below its preferred width uses all of its width
                const css_length& cell_css_width = cell->el->css().get_width();
                if(!cell_css_width.is_predefined() && !cell_css_width.has_percentage())
                {
                    cell_ret = std::max(cell_ret, cell_css_width.calc_percent(0_px) + cell->el->render_offset_width());
                }
                row_content_width += std::min(cell_width, cell_ret);
                has_floats         = has_floats || std::any_of(cell->el->children().begin(), cell->el->children().end(),
                                                               [](const std::shared_ptr<render_item>& child) {
                                                           return child->src_el()->is_float();
                                                               });
                cell->el->pos().width = cell_width - cell->el->content_offset_width();

                if(cell->rowspan <= 1)
                {
                    m_grid->row(row).height = std::max(m_grid->row(row).height, cell_height(col, row));
                }
            }
        }
        used_content_width = std::max(used_content_width, row_content_width);
    }

    const auto spanned_rows_height = [&](int first_row, int last_row) {
        pixel_t height = m_border_spacing_y * pixel_t(last_row - first_row);
        for(int row = first_row; row <= last_row; row++)
        {
            height += m_grid->row(row).height;
        }
        return height;
    };
    const auto last_spanned_row = [&](int row, const table_cell& cell) {
        return std::min(row + cell.rowspan - 1, m_grid->rows_count() - 1);
    };

    // CSS 2.1 17.5.3: the row baseline is the largest distance between the top of the row and the
    // baseline over the cells aligned at the baseline. A row without such cells uses the bottom
    // content edge of its lowest cell.
    for(int row = 0; row < m_grid->rows_count(); row++)
    {
        pixel_t row_baseline = 0_px;
        bool    has_baseline = false;
        for(int col = 0; col < m_grid->cols_count(); col++)
        {
            table_cell* cell = m_grid->cell(col, row);
            if(!cell || !cell->el || cell_vertical_align(*cell->el) != va_baseline)
            {
                continue;
            }
            // In the collapsing model the cell box holds half of the collapsed top border above the
            // row's grid line (CSS 2.1 17.6.2), so its baseline is that much closer to the row top.
            const auto baseline = cell->el->get_first_in_flow_baseline();
            cell->baseline = baseline ? *baseline : cell->el->content_offset_top() + cell->el->pos().height;
            if(collapse)
            {
                cell->baseline -= m_grid->collapsed_borders(col, row).top.width / 2;
            }
            row_baseline = std::max(row_baseline, cell->baseline);
            has_baseline = true;
        }
        m_grid->row(row).baseline = has_baseline ? row_baseline : m_grid->row(row).height;
    }

    for(int row = 0; row < m_grid->rows_count(); row++)
    {
        for(int col = 0; col < m_grid->cols_count(); col++)
        {
            const table_cell* cell = m_grid->cell(col, row);
            if(cell && cell->el && cell->rowspan <= 1 && cell_vertical_align(*cell->el) == va_baseline)
            {
                const pixel_t shift = m_grid->row(row).baseline - cell->baseline;
                m_grid->row(row).height = std::max(m_grid->row(row).height, cell_height(col, row, shift));
            }
        }
    }

    // Distribute spanning cells after baseline alignment has established the minimum heights of
    // single-row cells. The space between rows is already part of a spanning cell's height.
    for(int col = 0; col < m_grid->cols_count(); col++)
    {
        for(int row = 0; row < m_grid->rows_count(); row++)
        {
            const table_cell* cell = m_grid->cell(col, row);
            if(!cell || !cell->el || cell->rowspan <= 1)
            {
                continue;
            }
            const int     span_row = last_spanned_row(row, *cell);
            const pixel_t shift    = cell_vertical_align(*cell->el) == va_baseline
                                         ? m_grid->row(row).baseline - cell->baseline
                                         : 0_px;
            const pixel_t needed   = cell_height(col, row, shift);
            const pixel_t height   = spanned_rows_height(row, span_row);
            if(height < needed)
            {
                m_grid->row(span_row).height += needed - height;
            }
        }
    }

    pixel_t natural_table_height = table_height_spacing;
    for(int row = 0; row < m_grid->rows_count(); row++)
    {
        natural_table_height += m_grid->row(row).height;
    }

    // CSS 2.1 17.4: the caption boxes are block boxes inside the table wrapper, placed above or
    // below the table box. Their margins do not collapse with the table's margins.
    const pixel_t caption_x     = -(m_borders.left + m_padding.left);
    const pixel_t caption_width = table_width + m_padding.width() + m_borders.width();
    pixel_t       top_caption_y = -(m_borders.top + m_padding.top);
    pixel_t       top_captions  = 0_px;

    for(auto& caption : m_grid->captions())
    {
        if(caption->css().get_caption_side() == caption_side_top)
        {
            caption->render(caption_x, top_caption_y, self_size.new_width(caption_width), fmt_ctx);
            top_caption_y += caption->height();
            top_captions  += caption->height();
        }
    }

    m_grid->top_captions_height(top_captions);

    // Flex and grid layout hand a table item the definite size of its wrapper box, which contains
    // the caption boxes. Measure them first so the table box gets the remaining height.
    const bool exact_wrapper_height =
        (containing_block_size.size_mode & containing_block_context::size_mode_exact_height) != 0;
    pixel_t measured_bottom_captions = 0_px;
    if(exact_wrapper_height)
    {
        for(auto& caption : m_grid->captions())
        {
            if(caption->css().get_caption_side() == caption_side_bottom)
            {
                // The final position depends on the table box height, so measure the height only.
                caption->render(caption_x, 0_px, self_size.new_width(caption_width), fmt_ctx);
                measured_bottom_captions += caption->height();
            }
        }
    }

    // calculate minimum height from m_css.get_min_height()
    pixel_t min_height = 0_px;
    if(!src_el()->css().get_min_height().is_predefined() && src_el()->css().get_min_height().has_percentage())
    {
        min_height = src_el()->css().get_min_height().calc_percent(containing_block_size.height);
    } else
    {
        min_height = static_cast<pixel_t>(src_el()->css().get_min_height().val());
    }

    // calculate block height
    pixel_t block_height = 0_px;
    if(self_size.height.type != containing_block_context::cbc_value_type_auto && self_size.height.value > 0_px)
    {
        if(exact_wrapper_height)
        {
            // The exact size is the wrapper's; the table box keeps the height left over after the
            // captions (and, with border-box sizing, after the table's own padding and borders).
            // A specified min-height applies to the flex/grid item, i.e. to the wrapper.
            block_height =
                std::max(self_size.height.value, min_height) - (top_captions + measured_bottom_captions);
            if(src_el()->css().get_box_sizing() == box_sizing_border_box)
            {
                block_height -= (m_padding.height() + m_borders.height());
            }
        } else
        {
            // The height property sizes the table box; only border-box sizing has to remove the
            // table's own padding and borders from it (CSS 2.1 17.5.3).
            block_height = self_size.height.value;
            if(src_el()->css().get_box_sizing() == box_sizing_border_box)
            {
                block_height -= (m_padding.height() + m_borders.height());
            }
        }
        block_height = std::max(block_height, 0_px);
    }

    pixel_t minimum_table_height = exact_wrapper_height ? block_height : std::max(block_height, min_height);

    m_grid->calc_rows_height(minimum_table_height - table_height_spacing, m_border_spacing_y);
    m_grid->calc_vertical_positions(m_borders, src_el()->css().get_border_collapse(), m_border_spacing_y);

    pixel_t table_height = 0_px;

    // place cells vertically
    for(int col = 0; col < m_grid->cols_count(); col++)
    {
        for(int row = 0; row < m_grid->rows_count(); row++)
        {
            table_cell* cell = m_grid->cell(col, row);
            if(cell->el)
            {
                int span_row = row + cell->rowspan - 1;
                if(span_row >= m_grid->rows_count())
                {
                    span_row = m_grid->rows_count() - 1;
                }
                pixel_t box_top    = m_grid->row(row).top;
                pixel_t box_bottom = m_grid->row(span_row).bottom;
                if(collapse)
                {
                    // The collapsed border is centered on the grid line.
                    const borders& collapsed  = m_grid->collapsed_borders(col, row);
                    box_top                  -= collapsed.top.width / 2;
                    box_bottom               += collapsed.bottom.width / 2;
                }
                // CSS 2.1 17.5.3: a baseline aligned cell is put on the baseline of the first row
                // it spans.
                pixel_t baseline_shift = -1_px;
                if(cell_vertical_align(*cell->el) == va_baseline)
                {
                    baseline_shift = m_grid->row(row).baseline - cell->baseline;
                }
                cell->el->pos().y = box_top + cell->el->content_offset_top();
                cell->el->pos().height =
                    box_bottom - box_top - cell->el->content_offset_top() - cell->el->content_offset_bottom();
                table_height = std::max(table_height, m_grid->row(span_row).bottom);
                cell->el->invalidate_layout();
                cell->el->apply_vertical_align(baseline_shift);
            }
        }
    }

    if(collapse)
    {
        if(m_grid->rows_count())
        {
            table_height += m_grid->collapsed_bottom() / 2 - border_bottom();
        }
    } else
    {
        table_height += m_border_spacing_y;
    }

    // A table without rows still has its specified/minimum height.
    if(m_grid->rows_count() == 0)
    {
        table_height = std::max(table_height, minimum_table_height);
    }

    if(collapse)
    {
        // The cells are laid out; only the painted borders are the collapsed ones from now on.
        for(int row = 0; row < m_grid->rows_count(); row++)
        {
            for(int col = 0; col < m_grid->cols_count(); col++)
            {
                if(table_cell* cell = m_grid->cell(col, row); cell->el)
                {
                    cell->el->clear_borders_override(cell->borders);
                }
            }
        }
    }

    if(top_captions != 0_px)
    {
        // Move the table grid below the captions.
        for(int row = 0; row < m_grid->rows_count(); row++)
        {
            m_grid->row(row).el_row->pos().y += top_captions;
            for(int col = 0; col < m_grid->cols_count(); col++)
            {
                table_cell* cell = m_grid->cell(col, row);
                if(cell->el)
                {
                    cell->el->pos().y += top_captions;
                }
            }
        }
    }

    // CSS 2.1 17.5.1: the column and column-group backgrounds are painted behind the cells, over the
    // area of the cells. They cover every row of the columns they span and never bleed into the
    // border spacing.
    auto fill_paint_boxes = [&](const std::vector<part_paint_area>& areas) {
        for(const auto& area : areas)
        {
            position::vector& boxes = area.el->paint_boxes();
            boxes.clear();
            if(!area.el->src_el()->get_background())
            {
                continue;
            }
            const int last_column = std::min(area.first_column + area.column_count, m_grid->cols_count());
            for(int col = std::max(area.first_column, 0); col < last_column; col++)
            {
                for(int row = 0; row < m_grid->rows_count(); row++)
                {
                    position box;
                    box.x      = m_grid->column(col).left;
                    box.width  = m_grid->column(col).width;
                    box.y      = m_grid->row(row).top + top_captions;
                    box.height = m_grid->row(row).bottom - m_grid->row(row).top;
                    if(collapse)
                    {
                        // The column boxes have to cover the table border box, which holds half of the
                        // outer collapsed borders (CSS 2.1 17.6.2).
                        if(row == 0)
                        {
                            box.y      -= m_grid->collapsed_top() / 2;
                            box.height += m_grid->collapsed_top() / 2;
                        }
                        if(row == m_grid->rows_count() - 1)
                        {
                            box.height += m_grid->collapsed_bottom() / 2;
                        }
                    }
                    boxes.push_back(box);
                }
            }
        }
    };
    fill_paint_boxes(m_column_group_areas);
    fill_paint_boxes(m_column_areas);

    pixel_t bottom_captions    = 0_px;
    pixel_t bottom_caption_y   = top_captions + table_height + m_padding.bottom + m_borders.bottom;

    for(auto& caption : m_grid->captions())
    {
        if(caption->css().get_caption_side() == caption_side_bottom)
        {
            caption->render(caption_x, bottom_caption_y, self_size.new_width(caption_width), fmt_ctx);
            bottom_caption_y += caption->height();
            bottom_captions  += caption->height();
        }
    }
    m_grid->bottom_captions_height(bottom_captions);

    m_pos.move_to(x + content_offset_left(), y + content_offset_top());
    m_pos.width                = table_width;
    m_pos.height               = table_height + top_captions + bottom_captions;
    m_intrinsic_content_height = std::max(0_px, natural_table_height + top_captions + bottom_captions);

    if(self_size.width.type == containing_block_context::cbc_value_type_absolute)
    {
        return table_width + content_offset_width();
    }
    // Content is wider than the available width and wraps (e.g. floats): report the extent actually used
    if(has_floats && max_table_width > table_width)
    {
        return std::min(used_content_width + table_width_spacing, table_width) + content_offset_width();
    }
    return std::min(max_table_width + content_offset_width(), table_width + content_offset_width());
}

void litehtml::render_item_table::calc_intrinsic_size()
{
    if(!m_grid)
    {
        return;
    }

    auto [table_width_spacing, table_height_spacing] = calc_table_spacings();

    pixel_t table_width = 0_px;

    if(!css().get_width().is_predefined() && !css().get_width().has_percentage())
    {
        if(css().get_table_layout() == table_layout_fixed)
        {
            // A fixed table with an explicit width contributes that width (or the sum
            // of a wider set of pixel columns) without measuring cell content.
            const pixel_t specified_width =
                src_el()->get_document()->to_pixels(css().get_width(), css().get_font_metrics(), 0_px) -
                box_sizing_width();
            table_width = m_grid->calc_fixed_table_width(std::max(specified_width - table_width_spacing, 0_px),
                                                         m_intrinsic_min_size.width, m_intrinsic_max_size.width);
        } else
        {
            table_width = m_grid->calc_table_width({}, false, css().get_table_layout(), m_intrinsic_min_size.width,
                                                   m_intrinsic_max_size.width);
        }
    } else
    {
        table_width = m_grid->calc_table_width({}, css().get_width().is_predefined(), css().get_table_layout(),
                                               m_intrinsic_min_size.width, m_intrinsic_max_size.width);
    }

    for(int row = 0; row < m_grid->rows_count(); row++)
    {
        pixel_t min_row_height = 0_px;
        pixel_t max_row_height = 0_px;
        for(int col = 0; col < m_grid->cols_count(); col++)
        {
            table_cell* cell = m_grid->cell(col, row);
            if(cell && cell->el)
            {
                min_row_height = std::max(min_row_height, cell->el->get_intrinsic_min_size().height);
                max_row_height = std::max(max_row_height, cell->el->get_intrinsic_max_size().height);
            }
        }
        m_intrinsic_min_size.height += min_row_height;
        m_intrinsic_max_size.height += max_row_height;
    }

    m_intrinsic_min_size.width  += table_width_spacing + content_offset_width();
    m_intrinsic_max_size.width  += table_width_spacing + content_offset_width();
    m_intrinsic_min_size.height += table_height_spacing + content_offset_height();
    m_intrinsic_max_size.height += table_height_spacing + content_offset_height();

    // CSS 2.1 17.5.2: CAPMIN, the minimum width required by the caption, contributes to the table width.
    for(const auto& caption : m_grid->captions())
    {
        m_intrinsic_min_size.width = std::max(m_intrinsic_min_size.width, caption->get_intrinsic_min_size().width);
        m_intrinsic_max_size.width = std::max(m_intrinsic_max_size.width, caption->get_intrinsic_max_size().width);
    }
}

std::shared_ptr<litehtml::render_item> litehtml::render_item_table::init()
{
    // Initialize Grid
    m_grid = std::make_unique<table_grid>();

    go_inside_table      table_selector;
    table_rows_selector  row_selector;
    table_cells_selector cell_selector;

    elements_iterator row_iter(false, &table_selector, &row_selector);

    // CSS 2.1 17.2: the table header group is placed before all other row groups and rows, the
    // table footer group after them. Only the first group of each kind is used that way; further
    // ones behave as ordinary row groups (17.2.1). The rows are collected first, so the grid is
    // built in that order regardless of the document order of the groups.
    struct table_row_entry
    {
        std::shared_ptr<render_item> row;
        std::shared_ptr<render_item> group;
    };
    std::vector<table_row_entry> rows;

    row_iter.process(shared_from_this(), [&](std::shared_ptr<render_item>& el, iterator_item_type /*item_type*/) {
        rows.push_back({el, find_row_group(el)});
    });

    const auto first_group_of_display = [&rows](style_display display) {
        for(const auto& entry : rows)
        {
            if(entry.group && entry.group->src_el()->css().get_display() == display)
            {
                return entry.group;
            }
        }
        return std::shared_ptr<render_item>();
    };
    const auto header_group = first_group_of_display(display_table_header_group);
    const auto footer_group = first_group_of_display(display_table_footer_group);

    const auto add_row = [&](const table_row_entry& entry) {
        m_grid->begin_row(entry.row);

        elements_iterator cell_iter(true, &table_selector, &cell_selector);
        cell_iter.process(entry.row, [&](std::shared_ptr<render_item>& el, iterator_item_type item_type) {
            if(item_type != iterator_item_type_end_parent)
            {
                el = el->init();
                m_grid->add_cell(el);
            }
        });
    };

    for(const auto& entry : rows)
    {
        if(entry.group && entry.group == header_group)
        {
            add_row(entry);
        }
    }
    for(const auto& entry : rows)
    {
        if(!entry.group || (entry.group != header_group && entry.group != footer_group))
        {
            add_row(entry);
        }
    }
    for(const auto& entry : rows)
    {
        if(entry.group && entry.group == footer_group)
        {
            add_row(entry);
        }
    }

    for(auto& el : m_children)
    {
        if(el->src_el()->css().get_display() == display_table_caption)
        {
            el = el->init();
            m_grid->captions().push_back(el);
        }
    }

    std::vector<css_length> column_widths;
    std::vector<bool>       column_widths_from_col;
    m_column_group_areas.clear();
    m_column_areas.clear();
    int  column_index = 0;
    auto add_columns  = [&](const std::shared_ptr<render_item>& el, const css_length& width, bool from_col) {
        const int span = std::max(1, atoi(el->src_el()->get_attr("span", "1")));
        column_widths.insert(column_widths.end(), span, width);
        column_widths_from_col.insert(column_widths_from_col.end(), span, from_col);
        m_column_areas.push_back({std::static_pointer_cast<render_item_table_part>(el), column_index, span});
        column_index += span;
    };
    for(const auto& el : m_children)
    {
        if(el->src_el()->css().get_display() == display_table_column)
        {
            add_columns(el, el->src_el()->css().get_width(), true);
        } else if(el->src_el()->css().get_display() == display_table_column_group)
        {
            const int group_first_column = column_index;
            bool      has_columns        = false;
            for(const auto& col : el->children())
            {
                if(col->src_el()->css().get_display() == display_table_column)
                {
                    has_columns = true;
                    add_columns(col, col->src_el()->css().get_width(), true);
                }
            }
            if(!has_columns)
            {
                // A column-group width is not a column width in fixed layout.
                add_columns(el, el->src_el()->css().get_width(), false);
            }
            if(column_index > group_first_column)
            {
                m_column_group_areas.push_back({std::static_pointer_cast<render_item_table_part>(el),
                                                group_first_column, column_index - group_first_column});
            }
        }
    }
    m_grid->set_column_widths(std::move(column_widths), std::move(column_widths_from_col));

    m_grid->finish(src_el()->css().get_table_layout());

    if(src_el()->css().get_border_collapse() == border_collapse_separate)
    {
        auto          fm   = css().get_font_metrics();
        document::ptr doc  = src_el()->get_document();
        m_border_spacing_x = doc->to_pixels(src_el()->css().get_border_spacing_x(), fm, 0_px);
        m_border_spacing_y = doc->to_pixels(src_el()->css().get_border_spacing_y(), fm, 0_px);
    } else
    {
        m_border_spacing_x = 0_px;
        m_border_spacing_y = 0_px;
    }

    src_el()->add_render(shared_from_this());

    return shared_from_this();
}

void litehtml::render_item_table::draw_children(uint_ptr hdc, pixel_t x, pixel_t y, const position* clip,
                                                draw_flag flag, int zindex, const render_item* stacking_context,
                                                const clipping* cur_clipping, const clipping* abs_clipping)
{
    if(!m_grid)
    {
        return;
    }

    position pos  = m_pos;
    pos.x        += x;
    pos.y        += y;
    for(auto& caption : m_grid->captions())
    {
        if(!caption->is_visible())
        {
            continue;
        }
        if(flag == draw_block)
        {
            caption->src_el()->draw(hdc, pos.x, pos.y, clip, cur_clipping, caption);
        }
        caption->draw_children(hdc, pos.x, pos.y, clip, flag, zindex, stacking_context, cur_clipping, abs_clipping);
    }

    if(flag == draw_block)
    {
        // CSS 2.1 17.5.1: the table, column group, column, row group and row backgrounds are painted in
        // that order, all of them behind the cells. The table background is drawn by the table itself.
        for(const auto& area : m_column_group_areas)
        {
            draw_part_background(hdc, area, pos, clip, cur_clipping);
        }
        for(const auto& area : m_column_areas)
        {
            draw_part_background(hdc, area, pos, clip, cur_clipping);
        }
        draw_row_group_backgrounds(hdc, pos, clip, cur_clipping);
        for(int row = 0; row < m_grid->rows_count(); row++)
        {
            const auto& row_el = m_grid->row(row).el_row;
            if(row_el && row_el->is_visible())
            {
                row_el->src_el()->draw_background(hdc, pos.x, pos.y, clip, cur_clipping, row_el);
            }
        }
    }

    for(int row = 0; row < m_grid->rows_count(); row++)
    {
        const bool row_visible = m_grid->row(row).el_row->is_visible();
        for(int col = 0; col < m_grid->cols_count(); col++)
        {
            table_cell* cell = m_grid->cell(col, row);
            if(cell->el && row_visible && cell->el->is_visible())
            {
                if(flag == draw_block)
                {
                    cell->el->src_el()->draw(hdc, pos.x, pos.y, clip, cur_clipping, cell->el);
                }
                cell->el->draw_children(hdc, pos.x, pos.y, clip, flag, zindex, stacking_context, cur_clipping,
                                        abs_clipping);
            }
        }
    }
}

void litehtml::render_item_table::draw_part_background(uint_ptr hdc, const part_paint_area& area, const position& pos,
                                                       const position* clip, const clipping* cur_clipping)
{
    if(!area.el->is_visible() || !area.el->src_el()->get_background())
    {
        return;
    }
    area.el->src_el()->draw_background(hdc, pos.x, pos.y, clip, cur_clipping, area.el);
}

void litehtml::render_item_table::draw_row_group_backgrounds(uint_ptr hdc, const position& pos, const position* clip,
                                                             const clipping* cur_clipping)
{
    for(int row = 0; row < m_grid->rows_count(); row++)
    {
        const auto& row_el = m_grid->row(row).el_row;
        if(!row_el)
        {
            continue;
        }
        const auto group = row_el->parent();
        if(!group || (row > 0 && m_grid->row(row - 1).el_row && m_grid->row(row - 1).el_row->parent() == group))
        {
            // The first row of this group is painted when the group is reached.
            continue;
        }
        if(!group->is_visible() || !group->src_el()->get_background())
        {
            continue;
        }
        if(!is_one_of(group->src_el()->css().get_display(), display_table_row_group, display_table_header_group,
                      display_table_footer_group))
        {
            // Only row groups are painted as a group; a row directly inside a table has no group box.
            continue;
        }
        // A row group is painted over the cells of its rows, so border spacing between the rows of the
        // group and between the columns stays visible.
        for(int group_row = row; group_row < m_grid->rows_count(); group_row++)
        {
            const auto& group_row_el = m_grid->row(group_row).el_row;
            if(!group_row_el || group_row_el->parent() != group)
            {
                break;
            }
            if(group_row_el->is_visible())
            {
                group->src_el()->draw_background(hdc, pos.x, pos.y, clip, cur_clipping, group_row_el);
            }
        }
    }
}

std::shared_ptr<litehtml::element> litehtml::render_item_table::get_child_by_point(
    pixel_t x, pixel_t y, pixel_t client_x, pixel_t client_y, pixel_t doc_x, pixel_t doc_y, draw_flag flag, int zindex,
    const std::function<bool(const std::shared_ptr<render_item>&)>& check, const render_item* stacking_context)
{
    if(!m_grid)
    {
        return nullptr;
    }

    if(flag != draw_positioned && src_el()->css().get_overflow() > overflow_visible)
    {
        if(!m_pos.is_point_inside(x, y))
        {
            return nullptr;
        }
    }

    if(flag != draw_positioned)
    {
        auto bounds  = m_bounds;
        bounds.x    -= get_scroll_left();
        bounds.y    -= get_scroll_top();
        if(!bounds.is_point_inside(x, y))
        {
            return nullptr;
        }
    }

    position el_pos = m_pos;
    el_pos.x        = x - el_pos.x + get_scroll_left();
    el_pos.y        = y - el_pos.y + get_scroll_top();

    element::ptr ret = nullptr;

    auto try_child = [&](const std::shared_ptr<render_item>& child) {
        element::ptr found = child->get_child_by_point(el_pos.x, el_pos.y, client_x, client_y, doc_x, doc_y, flag,
                                                       zindex, check, stacking_context);
        if(found)
        {
            if(!check)
            {
                ret = found;
            } else
            {
                found->run_on_renderers([&check, &ret, &found](const std::shared_ptr<render_item>& ri) -> bool {
                    if(check(ri))
                    {
                        ret = found;
                        return false;
                    }
                    return true;
                });
            }
        }
        if(!ret && flag == draw_block && child->is_point_inside(el_pos.x, el_pos.y))
        {
            if(!check || check(child))
            {
                ret = child->src_el();
            }
        }
    };

    for(int row = m_grid->rows_count() - 1; row >= 0 && !ret; row--)
    {
        const bool row_visible = m_grid->row(row).el_row->is_visible();
        for(int col = m_grid->cols_count() - 1; col >= 0 && !ret; col--)
        {
            table_cell* cell = m_grid->cell(col, row);
            if(cell->el && row_visible && cell->el->is_visible())
            {
                try_child(cell->el);
            }
        }
    }

    for(auto caption = m_grid->captions().rbegin(); caption != m_grid->captions().rend() && !ret; ++caption)
    {
        if((*caption)->is_visible())
        {
            try_child(*caption);
        }
    }

    return ret;
}

litehtml::pixel_t litehtml::render_item_table::get_draw_vertical_offset()
{
    if(m_grid)
    {
        return m_grid->top_captions_height();
    }
    return 0_px;
}

litehtml::pixel_t litehtml::render_item_table::get_draw_vertical_bottom_offset()
{
    if(m_grid)
    {
        return m_grid->bottom_captions_height();
    }
    return 0_px;
}

std::optional<litehtml::pixel_t> litehtml::render_item_table::get_first_in_flow_baseline()
{
    ensure_layout();
    if(!m_grid || m_grid->rows_count() == 0)
    {
        return std::nullopt;
    }
    // Captions are not rows (CSS 2.1 17.4, 17.5.3): the first row and the captions above it decide
    // where the baseline is.
    return content_offset_top() + m_grid->top_captions_height() + m_grid->row(0).top + m_grid->row(0).baseline;
}

litehtml::pixel_t litehtml::render_item_table::get_first_baseline()
{
    if(const auto baseline = get_first_in_flow_baseline())
    {
        return *baseline;
    }
    return height() - margin_bottom();
}

litehtml::pixel_t litehtml::render_item_table::get_last_baseline()
{
    // A table has a single baseline, the one of its first row.
    return get_first_baseline();
}

bool litehtml::render_item_table::paints_collapsed_borders() const
{
    return m_grid && m_grid->rows_count() > 0 && src_el()->css().get_border_collapse() == border_collapse_collapse;
}

litehtml::pixel_t litehtml::render_item_table::captions_height() const
{
    if(!m_grid)
    {
        return 0_px;
    }
    return m_grid->top_captions_height() + m_grid->bottom_captions_height();
}

bool litehtml::render_item_table_part::for_inline_boxes(
    const std::function<bool(const position& box, bool first, bool last)>& process) const
{
    if(m_paint_boxes.empty())
    {
        return false;
    }
    for(size_t i = 0; i < m_paint_boxes.size(); i++)
    {
        if(!process(m_paint_boxes[i], i == 0, i + 1 == m_paint_boxes.size()))
        {
            break;
        }
    }
    return true;
}

bool litehtml::render_item_table_row::for_inline_boxes(
    const std::function<bool(const position& box, bool first, bool last)>& process) const
{
    std::optional<position> prev_pos;
    bool                    first = true;
    for(const auto& el : m_children)
    {
        if(el->src_el()->css().get_display() == display_table_cell)
        {
            if(prev_pos.has_value())
            {
                if(!process(prev_pos.value(), first, false))
                {
                    return true;
                }
                if(first)
                {
                    first = false;
                }
            }
            // The collapsed borders of a cell are wider than its own ones; the row box follows the
            // painted border box so it covers the collapsed borders (CSS 2.1 17.6.2).
            const margins own_borders  = el->get_borders();
            const margins cell_borders = el->paint_border_widths();

            position pos;
            pos.x = el->left() + el->margin_left() + own_borders.left - cell_borders.left;
            pos.y = el->top() - m_padding.top - m_borders.top + own_borders.top - cell_borders.top;

            pos.width  = el->right() - pos.x - el->margin_right() - el->margin_left() + cell_borders.left -
                         own_borders.left + cell_borders.right - own_borders.right;
            pos.height = el->height() + m_padding.height() + m_borders.height() + cell_borders.top - own_borders.top +
                         cell_borders.bottom - own_borders.bottom;

            prev_pos = pos;
        }
    }
    if(prev_pos.has_value())
    {
        process(prev_pos.value(), first, true);
    }
    return true;
}

bool litehtml::render_item_table_row::is_point_inside(pixel_t x, pixel_t y) const
{
    position pos;
    for(const auto& el : m_children)
    {
        if(el->src_el()->css().get_display() == display_table_cell)
        {
            const margins own_borders  = el->get_borders();
            const margins cell_borders = el->paint_border_widths();

            pos.x = el->left() + el->margin_left() + own_borders.left - cell_borders.left;
            pos.y = el->top() - m_padding.top - m_borders.top + own_borders.top - cell_borders.top;

            pos.width  = el->right() - pos.x - el->margin_right() - el->margin_left() + cell_borders.left -
                         own_borders.left + cell_borders.right - own_borders.right;
            pos.height = el->height() + m_padding.height() + m_borders.height() + cell_borders.top - own_borders.top +
                         cell_borders.bottom - own_borders.bottom;

            if(pos.is_point_inside(x, y))
            {
                return true;
            }
        }
    }
    return false;
}
