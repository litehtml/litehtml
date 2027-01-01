#ifndef LITEHTML_TABLE_H
#define LITEHTML_TABLE_H

#include <optional>
#include <vector>
#include <memory>
#include "borders.h"
#include "css_length.h"
#include "formatting_context.h"
#include "types.h"

namespace litehtml
{
    class render_item;

    struct table_row
    {
        using vector = std::vector<table_row>;

        pixel_t                      height;
        pixel_t                      border_top;
        pixel_t                      border_bottom;
        std::shared_ptr<render_item> el_row;
        pixel_t                      top;
        pixel_t                      bottom;
        // Distance from the row's top to its baseline (CSS 2.1 17.5.3). The bottom of the row is
        // used when no cell of the row is aligned at the baseline.
        pixel_t    baseline;
        css_length css_height;
        pixel_t    min_height;

        table_row()
        {
            min_height    = 0;
            top           = 0;
            bottom        = 0;
            baseline      = 0;
            border_bottom = 0;
            border_top    = 0;
            height        = 0;
            el_row        = nullptr;
            css_height.predef(0);
        }

        table_row(pixel_t h, const std::shared_ptr<render_item>& row);

        table_row(const table_row& val)
        {
            min_height    = val.min_height;
            top           = val.top;
            bottom        = val.bottom;
            baseline      = val.baseline;
            border_bottom = val.border_bottom;
            border_top    = val.border_top;
            height        = val.height;
            css_height    = val.css_height;
            el_row        = val.el_row;
        }

        table_row(table_row&& val) noexcept
        {
            min_height    = val.min_height;
            top           = val.top;
            bottom        = val.bottom;
            baseline      = val.baseline;
            border_bottom = val.border_bottom;
            border_top    = val.border_top;
            height        = val.height;
            css_height    = val.css_height;
            el_row        = std::move(val.el_row);
        }
    };

    struct table_column
    {
        using vector = std::vector<table_column>;

        pixel_t    min_width;
        pixel_t    max_width;
        pixel_t    width;
        css_length css_width;
        pixel_t    border_left;
        pixel_t    border_right;
        pixel_t    left;
        pixel_t    right;
        // Extra box offset of the first-row cell that supplied the fixed width (see render_offset_width())
        pixel_t css_width_offset;
        // The css_width came from a <col> element (fixed layout gives it priority)
        bool width_from_col_element;
        // The css_width came from a cell: it is a content width, the cell's padding and its share
        // of the borders are added to it
        bool width_from_cell;
        // The cell that supplied css_width also has a definite max-width, so the column's
        // preferred width must be capped by the cell-derived column maximum (CSS Tables 3).
        bool width_from_cell_capped;

        table_column()
        {
            left                   = 0;
            right                  = 0;
            border_left            = 0;
            border_right           = 0;
            min_width              = 0;
            max_width              = 0;
            width                  = 0;
            css_width_offset       = 0;
            width_from_col_element = false;
            width_from_cell        = false;
            width_from_cell_capped = false;
            css_width.predef(0);
        }

        table_column(pixel_t min_w, pixel_t max_w)
        {
            left                   = 0;
            right                  = 0;
            border_left            = 0;
            border_right           = 0;
            max_width              = max_w;
            min_width              = min_w;
            width                  = 0;
            css_width_offset       = 0;
            width_from_col_element = false;
            width_from_cell        = false;
            width_from_cell_capped = false;
            css_width.predef(0);
        }

        table_column(const table_column& val)
        {
            left                   = val.left;
            right                  = val.right;
            border_left            = val.border_left;
            border_right           = val.border_right;
            max_width              = val.max_width;
            min_width              = val.min_width;
            width                  = val.width;
            css_width              = val.css_width;
            css_width_offset       = val.css_width_offset;
            width_from_col_element = val.width_from_col_element;
            width_from_cell        = val.width_from_cell;
            width_from_cell_capped = val.width_from_cell_capped;
        }
    };

    class table_column_accessor
    {
      public:
        virtual pixel_t& get(table_column& col) = 0;

      protected:
        ~table_column_accessor() = default;
    };

    class table_column_accessor_max_width final : public table_column_accessor
    {
      public:
        pixel_t& get(table_column& col) override;
    };

    class table_column_accessor_min_width final : public table_column_accessor
    {
      public:
        pixel_t& get(table_column& col) override;
    };

    class table_column_accessor_width final : public table_column_accessor
    {
      public:
        pixel_t& get(table_column& col) override;
    };

    struct table_cell
    {
        std::shared_ptr<render_item> el;
        int                          colspan;
        int                          rowspan;
        pixel_t                      min_width;
        pixel_t                      min_height;
        pixel_t                      max_width;
        pixel_t                      max_height;
        pixel_t                      width;
        pixel_t                      height;
        // Distance from the top of the cell's row to the cell's baseline (CSS 2.1 17.5.3).
        pixel_t baseline;
        // Whether the baseline came from an in-flow line box of the cell. A cell without one has
        // no line to move when it is aligned to the row baseline.
        bool    has_content_baseline;
        margins borders;

        table_cell()
        {
            min_width            = 0;
            min_height           = 0;
            max_width            = 0;
            max_height           = 0;
            width                = 0;
            height               = 0;
            baseline             = 0;
            has_content_baseline = false;
            colspan              = 1;
            rowspan              = 1;
            el                   = nullptr;
        }

        table_cell(const table_cell& val)
        {
            el                   = val.el;
            colspan              = val.colspan;
            rowspan              = val.rowspan;
            width                = val.width;
            height               = val.height;
            min_width            = val.min_width;
            min_height           = val.min_height;
            max_width            = val.max_width;
            max_height           = val.max_height;
            baseline             = val.baseline;
            has_content_baseline = val.has_content_baseline;
            borders              = val.borders;
        }

