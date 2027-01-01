#ifndef LITEHTML_RENDER_ITEM_H
#define LITEHTML_RENDER_ITEM_H

#include <memory>
#include <unordered_map>
#include <optional>
#include <tuple>
#include "html.h"
#include "pixel_type.h"
#include "types.h"
#include "line_box.h"
#include "table.h"
#include "formatting_context.h"
#include "element.h"
#include "scroll_view.h"

namespace litehtml
{
    class element;
    class clipping;

    using split_inlines_result =
        std::tuple<std::shared_ptr<render_item>, std::shared_ptr<render_item>, std::shared_ptr<render_item>>;

    // One indivisible piece of content for multi-column layout: a line box or a box that cannot be
    // broken. Coordinates are in the coordinate space of the multi-column container's content box.
    struct fragment_atom
    {
        pixel_t      top    = 0_px;
        pixel_t      bottom = 0_px;
        render_item* owner  = nullptr;
        size_t       index  = 0; // index of the atom in the owner's content
    };

    struct fragment_shift
    {
        pixel_t dx = 0_px;
        pixel_t dy = 0_px;
    };

    // The shift of every atom, keyed by the item that owns it.
    using fragment_shifts = std::unordered_map<const render_item*, std::vector<fragment_shift>>;

    struct grid_inherited_axis
    {
        std::vector<pixel_t> sizes;
        grid_track_list      names;
        pixel_t              gap = 0_px;
    };

    class render_item : public std::enable_shared_from_this<render_item>
    {
        friend class document;

      public:
        // Mid-word wrapped fragments created during inline layout for overflow-wrap / word-break.
        // Kept off the DOM so re-rendering at another width restores the unbroken text cleanly.
        struct wrapped_text_fragment
        {
            std::shared_ptr<render_item> item;
            size_t                       offset = 0;
            size_t                       length = 0;
        };

      protected:
        std::shared_ptr<element>                  m_element;
        std::weak_ptr<render_item>                m_parent;
        std::vector<std::shared_ptr<render_item>> m_children;
        std::vector<std::shared_ptr<render_item>> m_stacking_contexts;
        std::vector<int>                          m_stacking_z_order;
        std::weak_ptr<render_item>                m_stacking_context;
        // Rebuilt with stacking membership; includes fixed descendants outside this box's bounds.
        bool                         m_has_stacked_descendants = false;
        std::shared_ptr<scroll_view> m_scroll_view;

        // Border boxes the box is painted in when it is split across columns.
        position::vector m_fragment_boxes;

        margins m_margins;
        // Effective top/bottom margins, including margins that collapsed into this box from its
        // children. Keep both extremes so an outer box can merge them without losing sign information.
        collapsed_margin m_top_margin_collapse;
        collapsed_margin m_bottom_margin_collapse;
        margins m_padding;
        margins m_borders;
        // The borders the box is laid out with; the collapsed ones while the table renders a cell.
        bool                   m_borders_overridden = false;
        std::optional<borders> m_paint_borders;
        position               m_pos;
        // Whether this inline render item owns the inline box's outer horizontal edges. Splitting
        // an inline box around a block child clears the broken edge on each generated piece.
        bool m_inline_start_edge = true;
        bool m_inline_end_edge   = true;
        // Applied only after layout; removed before any subsequent layout pass.
        size m_translation;
        // Arguments of the last render(): the item can be laid out again in place without the
        // parent once its own box is known to be definite.
        containing_block_context   m_cb_context;
        position                   m_render_origin;
        bool                       m_outer_floats = false;
        size                       m_intrinsic_min_size;
        size                       m_intrinsic_max_size;
        pixel_t                    m_intrinsic_content_min_width = 0_px;
        pixel_t                    m_intrinsic_content_max_width = 0_px;
        pixel_t                    m_intrinsic_content_height    = 0_px;
        pixel_t                    m_flow_content_height         = 0_px; // natural in-flow content height of the last block layout
        position                   m_bounds; // bounding box of the element
        bool                       m_skip = false;
        std::optional<std::string> m_ellipsis_text;
        bool                       m_height_dependent             = false;
        uint64_t                   m_height_dependency_generation = 0;

        // Results of recent layouts of a subtree with its own formatting context, valid during one
        // document render. A hit restores the item's own box; when the hit is not the layout the
        // descendants currently hold, the item is marked stale and laid out again by ensure_layout()
        // before anything reads its descendants.
        struct layout_entry
        {
            uint64_t                 generation = 0;
            uint64_t                 last_use   = 0;
            containing_block_context size;
            bool                     second_pass = false;
            position                 pos; // relative to the render() origin
            litehtml::margins        margin_box;
            collapsed_margin         top_margin_collapse;
            collapsed_margin         bottom_margin_collapse;
            litehtml::margins        padding_box;
            litehtml::margins        border_box;
            pixel_t                  result = 0_px;
        };
        static constexpr int layout_entries_count = 2;
        struct layout_cache
        {
            layout_entry entries[layout_entries_count];
            int          current = -1; // entry matching the descendants' layout
            int          used    = -1; // entry the parent got from the last render()
            uint64_t     tick    = 0;
        };
        // Allocated on first use, so items that never take the cached path stay small.
        std::unique_ptr<layout_cache> m_layout_cache;
        bool                          m_layout_stale = false;
        // Set on stale items and their ancestors, so ensure_layout_tree() visits only those branches.
        bool m_stale_subtree = false;

