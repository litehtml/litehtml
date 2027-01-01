#include "table.h"
#include <algorithm>
#include "element.h"
#include "render_item.h"
#include "types.h"

namespace
{
    // CSS 2.1 17.6.3: element priority of the sources of a collapsed border.
    enum border_source_priority
    {
        border_priority_table        = 1,
        border_priority_column_group = 2,
        border_priority_column       = 3,
        border_priority_row_group    = 4,
        border_priority_row          = 5,
        border_priority_cell         = 6,
    };

    // CSS 2.1 17.6.3: the style priority used when the widths are equal.
    int border_style_rank(litehtml::border_style style)
    {
        switch(style)
        {
        case litehtml::border_style_double:
            return 6;
        case litehtml::border_style_solid:
            return 5;
        case litehtml::border_style_dashed:
            return 4;
        case litehtml::border_style_dotted:
            return 3;
        case litehtml::border_style_ridge:
            return 2;
        case litehtml::border_style_outset:
            return 1;
        case litehtml::border_style_groove:
            return 0;
        case litehtml::border_style_inset:
            return -1;
        default:
            return -2;
        }
    }

    bool is_row_group(const std::shared_ptr<litehtml::render_item>& el)
    {
        return el && litehtml::is_one_of(el->src_el()->css().get_display(), litehtml::display_table_row_group,
                                         litehtml::display_table_header_group, litehtml::display_table_footer_group);
    }

    bool is_plain_percentage(const litehtml::css_length& length)
    {
        return !length.is_predefined() && !length.is_expression() && length.has_percentage();
    }

    // A <col>/<colgroup> width competes with a cell width in automatic layout. The larger
    // comparable width wins; mixed units and expressions keep the cell's existing precedence.
    bool width_exceeds(const litehtml::css_length& candidate, litehtml::pixel_t candidate_offset,
                       const litehtml::css_length& current, litehtml::pixel_t current_offset)
    {
        if(candidate.is_predefined())
        {
            return false;
        }
        if(current.is_predefined())
        {
            return true;
        }
        if(candidate.is_expression() || current.is_expression() ||
           candidate.has_percentage() != current.has_percentage())
        {
            return false;
        }
        if(candidate.has_percentage())
        {
            return candidate.val() > current.val();
        }
        return candidate.val() + candidate_offset.value() > current.val() + current_offset.value();
    }

    // One side of a collapsed border, won by the widest border of the meeting table parts.
    struct collapsed_border
    {
        litehtml::border value;
        int              priority = 0;

        bool wins(const litehtml::border& candidate, int candidate_priority) const
        {
            const bool candidate_hidden = candidate.style == litehtml::border_style_hidden;
            const bool current_hidden   = value.style == litehtml::border_style_hidden;
            if(candidate_hidden || current_hidden)
            {
                return candidate_hidden && !current_hidden;
            }
            if(candidate.width != value.width)
            {
                return candidate.width > value.width;
            }
            const int candidate_rank = border_style_rank(candidate.style);
            const int current_rank   = border_style_rank(value.style);
            if(candidate_rank != current_rank)
            {
                return candidate_rank > current_rank;
            }
            return candidate_priority > priority;
        }

        void add(const litehtml::border& candidate, int candidate_priority)
        {
            // A 'none' border is not there; 'hidden' wins even with a zero width.
            if(candidate.style == litehtml::border_style_none)
            {
                return;
            }
            if(candidate.width <= litehtml::pixel_t(0) && candidate.style != litehtml::border_style_hidden)
            {
                return;
            }
            if(value.style == litehtml::border_style_none || value.width <= litehtml::pixel_t(0) ||
               wins(candidate, candidate_priority))
            {
                value    = candidate;
                priority = candidate_priority;
            }
        }
    };
} // namespace

void litehtml::table_grid::add_cell(const std::shared_ptr<render_item>& el)
{
    table_cell cell;
    cell.el = el;
    // HTML5 table model clamps colspan to [1, 1000] and rowspan to [1, 65534] (capped at 4096
    // here to prevent memory/CPU DoS and negative/zero span heap underflow, issue #358).
    cell.colspan = std::clamp(atoi(el->src_el()->get_attr("colspan", "1")), 1, 1000);
    cell.rowspan = std::clamp(atoi(el->src_el()->get_attr("rowspan", "1")), 1, 4096);
    cell.borders = el->get_borders();

    while(is_rowspanned(static_cast<int>(m_cells.size()) - 1, static_cast<int>(m_cells.back().size())))
    {
        m_cells.back().emplace_back();
    }

    m_cells.back().push_back(cell);
    for(int i = 1; i < cell.colspan; i++)
    {
        table_cell empty_cell;
        // A spanning cell occupies every slot in its rowspan too, so later rows
        // must see all of its colspan slots as rowspanned.
        empty_cell.rowspan = cell.rowspan;
        m_cells.back().push_back(empty_cell);
    }
}

void litehtml::table_grid::begin_row(const std::shared_ptr<render_item>& row)
{
    if(!m_rows.empty())
    {
        const auto prev_group = m_rows.back().el_row ? m_rows.back().el_row->parent() : nullptr;
        const auto row_group  = row ? row->parent() : nullptr;
        if(prev_group != row_group)
        {
            // CSS 2.1 17.5.1: a cell box cannot extend beyond the last row of its row group, so the
            // rowspans of the group that just ended have to be clipped before the new row is filled.
            const int last_row = static_cast<int>(m_cells.size()) - 1;
            for(int r = m_row_group_start; r <= last_row; r++)
            {
                for(auto& cell : m_cells[r])
                {
                    if(cell.rowspan > 1)
                    {
                        cell.rowspan = std::min(cell.rowspan, last_row - r + 1);
                    }
                }
            }
            m_row_group_start = last_row + 1;
        }
    }

    std::vector<table_cell> r;
    m_cells.push_back(r);

    m_rows.emplace_back(0, row);
}

bool litehtml::table_grid::is_rowspanned(int r, int c)
{
    for(int row = r - 1; row >= 0; row--)
    {
        if(c < static_cast<int>(m_cells[row].size()))
        {
            if(m_cells[row][c].rowspan > 1)
            {
                if(m_cells[row][c].rowspan >= r - row + 1)
                {
                    return true;
                }
            }
        }
    }
    return false;
}

