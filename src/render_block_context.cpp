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
        const auto& style = el.css();
        if(style.get_clear() == litehtml::clear_none)
        {
            return false;
        }
        const auto display = style.get_display();
        if(display != litehtml::display_block && display != litehtml::display_list_item)
        {
            return false;
        }
        return el.padding_top() == 0_px && el.padding_bottom() == 0_px && el.border_top() == 0_px &&
               el.border_bottom() == 0_px && el.content_height() == 0_px && !el.has_in_flow_line_boxes();
    }
} // namespace

litehtml::pixel_t litehtml::render_item_block_context::_render_content(pixel_t /*x*/, pixel_t /*y*/, bool second_pass,
                                                                       const containing_block_context& self_size,
                                                                       formatting_context*             fmt_ctx)
{
    std::shared_ptr<render_item> last_margin_el;

    const auto child_size = content_box_for_children(self_size);

    pixel_t ret_width   = 0_px;
    pixel_t child_top             = 0_px;
    pixel_t last_margin           = 0_px;
    bool    last_margin_clearance = false;
    bool    is_first              = true;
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
                pixel_t top_margin  = m_margins.top;

                el->calc_outlines(self_size.width);

                const pixel_t el_margin_top = el->get_margins().top;
                const bool    collapse_first = is_first && collapse_top_margin();
                // child_top - last_margin is the border bottom edge of the previous in-flow box.
                const pixel_t previous_flow_bottom = child_top - last_margin;
                const pixel_t hypothetical_top =
                    collapse_first ? 0_px
                                   : previous_flow_bottom + collapse_margins(last_margin, el_margin_top);
                const auto    clearance_bottom =
                    fmt_ctx->get_clearance_bottom(el->src_el()->css().get_clear());
                bool clearance_introduced = clearance_bottom && hypothetical_top <= *clearance_bottom;
                pixel_t border_top = clearance_introduced ? *clearance_bottom : hypothetical_top;

                // Collapse the top margin, unless clearance separates it from the preceding margin.
                if(collapse_first && !clearance_introduced)
                {
                    top_margin = collapse_margins(m_margins.top, el_margin_top);
                }
                child_top = border_top - el_margin_top;

                pixel_t rw                = 0_px;
                pixel_t auto_margin_width = child_width;

                // Check if we need to move block to the next line
                if(el->src_el()->is_replaced() || el->src_el()->is_block_formatting_context() ||
                   el->src_el()->css().get_display() == display_table)
                {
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
                        //  Rollback top margin collapse if the block was moved to the new line
                        if(is_first && new_pos.new_line && collapse_top_margin())
                        {
                            top_margin = m_margins.top;
                        }
                    }
                    rw  = el->render(new_pos.left, new_pos.top, child_size.new_width(new_pos.width), fmt_ctx);
                    rw += child_size.render_width.value - new_pos.width;
                } else
                {
                    rw = el->render(child_left, child_top, child_size.new_width(child_width), fmt_ctx);

                    // The child may collapse its top margin with its first child's margin during
                    // layout; reposition it using the resulting margin.
                    const pixel_t actual_margin_top = el->get_margins().top;
                    if(actual_margin_top != el_margin_top)
                    {
                        const pixel_t actual_hypothetical_top =
                            collapse_first
                                ? 0_px
                                : previous_flow_bottom + collapse_margins(last_margin, actual_margin_top);
                        clearance_introduced =
                            clearance_bottom && actual_hypothetical_top <= *clearance_bottom;
                        border_top =
                            clearance_introduced ? *clearance_bottom : actual_hypothetical_top;
                        const pixel_t corrected_top = border_top - actual_margin_top;
                        el->pos().y += corrected_top - child_top;
                        child_top = corrected_top;
                        top_margin =
                            collapse_first && !clearance_introduced
                                ? collapse_margins(m_margins.top, actual_margin_top)
                                : m_margins.top;
                    }
                }

                pixel_t auto_margin =
                    el->calc_auto_margins(auto_margin_width, css().get_direction() == css_direction_rtl);
                if(auto_margin != 0_px)
                {
                    el->pos().x += auto_margin;
                }
                ret_width = std::max(ret_width, rw);

                const pixel_t actual_margin_top    = el->get_margins().top;
                const pixel_t actual_margin_bottom = el->get_margins().bottom;
                const pixel_t actual_border_top    = el->content_top();
                const pixel_t actual_border_bottom = el->content_bottom();
                if(!collapse_first && is_collapsed_through(*el))
                {
                    if(clearance_introduced)
                    {
                        // Clearance sits above the top margin; the collapsed margins still travel
                        // to following siblings, but must not collapse with the parent's bottom margin.
                        const pixel_t cleared_margin =
                            collapse_margins(actual_margin_top, actual_margin_bottom);
                        child_top             = actual_border_top - actual_margin_top + cleared_margin;
                        last_margin           = cleared_margin;
                        last_margin_clearance = true;
                    } else
                    {
                        const pixel_t collapsed_margin = collapse_margins(
                            collapse_margins(last_margin, actual_margin_top), actual_margin_bottom);
                        child_top   = previous_flow_bottom + collapsed_margin;
                        last_margin = collapsed_margin;
                    }
                    last_margin_el = el;
                } else
                {
                    child_top             = actual_border_bottom + actual_margin_bottom;
                    last_margin           = actual_margin_bottom;
                    last_margin_el        = el;
                    last_margin_clearance = false;
                }
                m_margins.top = top_margin;
                is_first      = false;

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
                m_margins.bottom = collapse_margins(m_margins.bottom, last_margin);
                if(last_margin_el)
                {
                    last_margin_el->get_margins().bottom = 0_px;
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