        std::unique_ptr<std::vector<wrapped_text_fragment>> m_text_fragments;
        bool                                                m_is_text_fragment = false;
        // Byte range in display_text() painted by a wrapped text-fragment render item.
        size_t m_text_fragment_offset = 0;
        size_t m_text_fragment_length = 0;
        // Resolved bidi direction of this text run on the line it was placed on; a text fragment carries the
        // direction resolved for its line item, a plain inline-text item the direction of the whole run.
        css_direction m_text_direction = css_direction_ltr;

        void    update_height_dependency(uint64_t generation);
        void    mark_stale_subtree();
        pixel_t execute_render(pixel_t x, pixel_t y, const containing_block_context& containing_block_size,
                               bool second_pass, uint64_t generation, int slot);
        void render_positioned_children(render_item&                        containing_block,
                                        const std::shared_ptr<render_item>& stacking_parent, const position& viewport,
                                        render_type rt);
        // Registers `el` in the stacking tree under `stacking_parent`; returns whether it creates a context.
        bool register_stacking_child(const std::shared_ptr<render_item>& el,
                                     const std::shared_ptr<render_item>& stacking_parent);
        void refresh_stacking_children(const std::shared_ptr<render_item>& stacking_parent);
        void render_positioned_element(const std::shared_ptr<render_item>& el, const position& viewport);
        void reset_translations();
        void apply_translations(render_type rt);
        int  stacking_z_index() const;
        const std::vector<int>& stacking_z_order();
        // CSS Flexbox 5.4.5 / CSS Grid 5.4: flex and grid items paint in order-modified document
        // order. Returns m_children when no reordering is needed; otherwise fills `storage` with
        // in-flow children sorted by `order` in the slots they originally occupied.
        const std::vector<std::shared_ptr<render_item>>& children_in_paint_order(
            std::vector<std::shared_ptr<render_item>>& storage) const;

        // Work done by finalize_layout(); nullptr when calc_document_size() is called directly.
        struct finalize_options
        {
            render_type rt         = render_all;
            bool        transforms = false; // apply the css transforms while walking
            bool        fixed      = false; // register the viewport fixed boxes while walking
        };
        void calc_document_size_impl(litehtml::size& sz, pixel_t x, pixel_t y, bool transformed_ancestor,
                                     pixel_t* min_x, const finalize_options* options);
        void apply_translation();
        containing_block_context calculate_containing_block_context(const containing_block_context& cb_context) const;
        containing_block_context content_box_for_children(const containing_block_context& containing_block_size) const;
        void                     calc_cb_length(const css_length& len, pixel_t percent_base,
                                                containing_block_context::typed_pixel& out_value) const;
        void                     calc_cb_width(const css_length& len, pixel_t percent_base,
                                               containing_block_context::typed_pixel& out_value) const;
        virtual void             calc_intrinsic_size() = 0;
        virtual std::optional<position> positioned_grid_area(const std::shared_ptr<render_item>& /*el*/,
                                                             const position& /*padding_box*/) const
        {
            return std::nullopt;
        }
        // Offset of an alignment subject inside its alignment container for the given free space.
        // `horizontal_axis` selects the inline axis; `container_rtl` and `item_rtl` are the
        // directions of the alignment container and subject.
        static pixel_t  alignment_offset(flex_align_items align, pixel_t free_space, bool horizontal_axis,
                                         bool container_rtl, bool item_rtl);
        virtual pixel_t _render(pixel_t /*x*/, pixel_t /*y*/, const containing_block_context& /*containing_block_size*/,
                                formatting_context* /*fmt_ctx*/, bool /*second_pass = false*/)
        {
            return 0_px;
        }

      public:
        explicit render_item(std::shared_ptr<element> src_el);

        virtual ~render_item() = default;

        virtual bool is_subgrid(bool /*columns*/) const
        {
            return false;
        }
        // Grid renderers invoke the factory synchronously for both axes; other renderers do not build them.
        virtual void set_grid_axes(const std::function<grid_inherited_axis(bool)>& /*make_axis*/) {}
        virtual const std::vector<grid_area>* subgrid_row_areas() const
        {
            return nullptr;
        }
        virtual bool height_affects_margin_collapse() const
        {
            return false;
        }

        pixel_t get_scroll_left() const
        {
            return m_scroll_view ? m_scroll_view->get_left() : 0_px;
        }

        pixel_t get_scroll_top() const
        {
            return m_scroll_view ? m_scroll_view->get_top() : 0_px;
        }

        void scroll_box(position& box) const
        {
            if(m_scroll_view)
            {
                box.x -= m_scroll_view->get_left();
                box.y -= m_scroll_view->get_top();
            }
        }

        const size& get_intrinsic_max_size() const
        {
            return m_intrinsic_max_size;
        }

        const size& get_intrinsic_min_size() const
        {
            return m_intrinsic_min_size;
        }

        pixel_t get_intrinsic_content_height() const
        {
            return m_intrinsic_content_height;
        }

        // Content width the box would use for the given content height through its preferred
        // aspect ratio (replaced elements also use their intrinsic ratio); nullopt when the item
        // has no transferred size.
        virtual std::optional<pixel_t> transferred_content_width(pixel_t content_height) const;