void litehtml::table_grid::finish(table_layout layout)
{
    m_rows_count = static_cast<int>(m_cells.size());
    m_cols_count = 0;
    for(auto& cell : m_cells)
    {
        m_cols_count = std::max(m_cols_count, static_cast<int>(cell.size()));
    }
    for(auto& cell : m_cells)
    {
        for(int j = static_cast<int>(cell.size()); j < m_cols_count; j++)
        {
            table_cell empty_cell;
            cell.push_back(empty_cell);
        }
    }

    m_columns.clear();
    for(int i = 0; i < m_cols_count; i++)
    {
        m_columns.emplace_back(0, 0);
    }

    for(int col = 0; col < m_cols_count; col++)
    {
        for(int row = 0; row < m_rows_count; row++)
        {
            if(cell(col, row)->el)
            {
                // find minimum left border width
                if(m_columns[col].border_left != 0_px)
                {
                    m_columns[col].border_left = std::min(m_columns[col].border_left, cell(col, row)->borders.left);
                } else
                {
                    m_columns[col].border_left = cell(col, row)->borders.left;
                }
                // find minimum right border width
                if(m_columns[col].border_right != 0_px)
                {
                    m_columns[col].border_right = std::min(m_columns[col].border_right, cell(col, row)->borders.right);
                } else
                {
                    m_columns[col].border_right = cell(col, row)->borders.right;
                }
                // find minimum top border width
                if(m_rows[row].border_top != 0_px)
                {
                    m_rows[row].border_top = std::min(m_rows[row].border_top, cell(col, row)->borders.top);
                } else
                {
                    m_rows[row].border_top = cell(col, row)->borders.top;
                }
                // find minimum bottom border width
                if(m_rows[row].border_bottom != 0_px)
                {
                    m_rows[row].border_bottom = std::min(m_rows[row].border_bottom, cell(col, row)->borders.bottom);
                } else
                {
                    m_rows[row].border_bottom = cell(col, row)->borders.bottom;
                }
            }
        }
    }

    if(layout == table_layout_fixed)
    {
        // CSS 2.1 17.5.2.1: a <col> width wins, then a cell in the first row; later rows
        // never affect column widths. Collapsed columns keep their constraints here: their
        // width is computed as if the column were visible and removed afterwards (17.5.5).
        for(int col = 0; col < m_cols_count && col < static_cast<int>(m_column_widths.size()); col++)
        {
            if(col < static_cast<int>(m_column_widths_from_col.size()) && m_column_widths_from_col[col] &&
               !m_column_widths[col].is_predefined())
            {
                m_columns[col].css_width              = m_column_widths[col];
                m_columns[col].width_from_col_element = true;
            }
        }

        if(m_rows_count)
        {
            for(int col = 0; col < m_cols_count; col++)
            {
                table_cell* first_row_cell = cell(col, 0);
                if(!first_row_cell || !first_row_cell->el)
                {
                    continue;
                }
                const css_length& width = first_row_cell->el->css().get_width();
                if(width.is_predefined())
                {
                    continue;
                }

                std::vector<int> columns;
                const int        last_col = std::min(col + first_row_cell->colspan, m_cols_count);
                for(int c = col; c < last_col; c++)
                {
                    if(!m_columns[c].width_from_col_element)
                    {
                        columns.push_back(c);
                    }
                }
                if(columns.empty())
                {
                    continue;
                }

                css_length column_width = width;
                if(columns.size() > 1 && !width.is_expression())
                {
                    const auto column_count = static_cast<float>(columns.size());
                    if(width.has_percentage())
                    {
                        column_width.set_value(width.val() / column_count, css_units_percentage);
                    } else
                    {
                        column_width.set_value(width.val() / column_count, width.units());
                    }
                }

                const pixel_t offset =
                    first_row_cell->el->render_offset_width() / pixel_t(static_cast<int>(columns.size()));
                for(size_t i = 0; i < columns.size(); i++)
                {
                    const int c = columns[i];
                    if(columns.size() > 1 && width.is_expression())
                    {
                        // A math expression cannot be divided symbolically; assign it to
                        // the first unclaimed column and leave the rest auto.
                        if(i == 0)
                        {
                            m_columns[c].css_width        = width;
                            m_columns[c].css_width_offset = first_row_cell->el->render_offset_width();
                        }
                        continue;
                    }
                    m_columns[c].css_width        = column_width;
                    m_columns[c].css_width_offset = offset;
                }
            }
        }
    } else
    {
        for(int col = 0; col < m_cols_count; col++)
        {
            for(int row = 0; row < m_rows_count; row++)
            {
                if(cell(col, row)->el && cell(col, row)->colspan <= 1)
                {
                    if(!cell(col, row)->el->src_el()->css().get_width().is_predefined() &&
                       m_columns[col].css_width.is_predefined())
                    {
                        // The specified cell width is a content width: the cell's padding and its
                        // borders are part of the column (CSS 2.1 17.6.2). A percentage is a share of
                        // the table width for the whole column, so the padding is already inside it.
                        const auto& width                      = cell(col, row)->el->src_el()->css().get_width();
                        m_columns[col].css_width               = width;
                        m_columns[col].width_from_cell         = !is_plain_percentage(width);
                        m_columns[col].width_from_cell_capped  =
                            m_columns[col].width_from_cell &&
                            !cell(col, row)->el->src_el()->css().get_max_width().is_predefined() &&
                            !cell(col, row)->el->src_el()->css().get_max_width().has_percentage() &&
                            !cell(col, row)->el->src_el()->css().get_max_width().is_intrinsic_sizing();
                        m_columns[col].css_width_offset =
                            m_columns[col].width_from_cell ? cell(col, row)->el->render_offset_width() : 0_px;
                    }
                }
            }
        }

        // CSS 2.1 17.5.2.2: a column's width contributes to its minimum width, so a <col> or
        // <colgroup> width that is wider than a cell's specified width still applies.
        for(int col = 0; col < m_cols_count && col < static_cast<int>(m_column_widths.size()); col++)
        {
            if(width_exceeds(m_column_widths[col], 0_px, m_columns[col].css_width, m_columns[col].css_width_offset))
            {
                m_columns[col].css_width              = m_column_widths[col];
                m_columns[col].width_from_cell        = false;
                m_columns[col].width_from_cell_capped = false;
                m_columns[col].css_width_offset       = 0_px;
            }
        }
    }

    for(int col = 0; col < m_cols_count; col++)
    {
        for(int row = 0; row < m_rows_count; row++)
        {
            if(cell(col, row)->el && cell(col, row)->colspan == 1)
            {
                cell(col, row)->el->src_el()->css().set_width(m_columns[col].css_width);
            }
        }
    }
}

litehtml::table_cell* litehtml::table_grid::cell(int t_col, int t_row)
{
    if(t_col >= 0 && t_col < m_cols_count && t_row >= 0 && t_row < m_rows_count)
    {
        return &m_cells[t_row][t_col];
    }
    return nullptr;
}

void litehtml::table_grid::distribute_max_width(pixel_t width, int start, int end)
{
    table_column_accessor_max_width selector;
    distribute_width(width, start, end, &selector);
}

