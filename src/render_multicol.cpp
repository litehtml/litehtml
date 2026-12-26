#include "render_multicol.h"

#include "html_tag.h"
#include "types.h"
#include <algorithm>
#include <cmath>

namespace
{
    using namespace litehtml;

    pixel_t cloned_edge(const fragment_atom& atom, const render_item* root, bool start)
    {
        pixel_t edge = 0_px;
        auto    item = atom.owner->shared_from_this();
        if(!item->fragments_into_lines())
        {
            item = item->parent();
        }
        for(; item && item.get() != root; item = item->parent())
        {
            if(item->css().get_box_decoration_break() == box_decoration_break_clone)
            {
                edge +=
                    start ? item->padding_top() + item->border_top() : item->padding_bottom() + item->border_bottom();
            }
        }
        return edge;
    }

    // Fills the columns with the atoms, starting a new column when an atom doesn't fit. An atom that
    // doesn't fit an empty column is placed anyway and overflows it, since it cannot be broken.
    class column_filler
    {
        int                m_columns     = 1;
        bool               m_empty       = true;
        pixel_t            m_used        = 0_px;
        pixel_t            m_prev_bottom = 0_px;
        const render_item* m_root;

      public:
        explicit column_filler(const render_item* root) :
            m_root(root)
        {
        }

        // Returns the top of the atom in the column it is placed in.
        pixel_t place(const fragment_atom& atom, pixel_t column_height)
        {
            const pixel_t gap = std::max(0_px, atom.top - m_prev_bottom);
            pixel_t       top = m_used + gap;
            if(!m_empty && top + (atom.bottom - atom.top) + cloned_edge(atom, m_root, false) > column_height)
            {
                ++m_columns;
                top = cloned_edge(atom, m_root, true);
            }
            m_used        = top + (atom.bottom - atom.top);
            m_empty       = false;
            m_prev_bottom = atom.bottom;
            return top;
        }

        int columns() const
        {
            return m_columns;
        }
    };

    // How many columns the atoms need when every column is `height` tall.
    int count_columns(const std::vector<fragment_atom>& atoms, pixel_t height, const render_item* root)
    {
        column_filler filler(root);
        for(const auto& atom : atoms)
        {
            filler.place(atom, height);
        }
        return filler.columns();
    }

    pixel_t tallest_atom(const std::vector<fragment_atom>& atoms)
    {
        pixel_t ret = 0_px;
        for(const auto& atom : atoms)
        {
            ret = std::max(ret, atom.bottom - atom.top);
        }
        return ret;
    }

    constexpr int max_used_column_count = 1000;
} // namespace

litehtml::pixel_t litehtml::render_item_multicol::column_left(int column) const
{
    const int slot = css().get_direction() == css_direction_rtl ? m_column_count - 1 - column : column;
    return slot * (m_column_width + m_column_gap);
}

int litehtml::render_item_multicol::column_of_shift(pixel_t dx) const
{
    const pixel_t step = m_column_width + m_column_gap;
    if(step <= 0_px)
    {
        return 0;
    }
    const int slot = static_cast<int>(std::lround(static_cast<double>(dx.value() / step.value())));
    return css().get_direction() == css_direction_rtl ? m_column_count - 1 - slot : slot;
}