        // Whether making the item's height definite can change its descendants' layout.
        // Computed on demand once per document render, as only flex layout needs it.
        bool height_dependent(uint64_t generation)
        {
            if(m_height_dependency_generation != generation)
            {
                m_height_dependency_generation = generation;
                update_height_dependency(generation);
            }
            return m_height_dependent;
        }

        // Lays out the descendants again if they don't match the item's last render() result.
        void ensure_layout();
        void ensure_layout_tree();

        // Whether the item's border box is fully determined by its containing block, so a layout
        // change inside it cannot move or resize anything outside of it.
        bool has_definite_size() const;

        const containing_block_context& cb_context() const
        {
            return m_cb_context;
        }

        const position& render_origin() const
        {
            return m_render_origin;
        }

        // The formatting context this item was laid out in had floats, so it cannot be laid out
        // again with a fresh context without changing where its content flows.
        bool has_outer_floats() const
        {
            return m_outer_floats;
        }

        // Called before descendants are changed outside of the item's render().
        void invalidate_layout()
        {
            ensure_layout();
            if(m_layout_cache)
            {
                m_layout_cache->current = -1;
            }
        }

        void update_intrinsic_size();
        // Drops the cached intrinsic sizes after a layout step changed the borders a box is laid out
        // with; the intrinsic size of a table cell depends on the collapsed borders of its slot.
        void    invalidate_intrinsic_sizes() const;
        pixel_t resolve_intrinsic_width(const css_length& value, pixel_t available_width) const;

        pixel_t h_scroll(pixel_t dx)
        {
            return m_scroll_view ? m_scroll_view->h_scroll(dx) : 0_px;
        }

        virtual pixel_t v_scroll(pixel_t dy)
        {
            return m_scroll_view ? m_scroll_view->v_scroll(dy) : 0_px;
        }

        bool is_h_scrollable(const pixel_t dx) const
        {
            const auto overflow_x = css().get_overflow_x();
            return m_scroll_view && is_visible() && is_one_of(overflow_x, overflow_auto, overflow_scroll) &&
                   m_scroll_view->is_h_scrollable(dx);
        }

        virtual bool is_v_scrollable(const pixel_t dy) const
        {
            const auto overflow_y = css().get_overflow_y();
            return m_scroll_view && is_visible() && is_one_of(overflow_y, overflow_auto, overflow_scroll) &&
                   m_scroll_view->is_v_scrollable(dy);
        }

        // A box whose own contents take part in the normal flow of its parent.
        bool in_flow() const
        {
            const auto& style = css();
            return style.get_display() != litehtml::display_none && style.get_float() == litehtml::float_none &&
                   !litehtml::is_one_of(style.get_position(), litehtml::element_position_absolute,
                                        litehtml::element_position_fixed);
        }

        // Whether the axis has a scroll range for an overlay scrollbar to represent.
        virtual bool can_scroll_vertically() const
        {
            return m_scroll_view && is_visible() && is_one_of(css().get_overflow_y(), overflow_auto, overflow_scroll) &&
                   m_scroll_view->get_max_v_scroll() > 0_px;
        }
        bool can_scroll_horizontally() const
        {
            return m_scroll_view && is_visible() && is_one_of(css().get_overflow_x(), overflow_auto, overflow_scroll) &&
                   m_scroll_view->get_max_h_scroll() > m_scroll_view->get_min_h_scroll();
        }

        pixel_t get_max_v_scroll() const
        {
            return m_scroll_view ? m_scroll_view->get_max_v_scroll() : 0_px;
        }
        pixel_t get_max_h_scroll() const
        {
            return m_scroll_view ? m_scroll_view->get_max_h_scroll() : 0_px;
        }
        pixel_t get_min_h_scroll() const
        {
            return m_scroll_view ? m_scroll_view->get_min_h_scroll() : 0_px;
        }

        // Computes the overlay scrollbar rectangles of one axis in the coordinate space of the
        // parent's drawing origin: `strip` is the bar area along an edge of the padding box (the
        // right edge for vertical bars, the left edge of RTL boxes; the bottom edge for horizontal
        // bars) and `thumb` the draggable thumb inside it. Returns false when the axis cannot
        // scroll or the bar would be empty.
        bool get_scrollbar_rect(bool vertical, pixel_t width, position& strip, position& thumb) const;

        std::vector<std::shared_ptr<render_item>>& children()
        {
            return m_children;
        }

        const std::vector<std::shared_ptr<render_item>>& children() const
        {
            return m_children;
        }

        // Access to the m_pos
        position& pos()
        {
            return m_pos;
        }

        bool has_transform() const;
        bool has_paint_transform() const;
        bool compute_paint_transform(pixel_t x, pixel_t y, transform_matrix& out) const;
        bool is_viewport_fixed() const;

        // Calculates the position of the element in the document
        // This position is relative to the x and y arguments
        // Scroll shifts are applied to the position
        position calc_placement(int x = 0, int y = 0) const
        {
            position pos  = m_pos;
            pos.x        += pixel_t(x) - get_scroll_left();
            pos.y        += pixel_t(y) - get_scroll_top();
            return pos;
        }

        bool skip() const
        {
            return m_skip;
        }