void litehtml::table_grid::distribute_min_width(pixel_t width, int start, int end)
{
    table_column_accessor_min_width selector;
    distribute_width(width, start, end, &selector);
}

void litehtml::table_grid::distribute_width(pixel_t width, int start, int end, table_column_accessor* acc)
{
    if(start < 0 || start >= m_cols_count || end < 0 || end >= m_cols_count)
    {
        return;
    }

    pixel_t          cols_width;
    std::vector<int> columns;
    columns.reserve(static_cast<size_t>(end - start + 1));
    for(int col = start; col <= end; col++)
    {
        columns.push_back(col);
        cols_width += m_columns[col].max_width;
    }
    if(columns.empty())
    {
        return;
    }

    pixel_t add = width / pixel_t(static_cast<int>(columns.size()));
    pixel_t added_width;
    for(const int col : columns)
    {
        if(cols_width != 0_px)
        {
            add = width * (m_columns[col].max_width / cols_width);
        }
        added_width              += add;
        acc->get(m_columns[col]) += add;
    }
    if(added_width < width)
    {
        acc->get(m_columns[columns.front()]) += width - added_width;
    }
}

void litehtml::table_grid::distribute_width(pixel_t width, int start, int end)
{
    if(start < 0 || start >= m_cols_count || end < 0 || end >= m_cols_count)
    {
        return;
    }

    std::vector<table_column*> distribute_columns;

    for(int step = 0; step < 3; step++)
    {
        distribute_columns.clear();

        switch(step)
        {
        case 0:
            {
                // distribute between the columns with width == auto
                for(int col = start; col <= end; col++)
                {
                    if(m_columns[col].css_width.is_predefined())
                    {
                        distribute_columns.push_back(&m_columns[col]);
                    }
                }
            }
            break;
        case 1:
            {
                // distribute between the columns with percents
                for(int col = start; col <= end; col++)
                {
                    if(!m_columns[col].css_width.is_predefined() && m_columns[col].css_width.has_percentage())
                    {
                        distribute_columns.push_back(&m_columns[col]);
                    }
                }
            }
            break;
        case 2:
            {
                // well distribute between all columns
                for(int col = start; col <= end; col++)
                {
                    distribute_columns.push_back(&m_columns[col]);
                }
            }
            break;
        }

        pixel_t added_width;

        if(!distribute_columns.empty())
        {
            pixel_t cols_width;
            for(const auto& column : distribute_columns)
            {
                cols_width += column->max_width - column->min_width;
            }

            if(cols_width != 0_px)
            {
                pixel_t add = width / pixel_t(static_cast<int>(distribute_columns.size()));
                for(const auto& column : distribute_columns)
                {
                    add = width * ((column->max_width - column->min_width) / cols_width);
                    if(column->width + add >= column->min_width)
                    {
                        column->width += add;
                        added_width   += add;
                    } else
                    {
                        added_width   += (column->width - column->min_width) * (add / std::abs(add.value()));
                        column->width  = column->min_width;
                    }
                }
                if(added_width < width && step)
                {
                    distribute_columns.front()->width += width - added_width;
                    added_width                        = width;
                }
            } else
            {
                // No column is more elastic than another: grow them in proportion to
                // their widths, as browsers do. Columns that are all zero wide split
                // the width evenly.
                pixel_t total_width;
                for(const auto& column : distribute_columns)
                {
                    total_width += column->width;
                }
                const pixel_t even_share  = width / pixel_t(static_cast<int>(distribute_columns.size()));
                pixel_t       distributed = 0_px;
                for(const auto& column : distribute_columns)
                {
                    const pixel_t share  = total_width != 0_px ? width * (column->width / total_width) : even_share;
                    column->width       += share;
                    distributed         += share;
                }
                distribute_columns.back()->width += width - distributed;
                added_width                       = width;
            }
        }

        if(added_width == width)
        {
            break;
        }
        width -= added_width;
    }
}

litehtml::pixel_t litehtml::table_grid::calc_fixed_table_width(pixel_t table_width, pixel_t& min_table_width,
                                                               pixel_t& max_table_width)
{
    table_width = std::max(table_width, 0_px);

    // CSS 2.1 17.5.5: a collapsed column's layout is computed as if the column were visible, then
    // its width is removed from the table. Its cells are laid out at that pre-collapse width.
    std::vector<pixel_t> widths(static_cast<size_t>(m_cols_count), 0_px);
    std::vector<float>   percents(static_cast<size_t>(m_cols_count), 0.0f);
    pixel_t              fixed_total   = 0_px;
    float                percent_total = 0.0f;
    int                  auto_count    = 0;

    // Percentage as a number (1 for 1%), resolved against the used table width.
    const auto percentage_of = [table_width](const css_length& length) {
        if(length.is_predefined() || !length.has_percentage())
        {
            return 0.0f;
        }
        if(!length.is_expression())
        {
            return length.val();
        }
        return table_width > 0_px ? length.calc_percent(table_width).value() / table_width.value() * 100 : 0.0f;
    };

    for(int col = 0; col < m_cols_count; col++)
    {
        const auto& column = m_columns[col];
        if(column.css_width.is_predefined())
        {
            auto_count++;
        } else if(column.css_width.has_percentage())
        {
            percents[col]  = percentage_of(column.css_width);
            percent_total += percents[col];
            fixed_total   += column.css_width_offset;
        } else
        {
            widths[col]  = column.css_width.calc_percent(0_px) + column.css_width_offset;
            fixed_total += widths[col];
        }
    }

    // Pixel widths can force the table wider; percentage widths are resolved against
    // the resulting used width and never stretch it.
    const pixel_t used_width = std::max(table_width, fixed_total);
    pixel_t       available  = used_width - fixed_total;

    if(percent_total > 0.0f)
    {
        // With no auto columns (or when percentages already exceed the space left by
        // pixel columns) the percentage columns fill the available space.
        const bool fill_available = auto_count == 0 || available <= used_width * (percent_total / 100.0f);
        pixel_t    distributed    = 0_px;
        for(int col = 0; col < m_cols_count; col++)
        {
            if(percents[col] <= 0.0f)
            {
                continue;
            }
            const pixel_t share =
                fill_available ? available * (percents[col] / percent_total) : used_width * (percents[col] / 100.0f);
            widths[col]  = share + m_columns[col].css_width_offset;
            distributed += share;
        }
        available = fill_available ? 0_px : std::max(available - distributed, 0_px);
    }

    if(auto_count)
    {
        const pixel_t share       = available / pixel_t(auto_count);
        pixel_t       distributed = 0_px;
        int           last_auto   = -1;
        for(int col = 0; col < m_cols_count; col++)
        {
            if(m_columns[col].css_width.is_predefined())
            {
                widths[col]  = share;
                distributed += share;
                last_auto    = col;
            }
        }
        if(last_auto >= 0)
        {
            widths[last_auto] += available - distributed;
        }
    } else if(percent_total <= 0.0f && fixed_total > 0_px && fixed_total < used_width)
    {
        // All columns have pixel widths: spread the extra space proportionally, as
        // browsers do, so the columns fill the table.
        pixel_t distributed = 0_px;
        int     last_fixed  = -1;
        for(int col = 0; col < m_cols_count; col++)
        {
            if(!m_columns[col].css_width.is_predefined() && !m_columns[col].css_width.has_percentage())
            {
                widths[col]  = used_width * (widths[col] / fixed_total);
                distributed += widths[col];
                last_fixed   = col;
            }
        }
        if(last_fixed >= 0)
        {
            widths[last_fixed] += used_width - distributed;
        }
    }

    pixel_t total = 0_px;
    for(int col = 0; col < m_cols_count; col++)
    {
        total += widths[col];
    }
    // Close rounding gaps so the column sum matches the full table width. The gap is taken by
    // the last visible column so the visible width does not shift with a collapsed column.
    if(m_cols_count > 0 && total != used_width)
    {
        int last = m_cols_count - 1;
        while(last >= 0 && column_collapsed(last))
        {
            --last;
        }
        if(last >= 0)
        {
            widths[last] += used_width - total;
            if(widths[last] < 0_px)
            {
                widths[last] = 0_px;
            }
        }
    }

    pixel_t visible_width = 0_px;
    for(int col = 0; col < m_cols_count; col++)
    {
        m_columns[col].width = widths[col];
        if(!column_collapsed(col))
        {
            visible_width += widths[col];
        }
    }

    min_table_width = visible_width;
    max_table_width = visible_width;
    return visible_width;
}

