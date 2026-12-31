#include "render_block_context.h"

#include "document.h"
#include "pixel_type.h"
#include "types.h"
#include <algorithm>

namespace
{
    bool moves_with_cell_content(const litehtml::render_item& el)
    {
        return el.src_el()->css().get_display() != litehtml::display_none &&
               !litehtml::is_one_of(el.src_el()->css().get_position(), litehtml::element_position_absolute,
                                    litehtml::element_position_fixed);
    }

    bool is_collapsed_through(const litehtml::render_item& el)
    {
        using namespace litehtml;
        if(!el.in_flow() || el.src_el()->is_replaced() || el.src_el()->is_block_formatting_context())
        {
            return false;
        }
        const auto display = el.css().get_display();
        if(display != display_block && display != display_list_item)
        {
            return false;
        }
        if(el.padding_top() != 0_px || el.padding_bottom() != 0_px || el.border_top() != 0_px ||
           el.border_bottom() != 0_px || el.content_height() != 0_px || el.has_in_flow_line_boxes())
        {
            return false;
        }
        for(const auto& child : el.children())
        {
            if(child->in_flow() && child->src_el()->is_block_box() && !is_collapsed_through(*child))
            {
                return false;
            }
        }
        return true;
    }
} // namespace

litehtml::pixel_t litehtml::render_item_block_context::_render_content(pixel_t /*x*/, pixel_t /*y*/, bool second_pass,
                                                                       const containing_block_context& self_size,
                                                                       formatting_context*             fmt_ctx)
{
    std::shared_ptr<render_item> last_margin_el;

    const auto child_size = content_box_for_children(self_size);

    pixel_t             ret_width             = 0_px;
    pixel_t             child_top             = 0_px;
    collapsed_margin    pending;
    bool                last_margin_clearance = false;
    bool                leading_collapse      = collapse_top_margin();
    for(const auto& el : m_children)
    {
        // we don't need to process absolute and fixed positioned element on the second pass
        if(second_pass)
        {
            auto el_position = el->src_el()->css().get_position();
            if((el_position == element_position_absolute || el_position == element_position_fixed))
            {
                continue;
            }
        }

        if(el->src_el()->css().get_float() != float_none)
        {
            auto rw   = place_float(el, child_top, child_size, fmt_ctx);
            ret_width = std::max(ret_width, rw);
        } else if(el->src_el()->css().get_display() != display_none)
        {
            if(el->src_el()->css().get_position() == element_position_absolute ||
               el->src_el()->css().get_position() == element_position_fixed)
            {
                el->render(0_px, child_top, child_size, fmt_ctx);
                if(el->src_el()->css().get_position() == element_position_absolute &&
                   css().get_direction() == css_direction_rtl)
                {
                    // The static position of an out-of-flow box in an RTL block is at the right edge.
                    el->pos().x += child_size.render_width.value - el->width();
                }
            } else
            {
                pixel_t child_left  = 0_px;
                pixel_t child_width = child_size.render_width;

                el->calc_outlines(self_size.width);

                const collapsed_margin el_top_before = el->top_margin_collapse();
                const pixel_t          el_margin_top = el_top_before.value();
                const bool             collapse_first = leading_collapse;
                // child_top - pending.value() is the border bottom edge of the previous in-flow box.
                const pixel_t previous_flow_bottom = child_top - pending.value();
                collapsed_margin with_top = pending;
                with_top.add(el_top_before);
                const pixel_t hypothetical_top =
                    collapse_first ? 0_px : previous_flow_bottom + with_top.value();
                const auto    clearance_bottom =
                    fmt_ctx->get_clearance_bottom(el->src_el()->css().get_clear());
                bool clearance_introduced = clearance_bottom && hypothetical_top <= *clearance_bottom;
                pixel_t border_top = clearance_introduced ? *clearance_bottom : hypothetical_top;
                const bool was_leading = collapse_first && !clearance_introduced;
                if(collapse_first && clearance_introduced)
                {
                    // Clearance separates the box from the parent's top margin chain.
                    leading_collapse = false;
                }
                child_top = border_top - el_margin_top;

                pixel_t rw                = 0_px;
                pixel_t auto_margin_width = child_width;
                const auto float_snapshot = fmt_ctx->snapshot_floats();
                bool       bfc_path       = false;
                bool       rollback_top   = false;

                // Check if we need to move block to the next line
                if(el->src_el()->is_replaced() || el->src_el()->is_block_formatting_context() ||
                   el->src_el()->css().get_display() == display_table)
                {
                    bfc_path         = true;
                    pixel_t el_width = el->get_intrinsic_min_size().width;
                    if(!el->css().get_width().is_predefined())
                    {
                        el_width =
                            el->css().get_width().calc_percent(child_size.render_width) + el->render_offset_width();
                    }

                    formatting_context::el_position el_pos;
                    el_pos.el_pos.x        = child_left;
                    el_pos.el_pos.y        = child_top;
                    el_pos.el_pos.width    = el_width;
                    el_pos.el_pos.height   = el->get_intrinsic_min_size().height;
                    el_pos.container_width = child_size.render_width;
                    el_pos.el_margins      = el->get_margins();
                    auto new_pos           = fmt_ctx->place_to_left(el_pos);
                    auto_margin_width      = new_pos.available_width;
                    if(new_pos.found)
                    {
                        child_top   = new_pos.top;
                        el->pos().x = new_pos.left + el->content_offset_left();
                        el->pos().y = child_top + el->content_offset_top();
                        if(was_leading && new_pos.new_line)
                        {
                            rollback_top = true;
                        }
                    }
                    rw  = el->render(new_pos.left, new_pos.top, child_size.new_width(new_pos.width), fmt_ctx);
                    rw += child_size.render_width.value - new_pos.width;
                } else
                {
                    rw = el->render(child_left, child_top, child_size.new_width(child_width), fmt_ctx);
                }

                pixel_t auto_margin =
                    el->calc_auto_margins(auto_margin_width, css().get_direction() == css_direction_rtl);
                if(auto_margin != 0_px)
                {
                    el->pos().x += auto_margin;
                }
                ret_width = std::max(ret_width, rw);

                const collapsed_margin actual_top    = el->top_margin_collapse();
                const collapsed_margin actual_bottom = el->bottom_margin_collapse();
                const bool             collapsed_through = is_collapsed_through(*el);

                if(bfc_path)
                {
                    // A BFC/replaced/table child does not collapse through. Its top margin can still
                    // collapse with the parent's top margin unless it was moved to a new line by floats.
                    if(was_leading && !rollback_top)
                    {
                        m_top_margin_collapse.add(actual_top);
                        m_margins.top = m_top_margin_collapse.value();
                    }
                    leading_collapse      = false;
                    pending               = actual_bottom;
                    child_top             = el->content_bottom() + pending.value();
                    last_margin_el        = el;
                    last_margin_clearance = false;
                } else if(was_leading)
                {
                    // The first in-flow child's top margin collapses with the parent's top margin.
                    // A child that collapses through also contributes its bottom margin to that chain.
                    const pixel_t actual_border_top = el->content_top();
                    if(actual_border_top != 0_px)
                    {
                        const pixel_t delta = 0_px - actual_border_top;
                        el->pos().y += delta;
                        fmt_ctx->shift_floats_since(float_snapshot, delta);
                    }
                    m_top_margin_collapse.add(actual_top);
                    if(collapsed_through)
                    {
                        m_top_margin_collapse.add(actual_bottom);
                        m_margins.top = m_top_margin_collapse.value();
                        pending       = {};
                        child_top     = 0_px;
                        last_margin_el = el;
                        last_margin_clearance = false;
                        el->clear_collapsed_through_margins();
                    } else
                    {
                        m_margins.top = m_top_margin_collapse.value();
                        leading_collapse = false;
                        pending         = actual_bottom;
                        child_top       = el->content_bottom() + pending.value();
                        last_margin_el  = el;
                        last_margin_clearance = false;
                    }
                } else
                {
                    if(collapsed_through)
                    {
                        collapsed_margin with_actual = pending;
                        with_actual.add(actual_top);
                        const pixel_t hypothetical_actual =
                            previous_flow_bottom + with_actual.value();
                        const bool ct_clearance =
                            clearance_bottom && hypothetical_actual <= *clearance_bottom;
                        collapsed_margin combined = with_actual;
                        combined.add(actual_bottom);
                        pixel_t desired_border_top;
                        if(ct_clearance)
                        {
                            desired_border_top = *clearance_bottom;
                            collapsed_margin cleared = actual_top;
                            cleared.add(actual_bottom);
                            pending               = cleared;
                            child_top             = desired_border_top - actual_top.value() + cleared.value();
                            last_margin_clearance = true;
                        } else
                        {
                            desired_border_top = hypothetical_actual;
                            pending            = combined;
                            child_top          = previous_flow_bottom + combined.value();
                        }
                        const pixel_t actual_border_top = el->content_top();
                        if(actual_border_top != desired_border_top)
                        {
                            const pixel_t delta = desired_border_top - actual_border_top;
                            el->pos().y += delta;
                            fmt_ctx->shift_floats_since(float_snapshot, delta);
                        }
                        last_margin_el = el;
                        leading_collapse = false;
                        el->clear_collapsed_through_margins();
                    } else
                    {
                        collapsed_margin with_actual = pending;
                        with_actual.add(actual_top);
                        const pixel_t hypothetical_actual =
                            previous_flow_bottom + with_actual.value();
                        const bool clear_actual =
                            clearance_bottom && hypothetical_actual <= *clearance_bottom;
                        const pixel_t desired_border_top =
                            clear_actual ? *clearance_bottom : hypothetical_actual;
                        const pixel_t actual_border_top = el->content_top();
                        if(actual_border_top != desired_border_top)
                        {
                            const pixel_t delta = desired_border_top - actual_border_top;
                            el->pos().y += delta;
                            fmt_ctx->shift_floats_since(float_snapshot, delta);
                        }
                        pending               = actual_bottom;
                        child_top             = el->content_bottom() + pending.value();
                        last_margin_el        = el;
                        last_margin_clearance = false;
                        leading_collapse      = false;
                    }
                }

                position relative_shift = el->relative_shift(child_size);
                if(el->src_el()->in_normal_flow())
                {
                    const position inline_shift = el->split_inline_ancestor_relative_shift(child_size);
                    relative_shift.x           += inline_shift.x;
                    relative_shift.y           += inline_shift.y;
                }
                if(relative_shift.x != 0_px || relative_shift.y != 0_px)
                {
                    el->apply_relative_shift(relative_shift);
                }
            }
        }
    }

    m_pos.width = self_size.render_width;
    const pixel_t last_margin = pending.value();
    const bool collapse_last_margin = collapse_bottom_margin() && !last_margin_clearance;
    m_flow_content_height           = child_top;
    if(collapse_last_margin)
    {
        m_flow_content_height -= last_margin;
    }
    if(self_size.height.type != containing_block_context::cbc_value_type_auto && self_size.height.value > 0_px &&
       (self_size.size_mode & containing_block_context::size_mode_measure_height) == 0)
    {
        m_pos.height = self_size.height;
    } else
    {
        m_pos.height = child_top;
        if(collapse_last_margin)
        {
            m_pos.height -= last_margin;
            // A definite-height parent needs the natural height without collapsing its final margins.
            if((self_size.size_mode & containing_block_context::size_mode_measure_height) == 0 ||
               self_size.height.type == containing_block_context::cbc_value_type_auto)
            {
                m_bottom_margin_collapse.add(pending);
                m_margins.bottom = m_bottom_margin_collapse.value();
                if(last_margin_el)
                {
                    last_margin_el->clear_bottom_margin_collapse();
                }
            }
        }
    }

    return ret_width;
}