        void skip(bool val)
        {
            m_skip = val;
        }

        const std::optional<std::string>& ellipsis_text() const
        {
            return m_ellipsis_text;
        }
        void set_ellipsis_text(std::string text)
        {
            m_ellipsis_text = std::move(text);
        }
        void clear_ellipsis_text()
        {
            m_ellipsis_text.reset();
        }

        // Element right (including margins, padding, and borders)
        pixel_t right() const
        {
            return left() + width();
        }

        // Element right (excluding margins, but including padding and borders)
        pixel_t content_right() const
        {
            return content_left() + content_width();
        }

        // Element left (including margins, padding, and borders)
        pixel_t left() const
        {
            return m_pos.left() - m_margins.left - m_padding.left - m_borders.left;
        }

        // Element left (excluding margins, but including padding and borders)
        pixel_t content_left() const
        {
            return m_pos.left() - m_padding.left - m_borders.left;
        }

        // Element top (including margins, padding, and borders)
        pixel_t top() const
        {
            return m_pos.top() - m_margins.top - m_padding.top - m_borders.top;
        }

        // Element top (excluding margins, but including padding and borders)
        pixel_t content_top() const
        {
            return m_pos.top() - m_padding.top - m_borders.top;
        }

        // Element bottom (including margins, padding, and borders)
        pixel_t bottom() const
        {
            return top() + height();
        }

        // Element bottom (excluding margins, but including padding and borders)
        pixel_t content_bottom() const
        {
            return content_top() + content_height();
        }

        // Element height (including margins, padding, and borders)
        pixel_t height() const
        {
            return m_pos.height + m_margins.height() + m_padding.height() + m_borders.height();
        }

        // Element height (excluding margins, but including padding and borders)
        pixel_t content_height() const
        {
            return m_pos.height + m_padding.height() + m_borders.height();
        }

        // Element width (including margins, padding, and borders)
        pixel_t width() const
        {
            return m_pos.width + m_margins.width() + m_padding.width() + m_borders.width();
        }

        // Element width (excluding margins, but including padding and borders)
        pixel_t content_width() const
        {
            return m_pos.width + m_padding.width() + m_borders.width();
        }

        pixel_t padding_top() const
        {
            return m_padding.top;
        }

        pixel_t padding_bottom() const
        {
            return m_padding.bottom;
        }

        pixel_t padding_left() const
        {
            return m_padding.left;
        }

        pixel_t padding_right() const
        {
            return m_padding.right;
        }

        pixel_t border_top() const
        {
            return m_borders.top;
        }

        pixel_t border_bottom() const
        {
            return m_borders.bottom;
        }

        pixel_t border_left() const
        {
            return m_borders.left;
        }

        pixel_t border_right() const
        {
            return m_borders.right;
        }

        pixel_t margin_top() const
        {
            return m_margins.top;
        }

        pixel_t margin_bottom() const
        {
            return m_margins.bottom;
        }

        const collapsed_margin& top_margin_collapse() const
        {
            return m_top_margin_collapse;
        }

        const collapsed_margin& bottom_margin_collapse() const
        {
            return m_bottom_margin_collapse;
        }

        void set_top_margin_collapse(const collapsed_margin& value)
        {
            m_top_margin_collapse = value;
            m_margins.top         = value.value();
        }

        void set_bottom_margin_collapse(const collapsed_margin& value)
        {
            m_bottom_margin_collapse = value;
            m_margins.bottom         = value.value();
        }

        void reset_margin_collapse()
        {
            m_top_margin_collapse = {};
            m_bottom_margin_collapse = {};
            m_top_margin_collapse.add(m_margins.top);
            m_bottom_margin_collapse.add(m_margins.bottom);
        }

        // A collapsed-through box's margins must not contribute a phantom margin box to scroll
        // bounds after its parent has consumed them for placement.
        void clear_collapsed_through_margins()
        {
            m_margins.top            = 0_px;
            m_margins.bottom         = 0_px;
            m_top_margin_collapse    = {};
            m_bottom_margin_collapse = {};
        }

        void clear_bottom_margin_collapse()
        {
            m_margins.bottom         = 0_px;
            m_bottom_margin_collapse = {};
        }

        pixel_t margin_left() const
        {
            return m_margins.left;
        }

        pixel_t margin_right() const
        {
            return m_margins.right;
        }

        std::shared_ptr<render_item> parent() const
        {
            return m_parent.lock();
        }

        margins& get_margins()
        {
            return m_margins;
        }

        margins& get_paddings()
        {
            return m_padding;
        }

        const margins& get_paddings() const
        {
            return m_padding;
        }

        void set_paddings(const margins& val)
        {
            m_padding = val;
        }

        margins& get_borders()
        {
            return m_borders;
        }

        const margins& get_borders() const
        {
            return m_borders;
        }

        // Lays the box out with the collapsed borders of a table cell (CSS 2.1 17.6.2).
        void override_borders(const margins& val)
        {
            m_borders            = val;
            m_borders_overridden = true;
        }

        bool borders_overridden() const
        {
            return m_borders_overridden;
        }

        // Restores the borders the box is laid out with once the cell is laid out.
        void clear_borders_override(const margins& own_borders)
        {
            m_borders            = own_borders;
            m_borders_overridden = false;
        }