void litehtml::render_item_multicol::calc_used_columns(const containing_block_context& self_size)
{
    m_column_count = 1;
    m_column_width = self_size.render_width;
    m_column_gap   = 0_px;

    const pixel_t content_width = self_size.render_width;
    const int     count         = css().get_column_count();
    const auto&   column_width  = css().get_column_width();
    if(count <= 0 && column_width.is_predefined())
    {
        return; // not a multi-column container
    }

    pixel_t gap = css().get_column_gap().is_predefined() ? css().get_font_size()
                                                         : css().get_column_gap().calc_percent(content_width);
    gap         = std::max(0_px, gap);

    // The used values of column-count and column-width.
    // https://drafts.csswg.org/css-multicol-1/#pseudo-algorithm
    const pixel_t specified  = column_width.is_predefined() ? 0_px : pixel_t(column_width.val());
    const pixel_t floor_size = std::max(1_px, specified);
    const int     fitting =
        std::max(1, static_cast<int>(std::floor(static_cast<float>((content_width + gap) / (floor_size + gap)))));

    // When both are specified the count is the maximum number of columns.
    int n = count > 0 && !column_width.is_predefined() ? std::min(count, fitting) : (count > 0 ? count : fitting);
    // A very large count only creates degenerate columns; keep the geometry sane.
    n = std::max(1, std::min(n, max_used_column_count));

    m_column_count = n;
    m_column_gap   = gap;
    m_column_width = std::max(1_px, (content_width + gap) / n - gap);
}

litehtml::pixel_t litehtml::render_item_multicol::calc_column_height(const std::vector<fragment_atom>& atoms,
                                                                     pixel_t definite_height) const
{
    const pixel_t content_bottom = atoms.back().bottom;

    // column-fill only has an effect when the block size is definite. Otherwise the content is
    // balanced so that it fits into the used number of columns.
    if(definite_height > 0_px && css().get_column_fill() == column_fill_auto)
    {
        return definite_height;
    }

    // The shortest column must be able to hold the tallest unbreakable atom.
    pixel_t lo =
        std::max(pixel_t(std::ceil(content_bottom.value() / static_cast<float>(m_column_count))), tallest_atom(atoms));
    lo         = std::max(lo, 1_px);
    pixel_t hi = std::max(content_bottom, lo);

    while(lo < hi)
    {
        const pixel_t mid = pixel_t(std::floor((lo.value() + hi.value()) / 2.0f));
        if(count_columns(atoms, mid, this) <= m_column_count)
        {
            hi = mid;
        } else
        {
            lo = mid + 1_px;
        }
    }

    if(definite_height > 0_px)
    {
        lo = std::min(lo, definite_height);
    }
    return lo;
}

int litehtml::render_item_multicol::distribute_atoms(const std::vector<fragment_atom>& atoms, pixel_t column_height,
                                                     pixel_t top, fragment_shifts& shifts) const
{
    column_filler filler(this);
    for(const auto& atom : atoms)
    {
        const pixel_t new_top = filler.place(atom, column_height);
        auto&         list    = shifts[atom.owner];
        if(list.size() <= atom.index)
        {
            list.resize(atom.index + 1);
        }
        list[atom.index].dx = column_left(filler.columns() - 1);
        list[atom.index].dy = top + new_top - atom.top;
    }
    return filler.columns();
}

