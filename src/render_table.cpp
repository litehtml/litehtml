#include "render_table.h"
#include "perf.h"
#include "clipping.h"
#include "document.h"
#include "iterators.h"
#include "pixel_type.h"

namespace
{
    // The collapsed borders a table resolves only exist after a table layout, so a change of the
    // table's overridden borders also changes the intrinsic size the table computed earlier.
    bool same_margins(const litehtml::margins& a, const litehtml::margins& b)
    {
        return a.left == b.left && a.right == b.right && a.top == b.top && a.bottom == b.bottom;
    }

    // The part of its slot's collapsed borders a cell box holds, one half on each edge; the borders
    // themselves are painted centered on those edges (CSS 2.1 17.6.2).
    litehtml::margins cell_border_halves(const litehtml::borders& collapsed)
    {
        litehtml::margins ret;
        ret.left   = collapsed.left.width / 2;
        ret.top    = collapsed.top.width / 2;
        ret.right  = collapsed.right.width / 2;
        ret.bottom = collapsed.bottom.width / 2;
        return ret;
    }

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

    // CSS 2.1 17.6.1.1: a cell is empty unless it has floating content or in-flow content other
    // than white space that the white-space processing collapses away.
    bool is_empty_cell(const litehtml::render_item& cell)
    {
        for(const auto& child : cell.children())
        {
            const litehtml::element& src = *child->src_el();
            if(src.is_comment() || src.is_white_space() || src.css().get_display() == litehtml::display_none)
            {
                continue;
            }
            return false;
        }
        return true;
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
    // In the collapsing model the grid lines are the center lines of the collapsed borders and
    // update_collapsed_borders() gives the table the halves of the outer ones as its borders, so the
    // table's content box is the grid itself and nothing separates its columns or rows
    // (CSS 2.1 17.6.2).
    if(src_el()->css().get_border_collapse() == border_collapse_separate)
    {
        // CSS 2.1 17.5.5: a collapsed column adds no border spacing; only the visible columns
        // separate the grid. A table whose columns are all collapsed still has its two outer
        // spacing gaps (one on each edge), as browsers render it.
        int visible_columns = 0;
        for(int col = 0; col < m_grid->cols_count(); col++)
        {
            if(!m_grid->column_collapsed(col))
            {
                visible_columns++;
            }
        }
        const int width_gaps = m_grid->cols_count() == 0 ? 1 : std::max(visible_columns + 1, 2);
        table_width_spacing  = m_border_spacing_x * pixel_t(width_gaps);
        table_height_spacing = m_border_spacing_y * pixel_t(m_grid->rows_count() + 1);
    }

    return {table_width_spacing, table_height_spacing};
}

void litehtml::render_item_table::update_collapsed_borders()
{
    // The borders the table's style gives it; they are input to the conflict resolution even when the
    // table is laid out with the collapsed ones (which an earlier pass already applied).
    const borders own = css_styled_borders();
    margins       own_widths;
    own_widths.left   = own.left.width;
    own_widths.right  = own.right.width;
    own_widths.top    = own.top.width;
    own_widths.bottom = own.bottom.width;

    if(src_el()->css().get_border_collapse() != border_collapse_collapse || !m_grid)
    {
        if(m_borders_overridden)
        {
            // The style no longer collapses the borders; give the item its own ones back.
            clear_borders_override(own_widths);
            LITEHTML_PERF_COUNT("cache: table override cleared");
            invalidate_intrinsic_sizes();
        }
        return;
    }

    std::vector<borders> column_borders;
    std::vector<borders> column_group_borders;
    collect_column_borders(column_borders, column_group_borders);
    m_grid->calc_collapsed_borders(own, column_borders, column_group_borders,
                                   css().get_direction() == css_direction_rtl);

    if(m_grid->cols_count() == 0 || m_grid->rows_count() == 0)
    {
        if(m_borders_overridden)
        {
            clear_borders_override(own_widths);
            LITEHTML_PERF_COUNT("cache: empty table override cleared");
            invalidate_intrinsic_sizes();
        }
        return;
    }

    // The table box holds half of the outer collapsed borders and, unlike the cells, its background is
    // positioned in that box; a table has no padding in this model (CSS 2.1 17.6.2).
    margins outer;
    outer.left   = m_grid->collapsed_left() / 2;
    outer.right  = m_grid->collapsed_right() / 2;
    outer.top    = m_grid->collapsed_top() / 2;
    outer.bottom = m_grid->collapsed_bottom() / 2;
    if(!m_borders_overridden || !same_margins(m_borders, outer))
    {
        LITEHTML_PERF_COUNT("cache: table borders changed");
        invalidate_intrinsic_sizes();
    }
    override_borders(outer);
}

void litehtml::render_item_table::reset_cell_outlines()
{
    for(int row = 0; row < m_grid->rows_count(); row++)
    {
        for(int col = 0; col < m_grid->cols_count(); col++)
        {
            if(table_cell* cell = m_grid->cell(col, row); cell->el)
            {
                cell->el->calc_outlines(0_px);
            }
        }
    }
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

    // A column group's border surrounds the group: it competes only for the group's first and last
    // column edges, not for the edges between the group's columns (CSS 2.1 17.6.2).
    const auto fill_group = [cols_count, rtl = css().get_direction() == css_direction_rtl](
                                std::vector<borders>& target, const part_paint_area& area) {
        const borders borders_of_part = area.el->get_styled_borders();
        for(int i = 0; i < area.column_count; i++)
        {
            const int col = area.first_column + i;
            if(col < 0 || col >= cols_count)
            {
                continue;
            }
            target[col].top    = borders_of_part.top;
            target[col].bottom = borders_of_part.bottom;
            if(i == 0)
            {
                if(rtl)
                {
                    target[col].right = borders_of_part.right;
                } else
                {
                    target[col].left = borders_of_part.left;
                }
            }
            if(i == area.column_count - 1)
            {
                if(rtl)
                {
                    target[col].left = borders_of_part.left;
                } else
                {
                    target[col].right = borders_of_part.right;
                }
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
            fill_group(column_group_borders, area);
        }
    }
    for(const auto& area : m_column_group_areas)
    {
        fill_group(column_group_borders, area);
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

    update_collapsed_borders();

    // calc_table_width() measures the cells with the outlines of their styles and adds the collapsed
    // borders as a delta (CSS 2.1 17.6.2). The previous layout left the cells with the collapsed
    // halves of their borders, so restore the style outlines here; that keeps the layout independent
    // of whether the intrinsic sizes were recomputed since the last render.
    reset_cell_outlines();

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

    // CSS Tables 3 §3.9.1: the used table minimum width is the greater of the resolved CSS
    // min-width, CAPMIN (the minimum width required by the caption), and GRIDMIN. CSS 2.1 17.5.2
    // also widens the table for CAPMIN. Captions are rendered as wide as the table's border box, so
    // widen the table and distribute any extra width over the columns.
    pixel_t required_width = table_width;
    if(self_size.min_width.type != containing_block_context::cbc_value_type_none)
    {
        required_width = std::max(required_width, self_size.min_width.value);
    }
    required_width            = std::max(required_width, min_table_width);
    pixel_t caption_min_width = 0_px;
    for(const auto& caption : m_grid->captions())
    {
        caption_min_width = std::max(caption_min_width, caption->get_intrinsic_min_size().width);
    }
    required_width = std::max(required_width, caption_min_width - (m_padding.width() + m_borders.width()));
    if(required_width > table_width)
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

    m_grid->calc_horizontal_positions(m_borders, src_el()->css().get_border_collapse(), m_border_spacing_x,
                                      css().get_direction() == css_direction_rtl);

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
                // The cell box holds the inner halves of the collapsed borders of its slot; the
                // borders themselves are painted centered on its edges (CSS 2.1 17.6.2).
                const borders& collapsed = m_grid->collapsed_borders(col, row);
                cell->el->override_borders(cell_border_halves(collapsed));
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
        // In the collapsing model height() holds the inner halves of the collapsed borders, which is
        // exactly the row's share of them (CSS 2.1 17.6.2).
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
                int span_col = std::clamp(col + cell->colspan - 1, col, m_grid->cols_count() - 1);
                pixel_t box_left   = std::min(m_grid->column(col).left, m_grid->column(span_col).left);
                pixel_t box_right  = std::max(m_grid->column(col).right, m_grid->column(span_col).right);
                pixel_t cell_width = box_right - box_left;

                // CSS 2.1 17.5.5: a collapsed column has no displayed width, but its cells are laid
                // out at the width the column would have had. Their content height, baseline and
                // rowspan contribution are therefore the same as for an un-collapsed column, while
                // the cell box below stays zero wide and is not painted or hit-tested.
                const bool collapsed_cell = cell_in_collapsed_columns(col, cell->colspan);
                pixel_t    content_width  = cell_width;
                if(collapsed_cell)
                {
                    // An auto-width table sizes to its visible columns, so the used width passed to
                    // this render can be narrower than the collapsed columns' content width (an
                    // inline-table whose columns are all collapsed has width 0). Their cells still
                    // lay out at the columns' preferred width.
                    const bool auto_width_table = src_el()->css().get_width().is_predefined();
                    content_width               = 0_px;
                    const int last_col          = std::min(col + cell->colspan, m_grid->cols_count());
                    for(int c = col; c < last_col; c++)
                    {
                        const auto& column = m_grid->column(c);
                        content_width += auto_width_table ? std::max(column.width, column.max_width) : column.width;
                    }
                    if(content_width <= 0_px)
                    {
                        content_width = cell->el->get_intrinsic_max_size().width;
                    }
                }

                pixel_t cell_ret =
                    cell->el->render(box_left, 0_px, self_size.new_width(content_width), fmt_ctx, true);
                // A pixel-width cell that was shrunk below its preferred width uses all of its width
                const css_length& cell_css_width = cell->el->css().get_width();
                if(!cell_css_width.is_predefined() && !cell_css_width.has_percentage())
                {
                    cell_ret = std::max(cell_ret, cell_css_width.calc_percent(0_px) + cell->el->render_offset_width());
                }
                row_content_width += std::min(cell_width, cell_ret);
                has_floats = has_floats ||
                             (!collapsed_cell && std::any_of(cell->el->children().begin(), cell->el->children().end(),
                                                             [](const std::shared_ptr<render_item>& child) {
                                                                 return child->src_el()->is_float();
                                                             }));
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
        return std::clamp(row + cell.rowspan - 1, row, m_grid->rows_count() - 1);
    };

    // CSS 2.1 17.5.3: the row baseline is the largest distance between the top of the row and the
    // baseline over the cells aligned at the baseline. A row whose cells have no in-flow lines uses
    // the bottom of the row; the row height is known only after the table height is distributed, so
    // those baselines are filled in below.
    std::vector<bool> row_content_baseline(static_cast<size_t>(m_grid->rows_count()), false);
    for(int row = 0; row < m_grid->rows_count(); row++)
    {
        pixel_t row_baseline = 0_px;
        for(int col = 0; col < m_grid->cols_count(); col++)
        {
            table_cell* cell = m_grid->cell(col, row);
            if(!cell || !cell->el || cell_vertical_align(*cell->el) != va_baseline)
            {
                continue;
            }
            // The cell box starts on the row's grid line and holds the inner half of the collapsed
            // top border (CSS 2.1 17.6.2), so its baseline is already measured from the row top.
            cell->has_content_baseline = false;
            if(const auto baseline = cell->el->get_first_in_flow_baseline())
            {
                cell->baseline                                 = *baseline;
                cell->has_content_baseline                     = true;
                row_baseline                                   = std::max(row_baseline, cell->baseline);
                row_content_baseline[static_cast<size_t>(row)] = true;
            }
        }
        m_grid->row(row).baseline = row_baseline;
    }

    for(int row = 0; row < m_grid->rows_count(); row++)
    {
        for(int col = 0; col < m_grid->cols_count(); col++)
        {
            const table_cell* cell = m_grid->cell(col, row);
            if(cell && cell->el && cell->rowspan <= 1 && cell->has_content_baseline &&
               cell_vertical_align(*cell->el) == va_baseline)
            {
                const pixel_t shift     = m_grid->row(row).baseline - cell->baseline;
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
            const pixel_t shift = cell->has_content_baseline && cell_vertical_align(*cell->el) == va_baseline
                                      ? m_grid->row(row).baseline - cell->baseline
                                      : 0_px;
            const pixel_t needed = cell_height(col, row, shift);
            const pixel_t height = spanned_rows_height(row, span_row);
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
    const bool has_max_height =
        self_size.max_height.type != containing_block_context::cbc_value_type_none;
    pixel_t block_height = 0_px;
    if(self_size.height.type != containing_block_context::cbc_value_type_auto && self_size.height.value > 0_px)
    {
        if(exact_wrapper_height)
        {
            // The exact size is the wrapper's; the table box keeps the height left over after the
            // captions (and, with border-box sizing, after the table's own padding and borders).
            // A specified min-height/max-height applies to the flex/grid item, i.e. to the wrapper.
            pixel_t wrapper_height = std::max(self_size.height.value, min_height);
            if(has_max_height)
            {
                wrapper_height = std::min(wrapper_height, self_size.max_height.value);
            }
            wrapper_height = std::max(wrapper_height, min_height);
            block_height   = wrapper_height - (top_captions + measured_bottom_captions);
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
            if(has_max_height)
            {
                // CSS Tables 3 §3.10.1: a table's height is a minimum. max-height caps the
                // specified height, while rows can still grow to their intrinsic content height.
                block_height = std::min(block_height, self_size.max_height.value);
            }
        }
        block_height = std::max(block_height, 0_px);
    }

    pixel_t minimum_table_height = exact_wrapper_height ? block_height : std::max(block_height, min_height);

    m_grid->calc_rows_height(minimum_table_height - table_height_spacing, m_border_spacing_y);
    m_grid->calc_vertical_positions(m_borders, src_el()->css().get_border_collapse(), m_border_spacing_y);

    // A row without in-flow cell baselines uses its final bottom as the baseline.
    for(int row = 0; row < m_grid->rows_count(); row++)
    {
        if(!row_content_baseline[static_cast<size_t>(row)])
        {
            m_grid->row(row).baseline = m_grid->row(row).height;
        }
    }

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
                // CSS 2.1 17.5.3: a baseline aligned cell is put on the baseline of the first row
                // it spans.
                pixel_t    baseline_shift = -1_px;
                const auto va             = cell_vertical_align(*cell->el);
                if(va == va_baseline && cell->has_content_baseline)
                {
                    baseline_shift = m_grid->row(row).baseline - cell->baseline;
                }
                cell->el->pos().y = box_top + cell->el->content_offset_top();
                cell->el->pos().height =
                    box_bottom - box_top - cell->el->content_offset_top() - cell->el->content_offset_bottom();
                table_height = std::max(table_height, m_grid->row(span_row).bottom);
                cell->el->invalidate_layout();
                cell->el->apply_vertical_align(va, baseline_shift);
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
        // The cells are laid out; their own half of the collapsed borders stays their box, so the
        // painted background covers exactly the cell box (CSS 2.1 17.6.2) and only the borders are
        // painted with the full collapsed widths.
        for(int row = 0; row < m_grid->rows_count(); row++)
        {
            for(int col = 0; col < m_grid->cols_count(); col++)
            {
                if(table_cell* cell = m_grid->cell(col, row); cell->el)
                {
                    cell->el->clear_borders_override(cell_border_halves(m_grid->collapsed_borders(col, row)));
                }
            }
        }
    }

    if(top_captions != 0_px)
    {
        // Move the table grid below the captions.
        for(int row = 0; row < m_grid->rows_count(); row++)
        {
            m_grid->row(row).el_row->pos().y = m_grid->row(row).top + top_captions;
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

    // CSS 2.1 17.5.1: a row group covers the rows it contains.
    m_row_group_areas.clear();
    std::shared_ptr<render_item> row_group;
    for(int row = 0; row < m_grid->rows_count(); row++)
    {
        const auto& row_el = m_grid->row(row).el_row;
        const auto  group  = row_el ? row_el->parent() : nullptr;
        if(!group || !is_one_of(group->src_el()->css().get_display(), display_table_row_group,
                                display_table_header_group, display_table_footer_group))
        {
            // A row directly inside a table has no group box.
            row_group = nullptr;
            continue;
        }
        if(group != row_group)
        {
            row_group = group;
            m_row_group_areas.push_back(
                {std::static_pointer_cast<render_item_table_part>(group), row, 0, 0, m_grid->cols_count()});
        }
        m_row_group_areas.back().row_count++;
    }

    // CSS 2.1 17.5.1: the column, column-group, row-group and row backgrounds are painted behind the
    // cells, over the area of the cells of the part; the part's own box positions the background.
    for(const auto& area : m_column_group_areas)
    {
        fill_part_paint_boxes(area, top_captions);
    }
    for(const auto& area : m_column_areas)
    {
        fill_part_paint_boxes(area, top_captions);
    }
    for(const auto& area : m_row_group_areas)
    {
        fill_part_paint_boxes(area, top_captions);
    }
    for(int row = 0; row < m_grid->rows_count(); row++)
    {
        const auto& row_el = m_grid->row(row).el_row;
        if(row_el)
        {
            fill_part_paint_boxes(
                {std::static_pointer_cast<render_item_table_part>(row_el), row, 1, 0, m_grid->cols_count()},
                top_captions);
        }
    }

    pixel_t bottom_captions  = 0_px;
    pixel_t bottom_caption_y = top_captions + table_height + m_padding.bottom + m_borders.bottom;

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
    std::vector<pixel_t>    column_min_widths;
    std::vector<bool>       column_widths_from_col;
    std::vector<bool>       column_collapsed;
    m_column_group_areas.clear();
    m_column_areas.clear();
    const auto specified_min_width = [](const std::shared_ptr<render_item>& el) -> pixel_t {
        const auto& min_width = el->src_el()->css().get_min_width();
        if(min_width.is_predefined() || min_width.has_percentage() || min_width.is_intrinsic_sizing())
        {
            return 0_px;
        }
        return min_width.calc_percent(0_px);
    };
    int  column_index = 0;
    auto add_columns  = [&](const std::shared_ptr<render_item>& el, const css_length& width, pixel_t min_width,
                            bool from_col) {
        const int  span      = std::max(1, atoi(el->src_el()->get_attr("span", "1")));
        const bool collapsed = el->src_el()->css().get_visibility() == visibility_collapse;
        column_widths.insert(column_widths.end(), span, width);
        column_min_widths.insert(column_min_widths.end(), span, min_width);
        column_widths_from_col.insert(column_widths_from_col.end(), span, from_col);
        column_collapsed.insert(column_collapsed.end(), span, collapsed);
        m_column_areas.push_back({std::static_pointer_cast<render_item_table_part>(el), 0, 0, column_index, span});
        column_index += span;
    };
    for(const auto& el : m_children)
    {
        if(el->src_el()->css().get_display() == display_table_column)
        {
            add_columns(el, el->src_el()->css().get_width(), specified_min_width(el), true);
        } else if(el->src_el()->css().get_display() == display_table_column_group)
        {
            const int  group_first_column = column_index;
            bool       has_columns        = false;
            const auto group_width        = el->src_el()->css().get_width();
            for(const auto& col : el->children())
            {
                if(col->src_el()->css().get_display() == display_table_column)
                {
                    has_columns = true;
                    // A column-group width applies to child columns without their own width. It is
                    // not a column width in fixed layout, so only a <col> width sets from_col.
                    const auto& col_width = col->src_el()->css().get_width();
                    const bool  from_col  = !col_width.is_predefined();
                    add_columns(col, from_col ? col_width : group_width, specified_min_width(col), from_col);
                }
            }
            if(!has_columns)
            {
                // A column-group width is not a column width in fixed layout. Its min-width
                // contributes to the generated column, matching Chrome and CSS Tables 3.
                add_columns(el, group_width, specified_min_width(el), false);
            }
            if(column_index > group_first_column)
            {
                m_column_group_areas.push_back({std::static_pointer_cast<render_item_table_part>(el), 0, 0,
                                                group_first_column, column_index - group_first_column});
            }
        }
    }
    m_grid->set_column_widths(std::move(column_widths), std::move(column_widths_from_col),
                              std::move(column_collapsed));
    m_grid->set_column_min_widths(std::move(column_min_widths));

    // CSS 2.1 17.5.2.1: an auto-width table uses the automatic table layout, so column widths
    // come from the automatic-layout rules even when 'table-layout: fixed' is specified.
    m_grid->finish(css().get_width().is_predefined() ? table_layout_auto : css().get_table_layout());

    // Columns and their groups span every row of the table.
    for(auto& area : m_column_areas)
    {
        area.row_count = m_grid->rows_count();
    }
    for(auto& area : m_column_group_areas)
    {
        area.row_count = m_grid->rows_count();
    }

    update_collapsed_borders();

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
                                                const clipping* cur_clipping, const clipping* abs_clipping,
                                                const clipping* fixed_clipping)
{
    if(!m_grid || (flag == draw_positioned && !m_has_stacked_descendants))
    {
        return;
    }

    position pos  = m_pos;
    pos.x        += x;
    pos.y        += y;

    // A table clips the cells, rows and parts it draws when `overflow` is not `visible` (CSS 2.1
    // 11.1.1). This override replaces render_item::draw_children, which normally builds that clipping
    // chain for the box's children, so it is built here. Captions sit outside the table box (CSS 2.1
    // 17.4) and stay clipped by the ancestors only.
    const clipping* parent_clipping = cur_clipping;
    clipping        own_clipping;
    const clipping* child_clipping       = make_children_clipping(x, y, parent_clipping, own_clipping);
    const clipping* child_abs_clipping   = children_abs_clipping(child_clipping, abs_clipping);
    const clipping* child_fixed_clipping = has_transform() ? child_clipping : fixed_clipping;

    for(auto& caption : m_grid->captions())
    {
        if(flag == draw_block && caption->is_visible())
        {
            caption->src_el()->draw(hdc, pos.x, pos.y, clip, parent_clipping, caption);
        }
        if(flag == draw_outline && caption->is_visible())
        {
            caption->src_el()->draw_outline(hdc, pos.x, pos.y, clip, parent_clipping, caption);
        }
        // A hidden caption still has its subtree walked for descendants that restore visibility.
        caption->draw_children(hdc, pos.x, pos.y, clip, flag, zindex, stacking_context, parent_clipping, abs_clipping,
                               child_fixed_clipping);
    }

    pos.x -= get_scroll_left();
    pos.y -= get_scroll_top();

    if(flag == draw_block)
    {
        // CSS 2.1 17.5.1: the table, column group, column, row group and row backgrounds are painted in
        // that order, all of them behind the cells. The table background is drawn by the table itself.
        for(const auto& area : m_column_group_areas)
        {
            draw_part_background(hdc, area, pos, clip, child_clipping);
        }
        for(const auto& area : m_column_areas)
        {
            draw_part_background(hdc, area, pos, clip, child_clipping);
        }
        for(const auto& area : m_row_group_areas)
        {
            draw_part_background(hdc, area, pos, clip, child_clipping);
        }
        for(int row = 0; row < m_grid->rows_count(); row++)
        {
            const auto& row_el = m_grid->row(row).el_row;
            if(row_el && row_el->is_visible() && row_el->src_el()->get_background())
            {
                row_el->src_el()->draw_background(hdc, pos.x, pos.y, clip, child_clipping, row_el);
            }
        }
    }

    for(int row = 0; row < m_grid->rows_count(); row++)
    {
        const auto& row_el        = m_grid->row(row).el_row;
        const bool  row_collapsed = row_el && row_el->src_el()->css().get_visibility() == visibility_collapse;
        for(int col = 0; col < m_grid->cols_count(); col++)
        {
            table_cell* cell = m_grid->cell(col, row);
            if(!cell->el || row_collapsed || cell_in_collapsed_columns(col, cell->colspan))
            {
                continue;
            }
            if(flag == draw_block && cell->el->is_visible() && !cell_is_transparent(*cell))
            {
                cell->el->src_el()->draw(hdc, pos.x, pos.y, clip, child_clipping, cell->el);
            }
            if(flag == draw_outline && cell->el->is_visible() && !cell_is_transparent(*cell))
            {
                cell->el->src_el()->draw_outline(hdc, pos.x, pos.y, clip, child_clipping, cell->el);
            }
            // A hidden cell still paints descendants that restore visibility (CSS 2.1 11.2).
            cell->el->draw_children(hdc, pos.x, pos.y, clip, flag, zindex, stacking_context, child_clipping,
                                    child_abs_clipping, child_fixed_clipping);
        }
    }

    if(flag == draw_outline)
    {
        for(int row = 0; row < m_grid->rows_count(); row++)
        {
            const auto& row_el = m_grid->row(row).el_row;
            if(!row_el || !row_el->is_visible() ||
               row_el->src_el()->css().get_visibility() == visibility_collapse)
            {
                continue;
            }
            row_el->src_el()->draw_outline(hdc, pos.x, pos.y, clip, child_clipping, row_el);
        }
        for(const auto& area : m_row_group_areas)
        {
            if(!area.el || !area.el->is_visible() ||
               area.el->src_el()->css().get_visibility() == visibility_collapse)
            {
                continue;
            }
            area.el->src_el()->draw_outline(hdc, pos.x, pos.y, clip, child_clipping, area.el);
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

bool litehtml::render_item_table::cell_is_transparent(const table_cell& cell) const
{
    // empty-cells applies only to the separated borders model (CSS 2.1 17.6.1.1).
    if(!cell.el || src_el()->css().get_border_collapse() != border_collapse_separate)
    {
        return false;
    }
    if(cell.el->src_el()->css().get_empty_cells() != empty_cells_hide)
    {
        return false;
    }
    // A cell with visibility:hidden is considered to have no visible content.
    return !cell.el->is_visible() || is_empty_cell(*cell.el);
}

bool litehtml::render_item_table::cell_in_collapsed_columns(int col, int colspan) const
{
    if(!m_grid || colspan <= 0)
    {
        return false;
    }
    const int last_col = std::min(col + colspan, m_grid->cols_count());
    if(col >= last_col)
    {
        return false;
    }
    for(int c = col; c < last_col; c++)
    {
        if(!m_grid->column_collapsed(c))
        {
            return false;
        }
    }
    return true;
}

void litehtml::render_item_table::fill_part_paint_boxes(const part_paint_area& area, pixel_t top_offset)
{
    position::vector& boxes = area.el->paint_boxes();
    boxes.clear();
    area.el->set_background_origin(position());

    const int first_column = std::max(area.first_column, 0);
    const int last_column  = std::min(area.first_column + area.column_count, m_grid->cols_count());
    const int first_row    = std::max(area.first_row, 0);
    const int last_row     = std::min(area.first_row + area.row_count, m_grid->rows_count());
    if(first_column >= last_column || first_row >= last_row)
    {
        return;
    }

    // The part's box runs from the first to the last grid line it spans; a background image is
    // positioned in it, so a row is as wide as its cells and a column as tall as them.
    position part_box;
    part_box.x      = std::min(m_grid->column(first_column).left, m_grid->column(last_column - 1).left);
    part_box.width  = std::max(m_grid->column(first_column).right, m_grid->column(last_column - 1).right) - part_box.x;
    part_box.y      = m_grid->row(first_row).top + top_offset;
    part_box.height = m_grid->row(last_row - 1).bottom - m_grid->row(first_row).top;

    area.el->set_background_origin(part_box);

    // The background covers exactly the cells that originate in the part, spans included (CSS 2.1
    // 17.5.1).
    for(int row = first_row; row < last_row; row++)
    {
        for(int col = first_column; col < last_column; col++)
        {
            const table_cell* cell = m_grid->cell(col, row);
            if(!cell->el || cell_in_collapsed_columns(col, cell->colspan) || cell_is_transparent(*cell))
            {
                continue;
            }
            // The background covers the whole of a cell that originates in the part, even where it
            // spans outside it (CSS 2.1 17.5.1).
            const int last_cell_row = std::min(row + cell->rowspan, m_grid->rows_count()) - 1;
            const int last_cell_col = std::min(col + cell->colspan, m_grid->cols_count()) - 1;
            position  box;
            box.x      = std::min(m_grid->column(col).left, m_grid->column(last_cell_col).left);
            box.width  = std::max(m_grid->column(col).right, m_grid->column(last_cell_col).right) - box.x;
            box.y      = m_grid->row(row).top + top_offset;
            box.height = m_grid->row(last_cell_row).bottom - m_grid->row(row).top;
            boxes.push_back(box);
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

    if(flag != draw_positioned)
    {
        auto scrolled_bounds  = m_bounds;
        scrolled_bounds.x    -= get_scroll_left();
        scrolled_bounds.y    -= get_scroll_top();
        if(!scrolled_bounds.is_point_inside(x, y) && !m_bounds.is_point_inside(x, y))
        {
            return nullptr;
        }
    }

    element::ptr ret = nullptr;

    auto try_child = [&](const std::shared_ptr<render_item>& child, pixel_t child_x, pixel_t child_y) {
        element::ptr found = child->get_child_by_point(child_x, child_y, client_x, client_y, doc_x, doc_y, flag, zindex,
                                                       check, stacking_context);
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
        if(!ret && flag == draw_block && child->is_visible() && child->is_point_inside(child_x, child_y))
        {
            if(!check || check(child))
            {
                ret = child->src_el();
            }
        }
    };

    const pixel_t local_x = x - m_pos.x;
    const pixel_t local_y = y - m_pos.y;
    if(flag == draw_positioned || inside_overflow_clip(overflow_clip_box(), x, y))
    {
        for(int row = m_grid->rows_count() - 1; row >= 0 && !ret; row--)
        {
            const auto& row_el        = m_grid->row(row).el_row;
            const bool  row_collapsed = row_el && row_el->src_el()->css().get_visibility() == visibility_collapse;
            for(int col = m_grid->cols_count() - 1; col >= 0 && !ret; col--)
            {
                table_cell* cell = m_grid->cell(col, row);
                if(cell->el && !row_collapsed && !cell_in_collapsed_columns(col, cell->colspan))
                {
                    try_child(cell->el, local_x + get_scroll_left(), local_y + get_scroll_top());
                }
            }
        }
    }

    for(auto caption = m_grid->captions().rbegin(); caption != m_grid->captions().rend() && !ret; ++caption)
    {
        try_child(*caption, local_x, local_y);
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
    return height();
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

bool litehtml::render_item_table::ignores_padding() const
{
    // CSS 2.1 17.6.2: in the collapsing border model a table does not have padding.
    return src_el()->css().get_border_collapse() == border_collapse_collapse;
}

litehtml::pixel_t litehtml::render_item_table::captions_height() const
{
    if(!m_grid)
    {
        return 0_px;
    }
    return m_grid->top_captions_height() + m_grid->bottom_captions_height();
}

bool litehtml::render_item_table_part::outline_border_box(position& box) const
{
    if(!is_one_of(src_el()->css().get_display(), display_table_row, display_table_row_group,
                  display_table_header_group, display_table_footer_group))
    {
        return false;
    }
    return background_origin_box(box);
}

bool litehtml::render_item_table_part::for_inline_boxes(
    const std::function<bool(const position& box, bool first, bool last)>& process) const
{
    if(m_paint_boxes.empty())
    {
        // A table part has no box of its own: without cells it paints nothing at all.
        return true;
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

bool litehtml::render_item_table_row::is_point_inside(pixel_t x, pixel_t y) const
{
    // The row's box is the area of its cells, which the table's grid filled in (CSS 2.1 17.5.1).
    position box;
    if(background_origin_box(box))
    {
        return box.is_point_inside(x, y);
    }
    return render_item::is_point_inside(x, y);
}