        // The widths of the borders painted around the box: the collapsed ones for a table cell,
        // its own otherwise.
        margins paint_border_widths() const
        {
            if(!m_paint_borders)
            {
                return m_borders;
            }
            margins ret;
            ret.left   = m_paint_borders->left.width;
            ret.right  = m_paint_borders->right.width;
            ret.top    = m_paint_borders->top.width;
            ret.bottom = m_paint_borders->bottom.width;
            return ret;
        }

        // The element's borders with the used widths (in pixels) and the computed style and color.
        borders get_styled_borders() const;

        // The element's borders as its style specifies them, even when the box is laid out with other
        // (collapsed) borders, as a table cell and a table in the collapsing border model are.
        borders css_styled_borders() const;

        // The collapsed borders the table resolved for this item, painted instead of the element's own ones.
        const std::optional<borders>& paint_borders() const
        {
            return m_paint_borders;
        }

        void set_paint_borders(const borders& val)
        {
            m_paint_borders = val;
        }

        void reset_paint_borders()
        {
            m_paint_borders.reset();
        }

        // True when this item paints the collapsed borders of its grid itself.
        virtual bool paints_collapsed_borders() const
        {
            return false;
        }

        // CSS 2.1 17.6.2: in the collapsing border model a table does not have padding (but does have
        // margins), so the box is laid out and painted without it.
        virtual bool ignores_padding() const
        {
            return false;
        }

        // The box a table part (column group, column, row group or row) paints its background in;
        // its paint boxes (for_inline_boxes) are the cells the background is drawn over (CSS 2.1
        // 17.5.1: the area difference does not affect background image positioning).
        virtual bool background_origin_box(position& /*box*/) const
        {
            return false;
        }

        // Border box for an outline when the element's box is not represented by pos(). Table rows
        // and row groups use their cell-area box; other boxes use the normal layout box.
        virtual bool outline_border_box(position& /*box*/) const
        {
            return false;
        }

        // Height of the caption boxes inside a table wrapper box (CSS 2.1 17.4). Flex and grid layout
        // treat a table element as its wrapper box, which adds the captions to the table box size.
        virtual pixel_t captions_height() const
        {
            return 0_px;
        }

        /**
         * Top offset to the element content. Includes paddings, margins and borders.
         */
        pixel_t content_offset_top() const
        {
            return m_margins.top + m_padding.top + m_borders.top;
        }

        /**
         * Bottom offset to the element content. Includes paddings, margins and borders.
         */
        pixel_t content_offset_bottom() const
        {
            return m_margins.bottom + m_padding.bottom + m_borders.bottom;
        }

        /**
         * Left offset to the element content. Includes paddings, margins and borders.
         */
        pixel_t content_offset_left() const
        {
            return m_margins.left + m_padding.left + m_borders.left;
        }

        /**
         * Right offset to the element content. Includes paddings, margins and borders.
         */
        pixel_t content_offset_right() const
        {
            return m_margins.right + m_padding.right + m_borders.right;
        }

        /**
         * Sum of left and right offsets to the element content. Includes paddings, margins and borders.
         */
        pixel_t content_offset_width() const
        {
            return content_offset_left() + content_offset_right();
        }

        /**
         * Sum of top and bottom offsets to the element content. Includes paddings, margins and borders.
         */
        pixel_t content_offset_height() const
        {
            return content_offset_top() + content_offset_bottom();
        }

        pixel_t render_offset_left() const
        {
            if(css().get_box_sizing() == box_sizing_content_box)
            {
                return m_margins.left + m_borders.left + m_padding.left;
            }
            return m_margins.left;
        }

        pixel_t render_offset_right() const
        {
            if(css().get_box_sizing() == box_sizing_content_box)
            {
                return m_margins.right + m_borders.right + m_padding.right;
            }
            return m_margins.right;
        }

        pixel_t render_offset_width() const
        {
            return render_offset_left() + render_offset_right();
        }

        pixel_t render_offset_top() const
        {
            if(css().get_box_sizing() == box_sizing_content_box)
            {
                return m_margins.top + m_borders.top + m_padding.top;
            }
            return m_margins.top;
        }

        pixel_t render_offset_bottom() const
        {
            if(css().get_box_sizing() == box_sizing_content_box)
            {
                return m_margins.bottom + m_borders.bottom + m_padding.bottom;
            }
            return m_margins.bottom;
        }

        pixel_t render_offset_height() const
        {
            return render_offset_top() + render_offset_bottom();
        }

        pixel_t box_sizing_left() const
        {
            if(css().get_box_sizing() == box_sizing_border_box)
            {
                return m_padding.left + m_borders.left;
            }
            return 0_px;
        }

        pixel_t box_sizing_right() const
        {
            if(css().get_box_sizing() == box_sizing_border_box)
            {
                return m_padding.right + m_borders.right;
            }
            return 0_px;
        }

        pixel_t box_sizing_width() const
        {
            return box_sizing_left() + box_sizing_right();
        }

        pixel_t box_sizing_top() const
        {
            if(css().get_box_sizing() == box_sizing_border_box)
            {
                return m_padding.top + m_borders.top;
            }
            return 0_px;
        }