void litehtml::render_item_multicol::build_fragment_boxes(render_item& item, const fragment_shifts& shifts, pixel_t x,
                                                          pixel_t y, pixel_t top, pixel_t column_height) const
{
    // The box may have been split by a previous layout of the same document.
    item.clear_fragment_boxes();

    fragment_shift first;
    fragment_shift last;
    if(!item.first_fragment_shift(shifts, first))
    {
        return;
    }
    item.last_fragment_shift(shifts, last);

    const int     first_col = column_of_shift(first.dx);
    const int     last_col  = column_of_shift(last.dx);

    const pixel_t border_left   = item.border_left() + item.padding_left();
    const pixel_t border_top    = item.border_top() + item.padding_top();
    const pixel_t border_right  = item.border_right() + item.padding_right();
    const pixel_t border_bottom = item.border_bottom() + item.padding_bottom();

    // The content box origin after the atoms have moved.
    const pixel_t new_x = x + first.dx;
    const pixel_t new_y = y + first.dy;

    if(last_col > first_col)
    {
        const bool clone           = item.css().get_box_decoration_break() == box_decoration_break_clone;
        pixel_t    ancestor_top    = 0_px;
        pixel_t    ancestor_bottom = 0_px;
        for(auto parent = item.parent(); parent && parent.get() != this; parent = parent->parent())
        {
            if(parent->css().get_box_decoration_break() == box_decoration_break_clone)
            {
                ancestor_top    += parent->padding_top() + parent->border_top();
                ancestor_bottom += parent->padding_bottom() + parent->border_bottom();
            }
        }
        std::vector<fragment_atom> item_atoms;
        if(clone)
        {
            item.fragment_atoms(x, y, item_atoms);
        }
        position::vector boxes;
        for(int col = first_col; col <= last_col; ++col)
        {
            const pixel_t box_top    = col == first_col ? new_y - border_top : top + ancestor_top;
            pixel_t       box_bottom = col == last_col ? y + item.pos().height + last.dy + border_bottom
                                                       : top + column_height - ancestor_bottom;
            if(clone)
            {
                for(const auto& atom : item_atoms)
                {
                    const auto found = shifts.find(atom.owner);
                    if(found != shifts.end() && atom.index < found->second.size())
                    {
                        const auto& shift = found->second[atom.index];
                        if(column_of_shift(shift.dx) == col)
                        {
                            box_bottom = std::max(box_bottom, atom.bottom + shift.dy + cloned_edge(atom, &item, false) +
                                                                  border_bottom);
                        }
                    }
                }
            }
            position box(column_left(col) + x - border_left - new_x, box_top - new_y,
                         item.pos().width + border_left + border_right, box_bottom - box_top);
            box.round();
            boxes.push_back(box);
        }
        item.set_fragment_boxes(std::move(boxes));
    }

    // Lines of an inline formatting context are the atoms themselves; only block level boxes have
    // fragmented descendants.
    if(item.fragments_into_lines())
    {
        return;
    }
    for(const auto& child : item.children())
    {
        if(child->is_fragment_flow_box())
        {
            build_fragment_boxes(*child, shifts, x + child->pos().x, y + child->pos().y, top, column_height);
        }
    }
}

litehtml::pixel_t litehtml::render_item_multicol::layout_columns(bool                            second_pass,
                                                                 const containing_block_context& self_size,
                                                                 formatting_context* fmt_ctx, pixel_t top,
                                                                 bool balanced)
{
    containing_block_context strip_size = self_size.new_width(m_column_width);
    // The column height is decided here, so the content is laid out with an unbounded height.
    strip_size.height        = {0_px, containing_block_context::cbc_value_type_auto};
    strip_size.quirks_height = strip_size.height;
    m_pos.height             = 0_px;
    render_item_block_context::_render_content(0_px, 0_px, second_pass, strip_size, fmt_ctx);

    std::vector<fragment_atom> atoms;
    for(const auto& el : m_children)
    {
        if(el->is_fragment_flow_box())
        {
            el->fragment_atoms(el->pos().x, el->pos().y, atoms);
        }
    }

    if(atoms.empty())
    {
        m_pos.width  = self_size.render_width;
        m_pos.height = top;
        return top;
    }

    // The measuring pass asks for the natural height, so it must not constrain the columns.
    pixel_t definite_height = -1_px;
    if(!balanced && self_size.height.type != containing_block_context::cbc_value_type_auto &&
       (self_size.size_mode & containing_block_context::size_mode_measure_height) == 0)
    {
        // Each column group fills the height left in the container by the groups before it.
        definite_height = std::max(0_px, self_size.height.value - box_sizing_height() - top);
    }

    pixel_t column_height = calc_column_height(atoms, definite_height);
    column_height         = std::max(column_height, 0_px);

    fragment_shifts shifts;
    const int       columns = distribute_atoms(atoms, column_height, top, shifts);

    // Balanced columns grow to hold unbreakable content that doesn't fit the balanced height.
    if(definite_height <= 0_px || css().get_column_fill() != column_fill_auto)
    {
        for(const auto& atom : atoms)
        {
            const pixel_t bottom = shifts[atom.owner][atom.index].dy + atom.bottom + cloned_edge(atom, this, false);
            column_height        = std::max(column_height, bottom - top);
        }
    }
    column_height = std::max(column_height, 0_px);

    for(const auto& el : m_children)
    {
        if(el->is_fragment_flow_box())
        {
            build_fragment_boxes(*el, shifts, el->pos().x, el->pos().y, top, column_height);
        }
    }

    const fragment_shift no_shift;
    for(const auto& el : m_children)
    {
        el->apply_fragment_shifts(shifts, no_shift);
    }

    // A box split across columns is only as tall as the column it starts in, so the document size
    // and the box bounds don't include the content that continues in the next columns.
    const pixel_t column_bottom = top + column_height;
    for(const auto& el : m_children)
    {
        if(el->is_fragment_flow_box())
        {
            el->clip_to_first_column(shifts, el->pos().x, el->pos().y, column_bottom);
        }
    }

    // Column rules are drawn in the middle of every gap between two columns that have content and,
    // like the gaps, are as long as the column boxes.
    if(columns > 1)
    {
        const css_border& rule    = css().get_column_rule();
        const pixel_t     rule_w  = std::max(0_px, pixel_t(rule.width.val()));
        const bool        visible = rule_w > 0_px && rule.style > border_style_hidden && rule.color.alpha != 0;
        const pixel_t     rule_height =
            definite_height > 0_px ? std::max(column_height, definite_height - top) : column_height;
        if(visible)
        {
            for(int col = 1; col < columns; ++col)
            {
                const pixel_t center =
                    std::min(column_left(col - 1), column_left(col)) + m_column_width + m_column_gap / 2;
                m_rule_boxes.emplace_back(center - rule_w / 2, top, rule_w, rule_height);
            }
        }
    }

    m_pos.width  = self_size.render_width;
    m_pos.height = top + column_height;
    return m_pos.height;
}