litehtml::pixel_t litehtml::render_item_block_context::get_first_baseline()
{
    ensure_layout();
    if(css().get_display() == display_inline_block &&
       (css().get_overflow_x() != overflow_visible || css().get_overflow_y() != overflow_visible))
    {
        return height();
    }
    for(const auto& item : m_children)
    {
        if(item->in_flow() && item->has_in_flow_line_boxes())
        {
            return content_offset_top() + item->top() + item->get_first_baseline();
        }
    }
    return height();
}

litehtml::pixel_t litehtml::render_item_block_context::get_last_baseline()
{
    ensure_layout();
    if(css().get_display() == display_inline_block &&
       (css().get_overflow_x() != overflow_visible || css().get_overflow_y() != overflow_visible))
    {
        return height();
    }
    for(auto item = m_children.rbegin(); item != m_children.rend(); ++item)
    {
        if((*item)->in_flow() && (*item)->has_in_flow_line_boxes())
        {
            return content_offset_top() + (*item)->top() + (*item)->get_last_baseline();
        }
    }
    return height();
}

bool litehtml::render_item_block_context::has_in_flow_line_boxes() const
{
    return std::any_of(m_children.begin(), m_children.end(), [](const std::shared_ptr<render_item>& item) {
        return item->in_flow() && item->has_in_flow_line_boxes();
    });
}