        pixel_t box_sizing_bottom() const
        {
            if(css().get_box_sizing() == box_sizing_border_box)
            {
                return m_padding.bottom + m_borders.bottom;
            }
            return 0_px;
        }

        pixel_t box_sizing_height() const
        {
            return box_sizing_top() + box_sizing_bottom();
        }

        void parent(const std::shared_ptr<render_item>& par)
        {
            m_parent = par;
        }

        const std::shared_ptr<element>& src_el() const
        {
            return m_element;
        }

        const css_properties& css() const
        {
            return m_element->css();
        }

        void add_child(const std::shared_ptr<render_item>& ri)
        {
            m_children.push_back(ri);
            ri->parent(shared_from_this());
        }

        bool is_root() const
        {
            return m_parent.expired();
        }

        // CSS 2.1 8.3.1: the margins of a box that establishes a block formatting context do not
        // collapse with its in-flow children. For a table cell that also means the margins of its
        // content stay inside the cell, since internal table elements do not have margins (CSS 2.1 17.5).
        bool collapse_top_margin() const
        {
            return !src_el()->is_block_formatting_context() && m_borders.top == 0_px && m_padding.top == 0_px &&
                   m_element->in_normal_flow() && m_element->css().get_float() == float_none && !is_flex_item() &&
                   !is_grid_item() && !is_root();
        }

        bool collapse_bottom_margin() const
        {
            return !src_el()->is_block_formatting_context() && m_borders.bottom == 0_px && m_padding.bottom == 0_px &&
                   m_element->in_normal_flow() && m_element->css().get_float() == float_none && !is_flex_item() &&
                   !is_grid_item() && !is_root();
        }

        bool is_visible() const
        {
            return !m_skip && src_el()->css().get_display() != display_none &&
                   src_el()->css().get_visibility() == visibility_visible;
        }

        // pointer-events: none removes the box itself from hit testing; its descendants are still traversed.
        bool is_hit_target() const
        {
            return is_visible() && src_el()->css().get_pointer_events() != pointer_events_none;
        }

        bool is_flex_item() const
        {
            auto par = parent();
            return par && (par->css().get_display() == display_inline_flex || par->css().get_display() == display_flex);
        }

        bool is_grid_item() const
        {
            auto par = parent();
            return par && is_one_of(par->css().get_display(), display_grid, display_inline_grid);
        }

        bool has_inline_start_edge() const
        {
            return m_inline_start_edge;
        }
        bool has_inline_end_edge() const
        {
            return m_inline_end_edge;
        }
        void set_inline_fragment_edges(bool start_edge, bool end_edge)
        {
            m_inline_start_edge = start_edge;
            m_inline_end_edge   = end_edge;
        }

        pixel_t render(pixel_t x, pixel_t y, const containing_block_context& containing_block_size,
                       formatting_context* fmt_ctx, bool second_pass = false);
        void    apply_relative_shift(const containing_block_context& containing_block_size);
        void    apply_relative_shift(const position& shift);
        // How far position: relative moves this element (0, 0 when it isn't relatively positioned)
        position relative_shift(const containing_block_context& containing_block_size) const;
        // Translation inherited from inline ancestors that were broken around this block box.
        position split_inline_ancestor_relative_shift(const containing_block_context& containing_block_size) const;
        void     calc_outlines(pixel_t parent_width);
        pixel_t calc_auto_margins(pixel_t parent_width, bool containing_block_rtl = false); // returns left margin delta

        virtual std::shared_ptr<render_item> init();
        /**
         * Align the content of a box inside the box (table cells).
         * @param baseline_shift when not negative, the distance the content has to be moved down to
         *                       put its first baseline on the baseline of the row the box belongs to
         *                       (table cells with 'vertical-align: baseline', CSS 2.1 17.5.3).
         *                       When negative the value of 'vertical-align' is used instead.
         */
        virtual void apply_vertical_align(vertical_align, pixel_t = -1_px) {}
        // The first in-flow line box or table row, without a synthesized fallback baseline.
        virtual std::optional<pixel_t> get_first_in_flow_baseline();
        /**
         * Get first baseline position. The default is the bottom margin edge (CSS 2.1 10.8.1),
         * which is the baseline of a replaced element or an inline-block without in-flow line boxes.
         * @returns offset of the first baseline from element top
         */
        virtual pixel_t get_first_baseline()
        {
            return height();
        }
        /**
         * Get the last baseline position. The default is the bottom margin edge (CSS 2.1 10.8.1),
         * which is the baseline of a replaced element or an inline-block without in-flow line boxes.
         * @returns offset of the last baseline from element top
         */
        virtual pixel_t get_last_baseline()
        {
            return height();
        }
        // The last baseline used by a last-baseline alignment group can differ from an
        // atomic inline box's baseline.
        virtual pixel_t get_last_baseline_for_alignment()
        {
            return get_last_baseline();
        }
        /**
         * Whether the box or one of its in-flow descendants has a line box. An inline block without
         * in-flow line boxes uses its bottom margin edge as the baseline (CSS 2.1 10.8.1).
         */
        virtual bool has_in_flow_line_boxes() const
        {
            return false;
        }

        virtual std::shared_ptr<render_item> clone() = 0;