litehtml::pixel_t litehtml::render_item_multicol::layout_spanner(bool                            second_pass,
                                                                 const containing_block_context& self_size,
                                                                 formatting_context* fmt_ctx, pixel_t top)
{
    // The spanning element is laid out with the full content width and its natural height.
    containing_block_context spanner_size = self_size;
    spanner_size.height                   = {0_px, containing_block_context::cbc_value_type_auto};
    spanner_size.quirks_height            = spanner_size.height;
    m_pos.height                          = 0_px;
    render_item_block_context::_render_content(0_px, 0_px, second_pass, spanner_size, fmt_ctx);

    // Move the spanner below the columns of the previous group.
    for(const auto& el : m_children)
    {
        el->pos().y += top;
    }

    m_pos.width  = self_size.render_width;
    m_pos.height = top + m_pos.height;
    return m_pos.height;
}

void litehtml::render_item_multicol::calc_intrinsic_size()
{
    render_item_block_context::calc_intrinsic_size();

    const int column_count = css().get_column_count();
    if(column_count <= 1)
    {
        return;
    }

    const pixel_t offset_width = content_offset_width();
    const auto    all_min      = m_intrinsic_min_size;
    const auto    all_max      = m_intrinsic_max_size;

    // Spanners cross every column, so isolate the column content to repeat its contribution.
    std::vector<std::shared_ptr<render_item>> column_children;
    column_children.reserve(m_children.size());
    bool has_spanner = false;
    for(const auto& child : m_children)
    {
        const auto& child_css  = child->css();
        const bool  is_spanner = child_css.get_column_span() == column_span_all &&
                                child_css.get_display() != display_none && child_css.get_float() == float_none &&
                                !is_one_of(child_css.get_position(), element_position_absolute,
                                           element_position_fixed);
        if(is_spanner)
        {
            has_spanner = true;
        } else
        {
            column_children.push_back(child);
        }
    }

    pixel_t column_min = all_min.width - offset_width;
    pixel_t column_max = all_max.width - offset_width;
    if(has_spanner)
    {
        auto all_children = std::move(m_children);
        m_children        = std::move(column_children);
        m_intrinsic_min_size  = {};
        m_intrinsic_max_size  = {};
        render_item_block_context::calc_intrinsic_size();
        column_min = m_intrinsic_min_size.width - offset_width;
        column_max = m_intrinsic_max_size.width - offset_width;
        m_children = std::move(all_children);
        m_intrinsic_min_size = all_min;
        m_intrinsic_max_size = all_max;
    }
    column_min = std::max(0_px, column_min);
    column_max = std::max(column_min, column_max);

    const pixel_t gap = std::max(0_px, css().get_column_gap().is_predefined()
                                           ? css().get_font_size()
                                           : css().get_column_gap().calc_percent(0_px));
    const pixel_t gaps        = gap * (column_count - 1);
    pixel_t       columns_min = column_min * column_count + gaps;
    pixel_t       columns_max = column_max * column_count + gaps;
    if(!css().get_column_width().is_predefined())
    {
        // The used column width is clamped to a minimum of 1px during style computation.
        const pixel_t column_width = std::max(1_px, pixel_t(css().get_column_width().val()));
        columns_max                = std::max(column_max, column_width) * column_count + gaps;
        columns_min                = column_min;
    }

    m_intrinsic_min_size.width =
        std::max(all_min.width - offset_width, columns_min) + offset_width;
    m_intrinsic_max_size.width =
        std::max(all_max.width - offset_width, columns_max) + offset_width;
    if(m_intrinsic_min_size.width > m_intrinsic_max_size.width)
    {
        m_intrinsic_min_size.width = m_intrinsic_max_size.width;
    }
}