void litehtml::render_item_block_context::calc_intrinsic_size()
{
    pixel_t float_width_min = 0_px;
    pixel_t float_width_max = 0_px;
    bool    has_float       = false;
    for(const auto& el : m_children)
    {
        // Skip absolute and fixed positioned elements, they don't affect the intrinsic size of the block formatting
        // context
        if(is_one_of(el->css().get_position(), element_position_absolute, element_position_fixed))
        {
            continue;
        }

        if(el->css().get_float() == float_left || (el->css().get_float() == float_right && has_float))
        {
            // Floats wrap when the available width is too narrow, so a run of floats needs only
            // its widest float for the min-content width. A float with 'clear' starts a new band.
            float_width_min = std::max(float_width_min, el->get_intrinsic_min_size().width);
            if(has_float && el->src_el()->css().get_clear() != clear_none)
            {
                m_intrinsic_max_size.width = std::max(m_intrinsic_max_size.width, float_width_max);
                float_width_max            = 0_px;
            }
            float_width_max += el->get_intrinsic_max_size().width;
            has_float        = true;
            continue;
        }

        if(has_float && (el->src_el()->is_replaced() || el->src_el()->is_block_formatting_context() ||
                         el->src_el()->css().get_display() == display_table))
        {
            // CSS 2.1 9.5: a table or a block-level replaced element that doesn't fit next to the floats is
            // cleared below them, so it only adds its own width to the minimum width. The max-content width
            // keeps it next to the floats.
            if(el->src_el()->is_replaced() || el->src_el()->css().get_display() == display_table)
            {
                float_width_min = std::max(float_width_min, el->get_intrinsic_min_size().width);
            } else
            {
                float_width_min += el->get_intrinsic_min_size().width;
            }
            float_width_max += el->get_intrinsic_max_size().width;
            if(has_float)
            {
                m_intrinsic_min_size.width = std::max(m_intrinsic_min_size.width, float_width_min);
                m_intrinsic_max_size.width = std::max(m_intrinsic_max_size.width, float_width_max);
                float_width_min            = 0_px;
                float_width_max            = 0_px;
                has_float                  = false;
            }
        } else
        {
            if(has_float)
            {
                m_intrinsic_min_size.width = std::max(m_intrinsic_min_size.width, float_width_min);
                m_intrinsic_max_size.width = std::max(m_intrinsic_max_size.width, float_width_max);
                float_width_min            = 0_px;
                float_width_max            = 0_px;
                has_float                  = false;
            }

            m_intrinsic_min_size.width   = std::max(m_intrinsic_min_size.width, el->get_intrinsic_min_size().width);
            m_intrinsic_min_size.height += el->get_intrinsic_min_size().height;
            m_intrinsic_max_size.width   = std::max(m_intrinsic_max_size.width, el->get_intrinsic_max_size().width);
            m_intrinsic_max_size.height += el->get_intrinsic_max_size().height;
        }
    }
    if(has_float)
    {
        m_intrinsic_min_size.width = std::max(m_intrinsic_min_size.width, float_width_min);
        m_intrinsic_max_size.width = std::max(m_intrinsic_max_size.width, float_width_max);
    }
    m_intrinsic_min_size.width  += content_offset_width();
    m_intrinsic_max_size.width  += content_offset_width();
    m_intrinsic_min_size.height += content_offset_height();
    m_intrinsic_max_size.height += content_offset_height();
}