        // ---- Multi-column fragmentation -------------------------------------------------------
        virtual bool fragments_into_lines() const
        {
            return false;
        }
        // https://drafts.csswg.org/css-multicol-1/
        // Whether the box contributes to the block flow that a multi-column container fills its
        // columns with. Out-of-flow boxes don't take space in the flow.
        bool is_fragment_flow_box() const
        {
            return css().get_display() != display_none && css().get_float() == float_none &&
                   css().get_position() != element_position_absolute && css().get_position() != element_position_fixed;
        }
        /**
         * @brief Appends the content break atoms of this box to `atoms`.
         * @param x,y the position of this box's content box in the multi-column container's space
         * The default implementation treats the box as a single unbreakable atom.
         */
        virtual void fragment_atoms(pixel_t x, pixel_t y, std::vector<fragment_atom>& atoms) const;
        // Appends the atom of a box that cannot be broken, using `y` as its content box origin.
        void push_self_fragment_atom(pixel_t y, std::vector<fragment_atom>& atoms) const;
        /**
         * @brief The shift of the first atom in this box's subtree, false when it has none.
         */
        virtual bool first_fragment_shift(const fragment_shifts& shifts, fragment_shift& shift) const;
        /**
         * @brief The shift of the last atom in this box's subtree, false when it has none.
         */
        virtual bool last_fragment_shift(const fragment_shifts& shifts, fragment_shift& shift) const;
        /**
         * @brief Moves this box and its content to the columns the atoms were distributed into.
         * @param parent_shift the shift applied to the parent's content origin
         */
        virtual void apply_fragment_shifts(const fragment_shifts& shifts, const fragment_shift& parent_shift);
        /**
         * @brief Cuts the used height of a box that is split across columns at the fragmentainer.
         * @param x,y the position of this box's content box in the multi-column container's space,
         *            after the shifts were applied
         * @param column_bottom the bottom of the column box in the same space
         * A fragmented box is only as tall as the column it starts in, so the document size and the
         * box bounds don't include the content that continues in the following columns.
         */
        virtual void clip_to_first_column(const fragment_shifts& shifts, pixel_t x, pixel_t y, pixel_t column_bottom);
        // The border boxes this box is painted in when it is split across columns. Empty when the
        // box is not fragmented.
        const position::vector& fragment_boxes() const
        {
            return m_fragment_boxes;
        }
        void set_fragment_boxes(position::vector boxes)
        {
            m_fragment_boxes = std::move(boxes);
        }
        void clear_fragment_boxes()
        {
            m_fragment_boxes.clear();
        }
        // The column rules of a multi-column container: the left border box of every rule,
        // relative to pos(). nullptr when the box has no rules.
        virtual const position::vector* column_rule_boxes() const
        {
            return nullptr;
        }

        split_inlines_result split_inlines();
        // Lay out positioned descendants and rebuild stacking membership in every render mode.
        void render_positioned(render_type rt = render_all);
        // Rebuild stacking membership and descendant flags from the current computed styles without layout.
        void refresh_stacking_contexts();
        // returns element offset related to the containing block
        std::tuple<pixel_t, pixel_t> element_static_offset(const std::shared_ptr<litehtml::render_item>& el);

        // Whether this element establishes a stacking context. See
        // https://drafts.csswg.org/css-position-4/#stacking-contexts
        bool creates_stacking_context() const;
        // Whether this element is a stacked child of a stacking context.
        bool is_stacked_member() const
        {
            return !m_stacking_context.expired();
        }
        // Calculate the bounding box of the element, including its children.
        void calc_bounds();

        void clear_text_fragments()
        {
            if(m_text_fragments)
            {
                m_text_fragments->clear();
            }
        }
        void add_text_fragment(std::shared_ptr<render_item> item, size_t offset, size_t length)
        {
            if(!m_text_fragments)
            {
                m_text_fragments = std::make_unique<std::vector<wrapped_text_fragment>>();
            }
            m_text_fragments->push_back({std::move(item), offset, length});
        }
        const std::vector<wrapped_text_fragment>* text_fragments() const
        {
            return m_text_fragments.get();
        }
        bool is_text_fragment() const
        {
            return m_is_text_fragment;
        }
        size_t text_fragment_offset() const
        {
            return m_text_fragment_offset;
        }
        size_t text_fragment_length() const
        {
            return m_text_fragment_length;
        }
        void set_text_fragment_range(size_t offset, size_t length)
        {
            m_text_fragment_offset = offset;
            m_text_fragment_length = length;
        }
        void set_is_text_fragment(bool v)
        {
            m_is_text_fragment = v;
        }
        css_direction text_direction() const
        {
            return m_text_direction;
        }
        void set_text_direction(css_direction direction)
        {
            m_text_direction = direction;
        }
        void calc_document_size(litehtml::size& sz, pixel_t x = 0_px, pixel_t y = 0_px,
                                bool transformed_ancestor = false, pixel_t* min_x = nullptr);
        // Applies the css transforms, registers the viewport fixed boxes and computes the bounds and
        // the document size in a single traversal of the tree.
        void finalize_layout(litehtml::size& sz, render_type rt = render_all);

        /**
         * @brief Call func for all inline boxes
         * @param process function to call for boxes. "first "argument is true for the first box, "last" argument is
         * true for the last box. Function should return true to continue.
         * @return returns true if supported, else returns false
         */
        virtual bool for_inline_boxes(
            [[maybe_unused]] const std::function<bool(const position& box, bool first, bool last)>& process) const
        {
            return false;
        }