litehtml::pixel_t litehtml::table_grid::calc_table_width(std::optional<pixel_t> block_width, bool is_auto,
                                                         table_layout layout, pixel_t& min_table_width,
                                                         pixel_t& max_table_width)
{
    // CSS 2.1 17.5.2.1: intrinsic sizing and auto-width tables use the automatic algorithm
    // even when 'table-layout: fixed' is specified; fixed layout only applies to a specified width.
    if(is_auto)
    {
        layout = table_layout_auto;
    }
    if(layout == table_layout_fixed && block_width.has_value())
    {
        return calc_fixed_table_width(*block_width, min_table_width, max_table_width);
    }

    // In automatic table layout numeric cell widths are preferences, not unshrinkable content minima.
    // Keep the measured content floor separate so a constrained table can shrink
    // these columns without overflowing their contents. Fixed table layout keeps them as minima.
    //
    // Also, calculate the "maximum" cell width of each cell: formatting the content without breaking lines other than
    // where explicit line breaks occur.

    for(int row = 0; row < rows_count(); row++)
    {
        for(int col = 0; col < cols_count(); col++)
        {
            table_cell* cell = this->cell(col, row);
            if(cell && cell->el)
            {
                // CSS 2.1 17.5.5: a collapsed column's layout is computed as if the column were
                // visible and its width removed afterwards, so its cells are measured normally.
                cell->min_width = cell->el->get_intrinsic_min_size().width;
                cell->max_width = cell->el->get_intrinsic_max_size().width;
                const auto& css = cell->el->css();
                if(layout == table_layout_auto && !css.get_width().is_predefined() &&
                   !css.get_width().has_percentage() && !css.get_min_width().is_intrinsic_sizing() &&
                   !css.get_max_width().is_intrinsic_sizing())
                {
                    css_length minimum;
                    minimum.predef(sizing_min_content);
                    const pixel_t content_min_width =
                        cell->el->resolve_intrinsic_width(minimum, 0_px) + cell->el->render_offset_width();
                    // max-width caps the cell's contribution (including its content minimum) unless a
                    // larger min-width wins over it. The intrinsic pass already applied max-width to
                    // cell->max_width, so reuse that resolved upper bound here.
                    cell->min_width = std::min(content_min_width, cell->max_width);
                    if(!css.get_min_width().is_predefined())
                    {
                        const pixel_t min_width = css.get_min_width().calc_percent(block_width.value_or(0_px)) +
                                                  cell->el->render_offset_width();
                        cell->min_width = std::max(cell->min_width, min_width);
                    }
                    cell->max_width = std::max(cell->max_width, cell->min_width);
                }
                if(m_collapsed_borders.size() == static_cast<size_t>(m_rows_count * m_cols_count))
                {
                    // In the collapsing model a cell takes up half of the collapsed borders on its
                    // edges, so the width it contributes to the column is not measured with its own
                    // borders (CSS 2.1 17.6.2).
                    const borders& collapsed = m_collapsed_borders[row * m_cols_count + col];
                    const pixel_t  delta =
                        (collapsed.left.width + collapsed.right.width) / 2 - cell->borders.left - cell->borders.right;
                    cell->min_width = std::max(cell->min_width + delta, 0_px);
                    cell->max_width = std::max(cell->max_width + delta, cell->min_width);
                }
            }
        }
    }

    // For each column, determine a maximum and minimum column width from the cells that span only that column.
    // The minimum is the largest hard cell minimum; numeric column widths
    // remain preferred widths for the allocation below.
    // The maximum is that required by the cell with the largest maximum cell width (or the column 'width', whichever is
    // larger).

    for(int col = 0; col < cols_count(); col++)
    {
        column(col).max_width = 0;
        column(col).min_width = 0;
        for(int row = 0; row < rows_count(); row++)
        {
            if(cell(col, row)->colspan <= 1)
            {
                column(col).max_width = std::max(column(col).max_width, cell(col, row)->max_width);
                column(col).min_width = std::max(column(col).min_width, cell(col, row)->min_width);
            }
        }
        if(col < static_cast<int>(m_column_min_widths.size()) && m_column_min_widths[col] > 0_px)
        {
            column(col).min_width = std::max(column(col).min_width, m_column_min_widths[col]);
            column(col).max_width = std::max(column(col).max_width, column(col).min_width);
        }
    }

    // For each cell that spans more than one column, increase the minimum widths of the columns it spans so that
    // together,
    // they are at least as wide as the cell. Do the same for the maximum widths.
    // If possible, widen all spanned columns by approximately the same amount.

    // Cells spanning fewer columns first (as browsers do): a wide span then only adds what the
    // columns still lack once the narrower spans inside it are accounted for, instead of being
    // spread over all its columns and added to again (e.g. a colspan="8" image cell over a
    // colspan="2" price cell in mail newsletters)
    std::vector<std::pair<int, int>> spanning; // (col, row)
    for(int col = 0; col < cols_count(); col++)
    {
        for(int row = 0; row < rows_count(); row++)
        {
            if(cell(col, row)->colspan > 1)
            {
                spanning.emplace_back(col, row);
            }
        }
    }
    std::stable_sort(spanning.begin(), spanning.end(),
                     [this](const std::pair<int, int>& a, const std::pair<int, int>& b) {
                         return cell(a.first, a.second)->colspan < cell(b.first, b.second)->colspan;
                     });

    for(const auto& [col, row] : spanning)
    {
        {
            {
                pixel_t max_total_width = column(col).max_width;
                pixel_t min_total_width = column(col).min_width;
                for(int col2 = col + 1; col2 < col + cell(col, row)->colspan; col2++)
                {
                    max_total_width += column(col2).max_width;
                    min_total_width += column(col2).min_width;
                }
                if(min_total_width < cell(col, row)->min_width)
                {
                    distribute_min_width(cell(col, row)->min_width - min_total_width, col,
                                         col + cell(col, row)->colspan - 1);
                }
                if(max_total_width < cell(col, row)->max_width)
                {
                    distribute_max_width(cell(col, row)->max_width - max_total_width, col,
                                         col + cell(col, row)->colspan - 1);
                }
            }
        }
    }

    for(int col = 0; col < cols_count() && col < static_cast<int>(m_column_min_widths.size()); col++)
    {
        if(m_column_min_widths[col] > 0_px)
        {
            column(col).max_width = std::max(column(col).max_width, column(col).min_width);
        }
    }

    min_table_width = 0; // MIN
    max_table_width = 0; // MAX

    pixel_t cur_width = 0_px;
    pixel_t max_w     = 0_px;
    pixel_t min_w     = 0_px;

    for(int col = 0; col < m_cols_count; col++)
    {
        if(!column_collapsed(col))
        {
            min_table_width += m_columns[col].min_width;
            max_table_width += m_columns[col].max_width;
        }

        if(!m_columns[col].css_width.is_predefined() && block_width.has_value())
        {
            m_columns[col].width =
                m_columns[col].css_width.calc_percent(block_width.value()) + m_columns[col].css_width_offset;
            for(int row = 0; row < rows_count(); ++row)
            {
                const auto* entry = cell(col, row);
                if(entry && entry->el &&
                   (entry->el->css().get_min_width().is_intrinsic_sizing() ||
                    entry->el->css().get_max_width().is_intrinsic_sizing()))
                {
                    m_columns[col].width = std::min(m_columns[col].width, *block_width);
                    break;
                }
            }
            if(m_columns[col].width_from_cell_capped)
            {
                // The cell's specified width is capped by its max-width during measurement; use the
                // resulting column maximum as the preferred width instead of the raw css_width.
                m_columns[col].width = std::min(m_columns[col].width, m_columns[col].max_width);
            }
            m_columns[col].width = std::max(m_columns[col].width, m_columns[col].min_width);
        } else
        {
            m_columns[col].width  = m_columns[col].min_width;
            max_w                += m_columns[col].max_width;
            min_w                += m_columns[col].min_width;
        }

        cur_width += m_columns[col].width;
    }

    // The table's displayed width excludes collapsed columns; their computed widths stay in
    // m_columns[col].width for laying out their cells (CSS 2.1 17.5.5).
    const auto visible_width = [this]() {
        pixel_t width = 0_px;
        for(int col = 0; col < m_cols_count; col++)
        {
            if(!column_collapsed(col))
            {
                width += m_columns[col].width;
            }
        }
        return width;
    };

    if(!block_width.has_value() || cur_width == block_width)
    {
        return visible_width();
    }

    // The percentage of a column width, as a number (1 for 1%). Zero for the other columns.
    const auto percentage_coefficient = [&](const css_length& length) {
        if(length.is_predefined() || !length.has_percentage())
        {
            return 0.0f;
        }
        if(!length.is_expression())
        {
            return length.val();
        }
        return *block_width > 0_px ? length.calc_percent(*block_width).value() / block_width->value() * 100 : 0.0f;
    };

    if(cur_width < block_width)
    {
        if(cur_width - min_w + max_w <= block_width)
        {
            cur_width = 0;
            for(int col = 0; col < m_cols_count; col++)
            {
                if(m_columns[col].css_width.is_predefined())
                {
                    m_columns[col].width = m_columns[col].max_width;
                }
                cur_width += m_columns[col].width;
            }
            if(cur_width == block_width)
            {
                return visible_width();
            }
            if(is_auto)
            {
                // A percentage column width is resolved against the table width, so a percentage column
                // cannot be narrower than its content: widen the table until every percentage column fits,
                // but not beyond the available width. An auto-width table stretches this way when a
                // percentage column cannot hold its content at the shrink-to-fit width.
                pixel_t required_width = 0_px;
                for(const auto& column : m_columns)
                {
                    const float percent = percentage_coefficient(column.css_width);
                    if(percent > 0.0f)
                    {
                        required_width = std::max(required_width, column.min_width * 100_px / percent);
                    }
                }
                const pixel_t available_width = std::max(min_table_width, block_width.value());
                const pixel_t target_width    = std::min(available_width, required_width);
                if(target_width <= cur_width)
                {
                    return visible_width();
                }
                distribute_width(target_width - cur_width, 0, m_cols_count - 1);
                cur_width = 0_px;
                for(int col = 0; col < m_cols_count; col++)
                {
                    cur_width += m_columns[col].width;
                }
                return visible_width();
            }
        }
        distribute_width(block_width.value() - cur_width, 0, m_cols_count - 1);
        cur_width = 0;
        for(int col = 0; col < m_cols_count; col++)
        {
            cur_width += m_columns[col].width;
        }
    } else
    {
        pixel_t fixed_width = 0_px;
        float   percent     = 0;
        for(int col = 0; col < m_cols_count; col++)
        {
            if(!m_columns[col].css_width.is_predefined() && m_columns[col].css_width.has_percentage())
            {
                percent += percentage_coefficient(m_columns[col].css_width);
            } else
            {
                fixed_width += m_columns[col].width;
            }
        }
        auto scale = percent > 0 ? static_cast<float>(100.0 / percent) : 1.0f;
        if(pixel_t(scale) != 1_px)
        {
            cur_width = 0;
            for(int col = 0; col < m_cols_count; col++)
            {
                if(!m_columns[col].css_width.is_predefined() && m_columns[col].css_width.has_percentage())
                {
                    css_length  w;
                    const float coefficient = percentage_coefficient(m_columns[col].css_width);
                    w.set_value(coefficient * scale, css_units_percentage);
                    m_columns[col].width = w.calc_percent(block_width->value() - fixed_width);
                    if(m_columns[col].width < m_columns[col].min_width)
                    {
                        m_columns[col].width = m_columns[col].min_width;
                    }
                }
                cur_width += m_columns[col].width;
            }
        }
        // If the table is still too wide shrink columns with % widths
        if(cur_width > block_width)
        {
            while(true)
            {
                bool shrunk = false;
                for(int col = 0; col < m_cols_count; col++)
                {
                    if(!m_columns[col].css_width.is_predefined() && m_columns[col].css_width.has_percentage())
                    {
                        if(m_columns[col].width > m_columns[col].min_width)
                        {
                            m_columns[col].width--;
                            cur_width--;
                            shrunk = true;
                            if(cur_width <= block_width)
                            {
                                break;
                            }
                        }
                    }
                }
                if(cur_width <= block_width || !shrunk)
                {
                    break;
                }
            }
            // Automatic layout: shrink pixel-width columns from their preferred widths towards their content
            // minima in proportion to the shrinkable range (preferred - minimum) of each column.
            if(cur_width > block_width && layout == table_layout_auto)
            {
                pixel_t other_width      = 0_px;
                pixel_t minimum_width    = 0_px;
                pixel_t shrinkable_width = 0_px;
                for(const auto& column : m_columns)
                {
                    if(!column.css_width.is_predefined() && !column.css_width.has_percentage())
                    {
                        minimum_width    += column.min_width;
                        shrinkable_width += column.width - column.min_width;
                    } else
                    {
                        other_width += column.width;
                    }
                }
                const pixel_t available = std::max(*block_width - other_width - minimum_width, 0_px);
                const float   ratio     = shrinkable_width > 0_px ? (available / shrinkable_width).value() : 0.0f;
                if(ratio < 1.0f)
                {
                    cur_width = 0_px;
                    for(auto& column : m_columns)
                    {
                        if(!column.css_width.is_predefined() && !column.css_width.has_percentage())
                        {
                            column.width = column.min_width + (column.width - column.min_width) * ratio;
                        }
                        cur_width += column.width;
                    }
                }
            }
        }
    }
    return visible_width();
}