void litehtml::render_item_block_context::apply_vertical_align(vertical_align va, pixel_t baseline_shift)
{
    pixel_t add = 0_px;

    if(baseline_shift >= 0_px)
    {
        // Move the content so that its first baseline lands on the baseline of the row the cell
        // belongs to (CSS 2.1 17.5.3).
        add = baseline_shift;
    } else
    {
        if(va != va_middle && va != va_bottom)
        {
            return;
        }

        // The children may already be shifted by an earlier call: the table can be rendered
        // again while the cell's laid out children are kept (layout cache), with another cell
        // height. Their current top is where the content starts now (0 when not shifted); move
        // them from there to where this cell height puts them, which may be up.
        pixel_t content_top    = 0_px;
        pixel_t content_bottom = 0_px;
        bool    has_content    = false;
        for(const auto& el : m_children)
        {
            if(moves_with_cell_content(*el))
            {
                content_top    = has_content ? std::min(content_top, el->top()) : el->top();
                content_bottom = has_content ? std::max(content_bottom, el->bottom()) : el->bottom();
                has_content    = true;
            }
        }
        const pixel_t content_height = content_bottom - content_top;
        // Nothing measurable: children restored from the layout cache can report an empty box
        // here; shifting them by half the cell height would leave them there
        if(!has_content || content_height <= 0_px)
        {
            return;
        }

        pixel_t target = 0_px;
        if(m_pos.height > content_height)
        {
            target = m_pos.height - content_height;
            if(va == va_middle)
            {
                target = target / 2;
            }
        }
        add = target - content_top;
    }

    if(add == 0_px)
    {
        return;
    }

    for(const auto& el : m_children)
    {
        if(moves_with_cell_content(*el))
        {
            el->pos().y += add;
        }
    }
}