litehtml::pixel_t litehtml::render_item_multicol::_render_content(pixel_t x, pixel_t y, bool second_pass,
                                                                  const containing_block_context& self_size,
                                                                  formatting_context*             fmt_ctx)
{
    m_rule_boxes.clear();
    calc_used_columns(self_size);

    if(m_column_count <= 1)
    {
        return render_item_block_context::_render_content(x, y, second_pass, self_size, fmt_ctx);
    }

    // Split the children into the content that flows in columns and the column-span: all elements
    // that split the container into several column groups.
    struct group
    {
        bool                                      spanning = false;
        std::vector<std::shared_ptr<render_item>> children;
    };
    std::vector<group>                        groups;
    std::vector<std::shared_ptr<render_item>> all_children;
    groups.reserve(4);
    all_children.swap(m_children);
    for(auto& child : all_children)
    {
        const auto& child_css = child->css();
        const bool  spanning  = child_css.get_column_span() == column_span_all &&
                                child_css.get_display() != display_none && child_css.get_float() == float_none &&
                                !is_one_of(child_css.get_position(), element_position_absolute, element_position_fixed);
        if(spanning)
        {
            group span_group;
            span_group.spanning = true;
            span_group.children.reserve(1);
            span_group.children.push_back(std::move(child));
            groups.push_back(std::move(span_group));
        } else
        {
            if(groups.empty() || groups.back().spanning)
            {
                groups.emplace_back();
            }
            groups.back().children.push_back(std::move(child));
        }
    }

    pixel_t top = 0_px;
    for(size_t i = 0; i < groups.size(); i++)
    {
        auto& grp = groups[i];
        m_children.swap(grp.children);
        if(grp.spanning)
        {
            top = layout_spanner(second_pass, self_size, fmt_ctx, top);
        } else
        {
            // The content before a spanning element is always balanced.
            const bool balanced = i + 1 < groups.size() && groups[i + 1].spanning;
            top                 = layout_columns(second_pass, self_size, fmt_ctx, top, balanced);
        }
        m_children.swap(grp.children);
    }

    m_children.clear();
    m_children.reserve(all_children.size());
    for(auto& grp : groups)
    {
        for(auto& child : grp.children)
        {
            m_children.push_back(std::move(child));
        }
    }

    m_pos.width  = self_size.render_width;
    m_pos.height = top;
    return m_pos.width;
}