        virtual void set_inline_boxes(position::vector& /*boxes*/) {};
        virtual void add_inline_box(const position& /*box*/) {};
        virtual void clear_inline_boxes() {};
        // Adds an inline box and returns its index, so a line box can move just the boxes it added.
        // The default returns 0 and has no storage; only inline boxes keep inline box records.
        virtual size_t add_inline_box_recorded(const position& box)
        {
            add_inline_box(box);
            return 0;
        }
        virtual position* inline_box_at(size_t /*index*/)
        {
            return nullptr;
        }
        void draw_stacking_context(uint_ptr hdc, pixel_t x, pixel_t y, const position* clip, bool with_positioned,
                                   const clipping* cur_clipping = nullptr, const clipping* abs_clipping = nullptr,
                                   const clipping* fixed_clipping = nullptr);
        virtual void draw_children(uint_ptr hdc, pixel_t x, pixel_t y, const position* clip, draw_flag flag, int zindex,
                                   const render_item* stacking_context = nullptr,
                                   const clipping* cur_clipping = nullptr, const clipping* abs_clipping = nullptr,
                                   const clipping* fixed_clipping = nullptr);
        bool         uses_element_overflow() const
        {
            // The host manages the viewport; the root is not an element scrollport.
            return !is_root() && css().get_display() != display_inline;
        }
        bool clips_overflow_x() const
        {
            return uses_element_overflow() && css().get_overflow_x() != overflow_visible;
        }
        bool clips_overflow_y() const
        {
            return uses_element_overflow() && css().get_overflow_y() != overflow_visible;
        }
        bool uses_overflow_scroll_view() const
        {
            return uses_element_overflow() && !src_el()->is_replaced() &&
                   (is_scrollable_overflow(css().get_overflow_x()) || is_scrollable_overflow(css().get_overflow_y()));
        }
        position overflow_clip_box() const
        {
            auto box  = m_pos;
            box      += m_padding;
            return box;
        }
        bool inside_overflow_clip(const position& box, pixel_t x, pixel_t y) const
        {
            return (!clips_overflow_x() || (x >= box.left() && x < box.right())) &&
                   (!clips_overflow_y() || (y >= box.top() && y < box.bottom()));
        }
        /**
         * @brief Builds the clipping region this box applies to its children (CSS Overflow 3).
         * @param x,y  drawing origin of the box
         * @param cur_clipping the clipping chain of the ancestors
         * @param own_clipping storage for the created region; it must outlive the returned pointer
         * @return the clipping chain to pass to the children
         */
        const clipping* make_children_clipping(pixel_t x, pixel_t y, const clipping* cur_clipping,
                                               clipping& own_clipping) const;
        /**
         * @brief The clipping chain to pass to this box's children for their absolutely positioned
         *        descendants: positioned boxes restart the chain, in-flow boxes inherit it.
         */
        const clipping* children_abs_clipping(const clipping* children_clipping, const clipping* abs_clipping) const;
        virtual pixel_t get_draw_vertical_offset()
        {
            return 0_px;
        }
        virtual pixel_t get_draw_vertical_bottom_offset()
        {
            return 0_px;
        }
        virtual std::shared_ptr<element> get_child_by_point(
            pixel_t x, pixel_t y, pixel_t client_x, pixel_t client_y, pixel_t doc_x, pixel_t doc_y, draw_flag flag,
            int zindex, const std::function<bool(const std::shared_ptr<render_item>&)>& check,
            const render_item* stacking_context = nullptr);
        std::shared_ptr<element> get_element_by_point(
            pixel_t x, pixel_t y, pixel_t client_x, pixel_t client_y, pixel_t doc_x, pixel_t doc_y,
            const std::function<bool(const std::shared_ptr<render_item>&)>& check);
        virtual bool is_point_inside(pixel_t x, pixel_t y) const;
        // Whether the point, given in document coordinates (client_x/client_y are viewport
        // coordinates used inside position:fixed subtrees), is inside every overflow clip that
        // applies to this element. Absolutely positioned elements are not clipped by static
        // ancestors below their containing block and fixed elements are not clipped at all.
        bool         is_point_visible(pixel_t doc_x, pixel_t doc_y, pixel_t client_x, pixel_t client_y) const;
        void         dump(litehtml::dumper& cout);
        position     get_placement() const;
        virtual void y_shift(pixel_t delta);
        /**
         * Returns the boxes of rendering element. All coordinates are absolute
         *
         * @param redraw_box function to be called on every rendering box
         * @param include_outline include the area painted by the outline (redraw invalidation)
         * @return
         */
        void get_rendering_boxes(const std::function<void(const position&)>& redraw_box,
                                 bool                                        include_outline = true) const;
    };

    // Paints an element together with any opacity, mask, blend and transform layer around it.
    void draw_element_layer(const std::shared_ptr<render_item>& el, uint_ptr hdc, pixel_t x, pixel_t y,
                            const position* clip, const clipping* draw_clipping, const clipping* cur_clipping,
                            const clipping* abs_clipping, const clipping* fixed_clipping);
} // namespace litehtml

#endif // LITEHTML_RENDER_ITEM_H