void litehtml::render_item_block_context::fragment_atoms(pixel_t x, pixel_t y, std::vector<fragment_atom>& atoms) const
{
    const size_t count = atoms.size();
    for(const auto& el : m_children)
    {
        if(!el->is_fragment_flow_box())
        {
            continue;
        }
        el->fragment_atoms(x + el->pos().x, y + el->pos().y, atoms);
    }
    if(atoms.size() == count)
    {
        // Without in-flow content the box itself is the unbreakable atom.
        push_self_fragment_atom(y, atoms);
    }
}

bool litehtml::render_item_block_context::first_fragment_shift(const fragment_shifts& shifts,
                                                               fragment_shift&        shift) const
{
    // A box without in-flow content is an atom of its own.
    if(render_item::first_fragment_shift(shifts, shift))
    {
        return true;
    }
    for(const auto& el : m_children)
    {
        if(el->first_fragment_shift(shifts, shift))
        {
            return true;
        }
    }
    return false;
}

bool litehtml::render_item_block_context::last_fragment_shift(const fragment_shifts& shifts,
                                                              fragment_shift&        shift) const
{
    if(render_item::last_fragment_shift(shifts, shift))
    {
        return true;
    }
    for(auto el = m_children.rbegin(); el != m_children.rend(); ++el)
    {
        if((*el)->last_fragment_shift(shifts, shift))
        {
            return true;
        }
    }
    return false;
}

void litehtml::render_item_block_context::apply_fragment_shifts(const fragment_shifts& shifts,
                                                                const fragment_shift&  parent_shift)
{
    fragment_shift own_shift = parent_shift;
    first_fragment_shift(shifts, own_shift);
    m_pos.x += own_shift.dx - parent_shift.dx;
    m_pos.y += own_shift.dy - parent_shift.dy;
    for(auto& el : m_children)
    {
        el->apply_fragment_shifts(shifts, own_shift);
    }
}

void litehtml::render_item_block_context::clip_to_first_column(const fragment_shifts& shifts, pixel_t x, pixel_t y,
                                                               pixel_t column_bottom)
{
    for(const auto& el : m_children)
    {
        if(el->is_fragment_flow_box())
        {
            el->clip_to_first_column(shifts, x + el->pos().x, y + el->pos().y, column_bottom);
        }
    }
    render_item::clip_to_first_column(shifts, x, y, column_bottom);
}