void litehtml::table_grid::clear()
{
    m_rows_count      = 0;
    m_cols_count      = 0;
    m_row_group_start = 0;
    m_cells.clear();
    m_columns.clear();
    m_rows.clear();
    m_collapsed_borders.clear();
    m_collapsed_columns.clear();
}

void litehtml::table_grid::calc_horizontal_positions(const margins& table_borders, border_collapse bc,
                                                     pixel_t bdr_space_x, bool rtl)
{
    if(bc == border_collapse_separate)
    {
        pixel_t left               = bdr_space_x;
        pixel_t last_visible_right = left;
        bool    has_visible        = false;
        for(int i = 0; i < m_cols_count; i++)
        {
            const int col_index = rtl ? m_cols_count - i - 1 : i;
            auto&     column    = m_columns[col_index];
            if(column_collapsed(col_index))
            {
                // CSS 2.1 17.5.5: a collapsed column takes no width and adds no border spacing; it
                // sits at the preceding visible column's right edge.
                column.left  = has_visible ? last_visible_right : left;
                column.right = column.left;
                continue;
            }
            column.left        = left;
            column.right       = column.left + column.width;
            last_visible_right = column.right;
            has_visible        = true;
            left               = column.right + bdr_space_x;
        }
    } else
    {
        // Column edges are the center lines of the collapsed borders; the table's box holds half of
        // the outer ones, like the row positions do (CSS 2.1 17.6.2).
        pixel_t left = m_collapsed_left / 2 - table_borders.left;
        for(int i = 0; i < m_cols_count; i++)
        {
            const int col_index = rtl ? m_cols_count - i - 1 : i;
            auto&     column    = m_columns[col_index];
            if(column_collapsed(col_index))
            {
                column.left  = left;
                column.right = left;
                continue;
            }
            column.left  = left;
            column.right = column.left + column.width;
            left         = column.right;
        }
    }
}