        table_cell(table_cell&& val) noexcept
        {
            el                   = std::move(val.el);
            colspan              = val.colspan;
            rowspan              = val.rowspan;
            width                = val.width;
            height               = val.height;
            min_width            = val.min_width;
            min_height           = val.min_height;
            max_width            = val.max_width;
            max_height           = val.max_height;
            baseline             = val.baseline;
            has_content_baseline = val.has_content_baseline;
            borders              = val.borders;
        }
    };

    class table_grid
    {
      public:
        using rows = std::vector<std::vector<table_cell>>;

      private:
        int                  m_rows_count = 0;
        int                  m_cols_count = 0;
        rows                 m_cells;
        table_column::vector m_columns;
        table_row::vector    m_rows;
        pixel_t              m_top_captions_height    = 0_px;
        pixel_t              m_bottom_captions_height = 0_px;
        std::vector<borders> m_collapsed_borders;       // per grid slot: the resolved borders of the cell
        pixel_t              m_collapsed_top    = 0_px; // the widest collapsed border on the table's top edge
        pixel_t              m_collapsed_bottom = 0_px; // the widest collapsed border on the table's bottom edge
        pixel_t              m_collapsed_left   = 0_px; // the widest collapsed border on the table's left edge
        pixel_t              m_collapsed_right  = 0_px; // the widest collapsed border on the table's right edge

        std::vector<std::shared_ptr<render_item>> m_captions;
        std::vector<css_length>                   m_column_widths;
        // Per-column minimum widths from <col>/<colgroup> elements. The column min-content width is
        // the greater of its cell-derived minimum and this value (CSS Tables 3, outer min-content).
        std::vector<pixel_t> m_column_min_widths;
        // True when the matching m_column_widths entry comes from a <col> element
        // rather than a <colgroup>. Fixed layout gives <col> widths priority.
        std::vector<bool> m_column_widths_from_col;
        // True when the corresponding column has visibility: collapse (CSS 2.1 17.5.5).
        std::vector<bool> m_collapsed_columns;
        // The first row of the row group that the next begin_row() call belongs to
        int m_row_group_start = 0;

      public:
        void clear();
        void begin_row(const std::shared_ptr<render_item>& row);
        void add_cell(const std::shared_ptr<render_item>& el);
        bool is_rowspanned(int r, int c);
        void finish(table_layout layout = table_layout_auto);
        // Widths specified on <col>/<colgroup> elements, one entry per column starting from the first one.
        // A <colgroup> width is inherited by its child columns that have no width of their own.
        void set_column_widths(std::vector<css_length> widths, std::vector<bool> from_col = {},
                               std::vector<bool> collapsed = {})
        {
            m_column_widths          = std::move(widths);
            m_column_widths_from_col = std::move(from_col);
            m_collapsed_columns      = std::move(collapsed);
        }

        // Minimum widths specified on <col>/<colgroup> elements, one entry per column.
        void set_column_min_widths(std::vector<pixel_t> widths)
        {
            m_column_min_widths = std::move(widths);
        }

        // CSS 2.1 17.5.5: a collapsed column takes no width and the contents of its cells are clipped.
        bool column_collapsed(int c) const
        {
            return c >= 0 && c < static_cast<int>(m_collapsed_columns.size()) && m_collapsed_columns[c];
        }

        table_cell*   cell(int t_col, int t_row);
        table_column& column(int c)
        {
            return m_columns[c];
        }
        table_row& row(int r)
        {
            return m_rows[r];
        }
        std::vector<std::shared_ptr<render_item>>& captions()
        {
            return m_captions;
        }

        int rows_count() const
        {
            return m_rows_count;
        }
        int cols_count() const
        {
            return m_cols_count;
        }

        void top_captions_height(pixel_t height)
        {
            m_top_captions_height = height;
        }
        pixel_t top_captions_height() const
        {
            return m_top_captions_height;
        }
        void bottom_captions_height(pixel_t height)
        {
            m_bottom_captions_height = height;
        }
        pixel_t bottom_captions_height() const
        {
            return m_bottom_captions_height;
        }
        const borders& collapsed_borders(int col, int row) const
        {
            return m_collapsed_borders[row * m_cols_count + col];
        }
        pixel_t collapsed_top() const
        {
            return m_collapsed_top;
        }
        pixel_t collapsed_bottom() const
        {
            return m_collapsed_bottom;
        }
        pixel_t collapsed_left() const
        {
            return m_collapsed_left;
        }
        pixel_t collapsed_right() const
        {
            return m_collapsed_right;
        }

        void    distribute_max_width(pixel_t width, int start, int end);
        void    distribute_min_width(pixel_t width, int start, int end);
        void    distribute_width(pixel_t width, int start, int end);
        void    distribute_width(pixel_t width, int start, int end, table_column_accessor* acc);
        pixel_t calc_table_width(std::optional<pixel_t> block_width, bool is_auto, table_layout layout,
                                 pixel_t& min_table_width, pixel_t& max_table_width);
        pixel_t calc_fixed_table_width(pixel_t table_width, pixel_t& min_table_width, pixel_t& max_table_width);
        void calc_horizontal_positions(const margins& table_borders, border_collapse bc, pixel_t bdr_space_x, bool rtl);
        void calc_vertical_positions(const margins& table_borders, border_collapse bc, pixel_t bdr_space_y);
        void calc_collapsed_borders(const borders& table_borders, const std::vector<borders>& column_borders,
                                    const std::vector<borders>& column_group_borders, bool rtl);
        void calc_rows_height(pixel_t blockHeight, pixel_t borderSpacingY);
    };
} // namespace litehtml

#endif // LITEHTML_TABLE_H