void litehtml::table_grid::calc_vertical_positions(const margins& table_borders, border_collapse bc,
                                                   pixel_t bdr_space_y)
{
    if(bc == border_collapse_separate)
    {
        pixel_t top = bdr_space_y;
        for(int i = 0; i < m_rows_count; i++)
        {
            m_rows[i].top    = top;
            m_rows[i].bottom = m_rows[i].top + m_rows[i].height;
            top              = m_rows[i].bottom + bdr_space_y;
        }
    } else
    {
        // Row heights already hold half of the collapsed borders on their edges
        // (CSS 2.1 17.6.2); the table's border box holds half of the outer ones.
        pixel_t top = m_collapsed_top / 2 - table_borders.top;
        for(int i = 0; i < m_rows_count; i++)
        {
            m_rows[i].top    = top;
            m_rows[i].bottom = m_rows[i].top + m_rows[i].height;
            top              = m_rows[i].bottom;
        }
    }
}

void litehtml::table_grid::calc_collapsed_borders(const borders&              table_borders,
                                                  const std::vector<borders>& column_borders,
                                                  const std::vector<borders>& column_group_borders, bool rtl)
{
    // The cell covering each slot of the grid, spanned slots included
    std::vector<table_cell*> owners(static_cast<size_t>(m_rows_count * m_cols_count), nullptr);
    for(int row = 0; row < m_rows_count; row++)
    {
        for(int col = 0; col < m_cols_count; col++)
        {
            table_cell* c = cell(col, row);
            if(!c->el)
            {
                continue;
            }
            for(int r = row; r < std::min(row + c->rowspan, m_rows_count); r++)
            {
                for(int k = col; k < std::min(col + c->colspan, m_cols_count); k++)
                {
                    owners[r * m_cols_count + k] = c;
                }
            }
        }
    }

    // The borders of the rows and of their groups, and the group each row belongs to.
    std::vector<borders>            row_borders(m_rows_count);
    std::vector<borders>            row_group_borders(m_rows_count);
    std::vector<const render_item*> row_groups(m_rows_count, nullptr);
    for(int row = 0; row < m_rows_count; row++)
    {
        const auto& row_item = m_rows[row].el_row;
        if(!row_item)
        {
            continue;
        }
        row_borders[row] = row_item->get_styled_borders();
        const auto group = row_item->parent();
        if(is_row_group(group))
        {
            row_groups[row]        = group.get();
            row_group_borders[row] = group->get_styled_borders();
        }
    }

    // The styled borders of the cell covering each slot, so a border can be looked up for a slot
    // covered by a spanning cell as well. The widths come from the cell's own borders, kept in the
    // slot: during layout the cell item's borders hold the collapsed ones.
    std::vector<std::optional<borders>> styled(owners.size());
    for(size_t i = 0; i < owners.size(); i++)
    {
        if(const table_cell* owner = owners[i])
        {
            const auto& css_borders = owner->el->src_el()->css().get_borders();
            borders     cell_borders;
            cell_borders.left.width   = owner->borders.left;
            cell_borders.left.style   = css_borders.left.style;
            cell_borders.left.color   = css_borders.left.color;
            cell_borders.right.width  = owner->borders.right;
            cell_borders.right.style  = css_borders.right.style;
            cell_borders.right.color  = css_borders.right.color;
            cell_borders.top.width    = owner->borders.top;
            cell_borders.top.style    = css_borders.top.style;
            cell_borders.top.color    = css_borders.top.color;
            cell_borders.bottom.width = owner->borders.bottom;
            cell_borders.bottom.style = css_borders.bottom.style;
            cell_borders.bottom.color = css_borders.bottom.color;
            styled[i]                 = cell_borders;
        }
    }
    const auto border_of = [&](int col, int row) -> const borders& {
        static const borders empty;
        if(col < 0 || col >= m_cols_count || row < 0 || row >= m_rows_count)
        {
            return empty;
        }
        const auto& value = styled[row * m_cols_count + col];
        return value ? *value : empty;
    };
    const auto column_border_of = [](const std::vector<borders>& list, int col) -> const borders& {
        static const borders empty;
        if(col < 0 || col >= static_cast<int>(list.size()))
        {
            return empty;
        }
        return list[col];
    };

    m_collapsed_borders.assign(owners.size(), borders());
    m_collapsed_top       = 0_px;
    m_collapsed_bottom    = 0_px;
    m_collapsed_left      = 0_px;
    m_collapsed_right     = 0_px;
    const auto start_side = rtl ? &borders::right : &borders::left;
    const auto end_side   = rtl ? &borders::left : &borders::right;
    for(int row = 0; row < m_rows_count; row++)
    {
        for(int col = 0; col < m_cols_count; col++)
        {
            table_cell* c = cell(col, row);
            if(!c->el)
            {
                continue;
            }
            const int      last_row     = std::min(row + c->rowspan, m_rows_count) - 1;
            const int      last_col     = std::min(col + c->colspan, m_cols_count) - 1;
            const borders& cell_borders = border_of(col, row);

            borders& collapsed = m_collapsed_borders[row * m_cols_count + col];

            // A shared edge resolves the same border from both sides: the cell above or at
            // inline-start is considered first, so it wins ties (CSS 2.1 17.6.3).
            collapsed_border top;
            if(row > 0)
            {
                for(int k = col; k <= last_col; k++)
                {
                    top.add(border_of(k, row - 1).bottom, border_priority_cell);
                }
                top.add(row_borders[row - 1].bottom, border_priority_row);
                if(row_groups[row - 1] != row_groups[row])
                {
                    top.add(row_group_borders[row - 1].bottom, border_priority_row_group);
                }
            }
            top.add(cell_borders.top, border_priority_cell);
            top.add(row_borders[row].top, border_priority_row);
            if(row == 0 || row_groups[row - 1] != row_groups[row])
            {
                top.add(row_group_borders[row].top, border_priority_row_group);
            }
            if(row == 0)
            {
                top.add(table_borders.top, border_priority_table);
                for(int k = col; k <= last_col; k++)
                {
                    top.add(column_border_of(column_borders, k).top, border_priority_column);
                    top.add(column_border_of(column_group_borders, k).top, border_priority_column_group);
                }
            }
            collapsed.top = top.value;

            collapsed_border bottom;
            bottom.add(cell_borders.bottom, border_priority_cell);
            bottom.add(row_borders[last_row].bottom, border_priority_row);
            if(last_row == m_rows_count - 1 || row_groups[last_row + 1] != row_groups[last_row])
            {
                bottom.add(row_group_borders[last_row].bottom, border_priority_row_group);
            }
            if(last_row < m_rows_count - 1)
            {
                for(int k = col; k <= last_col; k++)
                {
                    bottom.add(border_of(k, last_row + 1).top, border_priority_cell);
                }
                bottom.add(row_borders[last_row + 1].top, border_priority_row);
                if(row_groups[last_row + 1] != row_groups[last_row])
                {
                    bottom.add(row_group_borders[last_row + 1].top, border_priority_row_group);
                }
            }
            if(last_row == m_rows_count - 1)
            {
                bottom.add(table_borders.bottom, border_priority_table);
                for(int k = col; k <= last_col; k++)
                {
                    bottom.add(column_border_of(column_borders, k).bottom, border_priority_column);
                    bottom.add(column_border_of(column_group_borders, k).bottom, border_priority_column_group);
                }
            }
            collapsed.bottom = bottom.value;

            collapsed_border start;
            if(col > 0)
            {
                for(int r = row; r <= last_row; r++)
                {
                    start.add(border_of(col - 1, r).*end_side, border_priority_cell);
                }
                start.add(column_border_of(column_borders, col - 1).*end_side, border_priority_column);
                start.add(column_border_of(column_group_borders, col - 1).*end_side, border_priority_column_group);
            }
            start.add(cell_borders.*start_side, border_priority_cell);
            start.add(column_border_of(column_borders, col).*start_side, border_priority_column);
            start.add(column_border_of(column_group_borders, col).*start_side, border_priority_column_group);
            if(col == 0)
            {
                for(int r = row; r <= last_row; r++)
                {
                    start.add(row_borders[r].*start_side, border_priority_row);
                    start.add(row_group_borders[r].*start_side, border_priority_row_group);
                }
                start.add(table_borders.*start_side, border_priority_table);
            }
            collapsed.*start_side = start.value;

            collapsed_border end;
            end.add(cell_borders.*end_side, border_priority_cell);
            end.add(column_border_of(column_borders, last_col).*end_side, border_priority_column);
            end.add(column_border_of(column_group_borders, last_col).*end_side, border_priority_column_group);
            if(last_col < m_cols_count - 1)
            {
                for(int r = row; r <= last_row; r++)
                {
                    end.add(border_of(last_col + 1, r).*start_side, border_priority_cell);
                }
                end.add(column_border_of(column_borders, last_col + 1).*start_side, border_priority_column);
                end.add(column_border_of(column_group_borders, last_col + 1).*start_side, border_priority_column_group);
            }
            if(last_col == m_cols_count - 1)
            {
                for(int r = row; r <= last_row; r++)
                {
                    end.add(row_borders[r].*end_side, border_priority_row);
                    end.add(row_group_borders[r].*end_side, border_priority_row_group);
                }
                end.add(table_borders.*end_side, border_priority_table);
            }
            collapsed.*end_side = end.value;

            if(row == 0)
            {
                m_collapsed_top = std::max(m_collapsed_top, collapsed.top.width);
            }
            if(last_row == m_rows_count - 1)
            {
                m_collapsed_bottom = std::max(m_collapsed_bottom, collapsed.bottom.width);
            }
            if(col == 0)
            {
                auto& outer = rtl ? m_collapsed_right : m_collapsed_left;
                outer       = std::max(outer, (collapsed.*start_side).width);
            }
            if(last_col == m_cols_count - 1)
            {
                auto& outer = rtl ? m_collapsed_left : m_collapsed_right;
                outer       = std::max(outer, (collapsed.*end_side).width);
            }
        }
    }

    // A column whose css width comes from a cell is sized by that content width plus the cell's box:
    // its padding and, instead of its own borders, half of the collapsed borders on its edges
    // (CSS 2.1 17.6.2). The offset is assigned, so repeated passes resolve the same value.
    for(int row = 0; row < m_rows_count; row++)
    {
        for(int col = 0; col < m_cols_count; col++)
        {
            const table_cell* c = cell(col, row);
            if(!c || !c->el || c->colspan != 1 || col >= static_cast<int>(m_columns.size()) ||
               !m_columns[col].width_from_cell)
            {
                continue;
            }
            const borders& collapsed        = m_collapsed_borders[row * m_cols_count + col];
            const pixel_t  half             = (collapsed.left.width + collapsed.right.width) / 2;
            m_columns[col].css_width_offset = c->el->css().get_box_sizing() == box_sizing_content_box
                                                  ? c->el->get_paddings().width() + half
                                                  : half - c->borders.left - c->borders.right;
        }
    }
}

void litehtml::table_grid::calc_rows_height(pixel_t blockHeight, pixel_t /*borderSpacingY*/)
{
    // compute vertical size inferred by cells
    for(auto& row : m_rows)
    {
        if(!row.css_height.is_predefined())
        {
            if(!row.css_height.has_percentage())
            {
                if(row.height < pixel_t(row.css_height.val()))
                {
                    row.height = pixel_t(row.css_height.val());
                }
            }
        }
    }

    // A definite height on a row group is a minimum for the rows in that group. Chrome applies
    // it while ignoring a row group's max-height; auto rows absorb the extra height, matching the
    // table-level height distribution below.
    const auto distribute_group_height = [&](int first_row, int last_row, pixel_t group_height) {
        pixel_t current_height = 0_px;
        for(int r = first_row; r <= last_row; r++)
        {
            current_height += m_rows[r].height;
        }
        if(group_height <= current_height)
        {
            return;
        }

        pixel_t extra_height = group_height - current_height;
        int     auto_count   = 0;
        for(int r = first_row; r <= last_row; r++)
        {
            if(m_rows[r].css_height.is_predefined())
            {
                auto_count++;
            }
        }

        if(auto_count > 0)
        {
            const pixel_t extra_row_height = extra_height / pixel_t(auto_count);
            for(int r = first_row; r <= last_row; r++)
            {
                if(m_rows[r].css_height.is_predefined())
                {
                    m_rows[r].height += extra_row_height;
                }
            }
        } else
        {
            const pixel_t extra_row_height = extra_height / pixel_t(last_row - first_row + 1);
            for(int r = first_row; r <= last_row; r++)
            {
                m_rows[r].height += extra_row_height;
            }
        }
    };

    for(int start = 0; start < rows_count();)
    {
        const auto start_el = m_rows[start].el_row;
        const auto group    = start_el ? start_el->parent() : nullptr;
        int        last     = start;
        if(group && is_row_group(group))
        {
            while(last + 1 < rows_count())
            {
                const auto next_el = m_rows[last + 1].el_row;
                if(!next_el || next_el->parent() != group)
                {
                    break;
                }
                last++;
            }
            const auto& height = group->src_el()->css().get_height();
            if(!height.is_predefined() && !height.has_percentage() && !height.is_intrinsic_sizing())
            {
                distribute_group_height(start, last, pixel_t(height.val()));
            }
        }
        start = last + 1;
    }

    pixel_t min_table_height = 0_px;
    for(auto& row : m_rows)
    {
        row.min_height    = row.height;
        min_table_height += row.height;
    }

    // min_table_height += borderSpacingY * ((int) m_rows.size() + 1);

    if(blockHeight > min_table_height)
    {
        pixel_t extra_height = blockHeight - min_table_height;
        int     auto_count   = 0; // number of rows with height=auto
        for(auto& row : m_rows)
        {
            if(!row.css_height.is_predefined() && row.css_height.has_percentage())
            {
                row.height = row.css_height.calc_percent(blockHeight);
                if(row.height < row.min_height)
                {
                    row.height = row.min_height;
                }

                extra_height -= row.height - row.min_height;

                if(extra_height <= 0_px)
                {
                    break;
                }
            } else if(row.css_height.is_predefined())
            {
                auto_count++;
            }
        }
        if(extra_height > 0_px)
        {
            if(auto_count)
            {
                // distribute height to the rows with height=auto
                pixel_t extra_row_height = extra_height / pixel_t(auto_count);
                for(auto& row : m_rows)
                {
                    if(row.css_height.is_predefined())
                    {
                        row.height += extra_row_height;
                    }
                }
            } else
            {
                // We don't have rows with height=auto, so distribute height to all rows
                if(!m_rows.empty())
                {
                    pixel_t extra_row_height = extra_height / pixel_t(static_cast<int>(m_rows.size()));
                    for(auto& row : m_rows)
                    {
                        row.height += extra_row_height;
                    }
                }
            }
        } else if(extra_height < 0_px)
        {
            extra_height = -extra_height;
            for(auto row = m_rows.rbegin(); row < m_rows.rend() && extra_height > 0_px; row++)
            {
                if(row->height > row->min_height)
                {
                    if(row->height - extra_height >= row->min_height)
                    {
                        row->height  -= extra_height;
                        extra_height  = 0;
                    } else
                    {
                        extra_height -= row->height - row->min_height;
                        row->height   = row->min_height;
                    }
                }
            }
        }
    }
}

//////////////////////////////////////////////////////////////////////////

litehtml::pixel_t& litehtml::table_column_accessor_max_width::get(table_column& col)
{
    return col.max_width;
}

litehtml::pixel_t& litehtml::table_column_accessor_min_width::get(table_column& col)
{
    return col.min_width;
}

litehtml::pixel_t& litehtml::table_column_accessor_width::get(table_column& col)
{
    return col.width;
}

litehtml::table_row::table_row(pixel_t h, const std::shared_ptr<render_item>& row)
{
    min_height    = 0;
    height        = h;
    el_row        = row;
    border_bottom = 0;
    border_top    = 0;
    top           = 0;
    bottom        = 0;
    baseline      = 0;
    if(row)
    {
        css_height = row->src_el()->css().get_height();
    }
}
