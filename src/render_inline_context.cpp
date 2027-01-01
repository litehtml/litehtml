#include "render_inline_context.h"
#include "render_item.h"
#include "css_values.h"
#include "document.h"
#include "document_container.h"
#include "iterators.h"
#include "types.h"
#include <algorithm>
#include <string>
#include <vector>

namespace
{
    // Same traversal as elements_iterator with go_inside_inline and inline_selector, without the indirect calls.
    template <class Callback> void walk_inlines(const std::shared_ptr<litehtml::render_item>& container, Callback& func)
    {
        for(const auto& el : container->children())
        {
            const auto& style   = el->src_el()->css();
            const auto  display = style.get_display();
            if(litehtml::is_one_of(style.get_position(), litehtml::element_position_absolute,
                                   litehtml::element_position_fixed) &&
               display != litehtml::display_none)
            {
                func(el, litehtml::iterator_item_type_out_of_flow);
            } else if(display == litehtml::display_inline && style.get_float() == litehtml::float_none)
            {
                func(el, litehtml::iterator_item_type_start_parent);
                walk_inlines(el, func);
                func(el, litehtml::iterator_item_type_end_parent);
            } else if(display == litehtml::display_inline_text || display == litehtml::display_inline_table ||
                      display == litehtml::display_inline_block || display == litehtml::display_inline_flex ||
                      display == litehtml::display_inline_grid || style.get_float() != litehtml::float_none)
            {
                func(el, litehtml::iterator_item_type_child);
            }
        }
    }

    // Items inside positioned, stacked, or stacking-context inline boxes are painted by the
    // positioned/stacking pass instead of the inline pass. A hidden ancestor does not exclude a
    // descendant: visibility is inherited but a descendant can restore it (CSS 2.1 11.2), and
    // each line-box item gates its own box on visibility.
    bool inline_item_paintable(const std::shared_ptr<litehtml::render_item>& el,
                               const litehtml::render_item*                  context)
    {
        for(auto cur = el; cur && cur.get() != context; cur = cur->parent())
        {
            const auto& style = cur->src_el()->css();
            if(style.get_float() != litehtml::float_none || cur->src_el()->is_positioned() ||
               cur->is_stacked_member() || cur->creates_stacking_context())
            {
                return false;
            }
        }
        return true;
    }
} // namespace

void litehtml::render_item_inline_context::for_each_inline(
    const std::function<void(const std::shared_ptr<render_item>& el, iterator_item_type item_type)>& callback,
    bool const_process) const
{
    for_each_inline_impl(callback, const_process);
}

template <class Callback>
void litehtml::render_item_inline_context::for_each_inline_impl(Callback&& callback, bool const_process) const
{
    white_space ws = src_el()->css().get_white_space();

    bool skip_spaces = false;

    std::shared_ptr<render_item> last_space;

    if(ws == white_space_normal || ws == white_space_nowrap || ws == white_space_pre_line)
    {
        skip_spaces = true;
    }

    // Rendering keeps a leading space: it stops a lone clearing <br> from making the line empty
    bool was_space = const_process;
    bool space_run = false;
    bool space_wraps = false;

    // Whether the last non-space element was a float
    bool after_float = false;

    auto process = [&](const std::shared_ptr<render_item>& el, iterator_item_type item_type) {
        switch(item_type)
        {
        case iterator_item_type_child:
            {
                // skip spaces to make rendering a bit faster
                if(skip_spaces)
                {
                    if(el->src_el()->is_white_space())
                    {
                        const bool el_wraps = allows_soft_wrap(line_wrap_white_space(el));
                        if(was_space)
                        {
                            if(space_run && el_wraps && !space_wraps)
                            {
                                // Keep the wrap opportunity contributed by the collapsed space.
                                space_wraps = true;
                                if(last_space)
                                {
                                    callback(last_space, iterator_item_type_child);
                                    last_space = nullptr;
                                }
                                callback(el, iterator_item_type_child);
                                return;
                            }
                            if(!const_process)
                            {
                                el->skip(true);
                            }
                            return;
                        }
                        last_space  = el;
                        was_space   = true;
                        space_run   = true;
                        space_wraps = el_wraps;
                        return;
                    }
                    // skip all spaces after line break
                    was_space   = el->src_el()->is_break();
                    space_run   = false;
                    space_wraps = false;
                }
                if(last_space && (!el->src_el()->is_float() || !after_float))
                {
                    if(el->src_el()->is_break())
                    {
                        if(!const_process)
                        {
                            last_space->skip(true);
                        }
                    } else
                    {
                        callback(last_space, iterator_item_type_child);
                    }
                    last_space = nullptr;
                }
                after_float = el->src_el()->is_float();
                // place element into rendering flow
                callback(el, item_type);
            }
            break;

        case iterator_item_type_start_parent:
        case iterator_item_type_end_parent:
            {
                if(last_space)
                {
                    callback(last_space, iterator_item_type_child);
                    last_space = nullptr;
                }
                callback(el, item_type);
            }
            break;

        case iterator_item_type_out_of_flow:
            callback(el, item_type);
            break;
        }
    };
    walk_inlines(std::const_pointer_cast<render_item>(shared_from_this()), process);
    if(last_space && !const_process)
    {
        last_space->skip(true);
    }
}

litehtml::pixel_t litehtml::render_item_inline_context::_render_content(pixel_t /*x*/, pixel_t /*y*/, bool second_pass,
                                                                        const containing_block_context& self_size,
                                                                        formatting_context*             fmt_ctx)
{
    // Keep the previous pass's line boxes for their item storage instead of destroying them.
    for(auto& line : m_line_boxes)
    {
        m_line_pool.push_back(std::move(line));
    }
    m_line_boxes.clear();
    m_pending_floats.clear();
    m_max_line_width        = 0;
    m_trailing_clear_bottom = 0_px;

    const auto child_size = content_box_for_children(self_size);

    struct pending_out_of_flow
    {
        std::shared_ptr<render_item> el;
        size_t                       line_index   = 0;
        pixel_t                      inline_width = 0_px;
        bool                         has_line     = false;
    };
    std::vector<pending_out_of_flow> out_of_flow;

    for_each_inline_impl(
        [&](const std::shared_ptr<render_item>& el, iterator_item_type item_type) {
            switch(item_type)
            {
            case iterator_item_type_child:
                {
                    // place element into rendering flow
                    place_inline(line_box_item(el), child_size, fmt_ctx);
                }
                break;

            case iterator_item_type_start_parent:
                {
                    el->clear_inline_boxes();
                    place_inline(el->has_inline_start_edge() ? lbi_start(el) : lbi_continue(el), child_size, fmt_ctx);
                }
                break;

            case iterator_item_type_end_parent:
                {
                    if(el->has_inline_end_edge())
                    {
                        place_inline(lbi_end(el), child_size, fmt_ctx);
                    }
                }
                break;

            case iterator_item_type_out_of_flow:
                if(!second_pass)
                {
                    // Out-of-flow children do not enter line boxes, but need an initial layout to establish
                    // their content size and static position before the positioned pass. The line boxes are
                    // finalized below, before the static position is resolved.
                    if(m_line_boxes.empty())
                    {
                        out_of_flow.push_back({el});
                    } else
                    {
                        out_of_flow.push_back({el, m_line_boxes.size() - 1, m_line_boxes.back().width(), true});
                    }
                }
                break;
            }
        },
        /*const_process=*/false);

    finish_last_box(true, child_size, fmt_ctx);

    if(!out_of_flow.empty())
    {
        const bool rtl = src_el()->css().get_direction() == css_direction_rtl;
        for(const auto& pending : out_of_flow)
        {
            if(!pending.has_line || pending.line_index >= m_line_boxes.size())
            {
                pending.el->render(0_px, 0_px, child_size, fmt_ctx);
                if(rtl)
                {
                    pending.el->pos().x += child_size.render_width.value - pending.el->width();
                }
                continue;
            }

            const line_box& line        = m_line_boxes[pending.line_index];
            const auto      last_text   = line.get_last_text_part();
            const bool      after_break = last_text && last_text->src_el()->is_break();
            pixel_t         flow_x      = 0_px;
            pixel_t         flow_y      = 0_px;

            const bool inline_level = is_one_of(pending.el->src_el()->css().get_display_before_blockification(),
                                                display_inline, display_inline_block, display_inline_table,
                                                display_inline_flex, display_inline_grid, display_inline_text);
            if(!inline_level)
            {
                // A block-level out-of-flow box starts on the next line.
                flow_y = line.bottom();
                pending.el->render(0_px, flow_y, child_size, fmt_ctx);
                if(rtl)
                {
                    flow_x = line.line_right() - pending.el->width();
                    pending.el->render(flow_x, flow_y, child_size, fmt_ctx);
                }
                continue;
            }

            if(after_break)
            {
                // A forced break puts the static position at the start of the next line.
                if(pending.line_index + 1 < m_line_boxes.size())
                {
                    const line_box& next_line = m_line_boxes[pending.line_index + 1];
                    flow_y                    = next_line.top();
                    pending.el->render(0_px, flow_y, child_size, fmt_ctx);
                    if(rtl)
                    {
                        const pixel_t right_edge =
                            next_line.left() + next_line.align_shift() + next_line.width();
                        flow_x = right_edge - pending.el->width();
                    } else
                    {
                        flow_x = next_line.left() + next_line.align_shift();
                    }
                } else
                {
                    flow_y = line.bottom();
                    pending.el->render(0_px, flow_y, child_size, fmt_ctx);
                    flow_x = rtl ? line.line_right() - pending.el->width() : 0_px;
                }
                pending.el->render(flow_x, flow_y, child_size, fmt_ctx);
                continue;
            }

            flow_y = line.top();
            if(rtl)
            {
                pending.el->render(0_px, flow_y, child_size, fmt_ctx);
                const pixel_t right_edge =
                    line.left() + line.align_shift() + line.width() - pending.inline_width;
                flow_x = right_edge - pending.el->width();
                pending.el->render(flow_x, flow_y, child_size, fmt_ctx);
            } else
            {
                flow_x = line.left() + line.align_shift() + pending.inline_width;
                pending.el->render(flow_x, flow_y, child_size, fmt_ctx);
                if(line.align_shift() == 0_px && flow_x + pending.el->width() > line.line_right())
                {
                    // An unaligned hypothetical inline box wraps to the next line.
                    if(pending.line_index + 1 < m_line_boxes.size())
                    {
                        const line_box& next_line = m_line_boxes[pending.line_index + 1];
                        flow_x                    = next_line.left() + next_line.align_shift();
                        flow_y                    = next_line.top();
                    } else
                    {
                        flow_x = 0_px;
                        flow_y = line.bottom();
                    }
                    pending.el->render(flow_x, flow_y, child_size, fmt_ctx);
                }
            }
        }
    }

    m_pos.width = self_size.render_width;
    if(!m_line_boxes.empty())
    {
        if(collapse_top_margin())
        {
            pixel_t old_top = m_margins.top;
            m_top_margin_collapse.add(m_line_boxes.front().top_margin());
            m_margins.top = m_top_margin_collapse.value();
            if(m_margins.top != old_top)
            {
                fmt_ctx->update_floats(m_margins.top - old_top, shared_from_this());
            }
        }
        if(collapse_bottom_margin())
        {
            m_bottom_margin_collapse.add(m_line_boxes.back().bottom_margin());
            m_margins.bottom = m_bottom_margin_collapse.value();
            m_pos.height     = m_line_boxes.back().bottom() - m_line_boxes.back().bottom_margin();
        } else
        {
            m_pos.height = m_line_boxes.back().bottom();
        }
    }

    m_pos.height = std::max(m_pos.height, m_trailing_clear_bottom);
    m_flow_content_height = m_pos.height;
    return m_max_line_width;
}

void litehtml::render_item_inline_context::fix_line_width(element_float flt, const containing_block_context& self_size,
                                                          formatting_context* fmt_ctx)
{
    if(!m_line_boxes.empty())
    {
        auto el_front = m_line_boxes.back().get_first_text_part();

        std::vector<std::shared_ptr<render_item>> els;
        bool                                      was_cleared = false;
        // Only a clearing break is legitimately "already cleared"; inline-level boxes ignore 'clear'.
        if(el_front && el_front->src_el()->is_break() && el_front->src_el()->css().get_clear() != clear_none)
        {
            if(el_front->src_el()->css().get_clear() == clear_both)
            {
                was_cleared = true;
            } else
            {
                if((flt == float_left && el_front->src_el()->css().get_clear() == clear_left) ||
                   (flt == float_right && el_front->src_el()->css().get_clear() == clear_right))
                {
                    was_cleared = true;
                }
            }
        }

        if(!was_cleared)
        {
            auto items = std::move(m_line_boxes.back().items());
            m_line_pool.push_back(std::move(m_line_boxes.back()));
            m_line_boxes.pop_back();

            for(auto& item : items)
            {
                place_inline(std::move(item), self_size, fmt_ctx);
            }
        } else
        {
            pixel_t line_top = 0_px;
            line_top         = m_line_boxes.back().top();

            pixel_t line_left  = 0_px;
            pixel_t line_right = self_size.render_width;
            fmt_ctx->get_line_left_right(line_top, self_size.render_width, line_left, line_right);

            if(m_line_boxes.size() == 1)
            {
                if(src_el()->css().get_list_style_type() != list_style_type_none &&
                   src_el()->css().get_list_style_position() == list_style_position_inside)
                {
                    pixel_t sz_font = src_el()->css().get_font_size();
                    if(src_el()->css().get_direction() == css_direction_rtl)
                    {
                        line_right -= sz_font;
                    } else
                    {
                        line_left += sz_font;
                    }
                }

                if(src_el()->css().get_text_indent().has_percentage() ||
                   pixel_t(src_el()->css().get_text_indent().val()) != 0_px)
                {
                    line_left += src_el()->css().get_text_indent().calc_percent(
                        src_el()->tag() == _button_ ? self_size.render_width : self_size.width);
                }
            }

            auto items = m_line_boxes.back().new_width(line_left, line_right);
            for(auto& item : items)
            {
                place_inline(std::move(item), self_size, fmt_ctx);
            }
        }
    }
}

std::vector<litehtml::line_box_item> litehtml::render_item_inline_context::finish_last_box(
    bool end_of_render, const containing_block_context& self_size, formatting_context* fmt_ctx)
{
    std::vector<line_box_item> ret;

    if(!m_line_boxes.empty())
    {
        ret = m_line_boxes.back().finish(end_of_render, self_size);
        const pixel_t line_bottom = m_line_boxes.back().bottom();
        flush_pending_floats(line_bottom, self_size, fmt_ctx);

        const bool line_is_empty = m_line_boxes.back().is_empty();
        if(line_is_empty && end_of_render)
        {
            // Keep the cleared row bottom even though the empty line box is removed.
            if(m_line_boxes.back().has_only_clearing_break())
            {
                m_trailing_clear_bottom = std::max(m_trailing_clear_bottom, m_line_boxes.back().top());
            }
            // remove the last empty line
            m_line_boxes.pop_back();
        } else
        {
            pixel_t line_width = m_line_boxes.back().min_width();
            if(!line_is_empty)
            {
                line_width = std::max(0_px, line_width + m_line_boxes.back().first_line_indent());
            }
            m_max_line_width = std::max(m_max_line_width, line_width);
        }
    }
    return ret;
}

void litehtml::render_item_inline_context::flush_pending_floats(pixel_t top,
                                                                  const containing_block_context& self_size,
                                                                  formatting_context* fmt_ctx)
{
    if(m_pending_floats.empty())
    {
        return;
    }

    auto pending = std::move(m_pending_floats);
    m_pending_floats.clear();
    for(auto& el : pending)
    {
        const auto rw = place_float(el, top, self_size, fmt_ctx, false);
        m_max_line_width = std::max(m_max_line_width, rw);
    }
}

litehtml::pixel_t litehtml::render_item_inline_context::new_box(const line_box_item&            el,
                                                                const containing_block_context& self_size,
                                                                formatting_context*             fmt_ctx)
{
    auto    items    = finish_last_box(false, self_size, fmt_ctx);
    pixel_t line_top = 0_px;
    const bool is_clearing_break =
        el.get_el()->src_el()->is_break() && el.get_el()->css().get_clear() != clear_none;
    if(!m_line_boxes.empty())
    {
        // Do not leave a placeholder line box behind (or keep its height and narrowed width)
        // when the previous box had only collapsed whitespace or trailing inline-start items.
        // A clearing break keeps the box so a lone clearing <br> still produces a line.
        if(m_line_boxes.back().items().empty() && !is_clearing_break)
        {
            m_line_pool.push_back(std::move(m_line_boxes.back()));
            m_line_boxes.pop_back();
        }
    }
    if(!m_line_boxes.empty())
    {
        line_top = m_line_boxes.back().bottom();
    }
    line_top = fmt_ctx->get_cleared_top(el.get_el(), line_top);
    if(is_clearing_break)
    {
        // A clearing break line is positioned at the cleared row; keep at least one parent
        // line-height from the row top, matching empty clearing-break line boxes in browsers.
        const pixel_t row_top = m_line_boxes.empty() ? 0_px : m_line_boxes.back().top();
        line_top              = std::max(line_top, row_top + css().line_height().computed_value);
    }

    pixel_t first_line_margin = 0_px;
    pixel_t text_indent       = 0_px;
    pixel_t line_width_indent = 0_px;
    if(m_line_boxes.empty())
    {
        if(src_el()->css().get_list_style_type() != list_style_type_none &&
           src_el()->css().get_list_style_position() == list_style_position_inside)
        {
            first_line_margin = src_el()->css().get_font_size();
        }
        if(src_el()->css().get_text_indent().has_percentage() ||
           pixel_t(src_el()->css().get_text_indent().val()) != 0_px)
        {
            text_indent = src_el()->css().get_text_indent().calc_percent(
                src_el()->tag() == _button_ ? self_size.render_width : self_size.width);
            if(!src_el()->css().get_text_indent().has_percentage())
            {
                line_width_indent = text_indent;
            }
        }
    }

    formatting_context::el_position el_pos;
    el_pos.container_width  = self_size.render_width;
    el_pos.el_pos           = el.pos();
    el_pos.el_pos.y         = line_top;
    el_pos.el_pos.x         = 0;
    el_pos.el_pos.width    += text_indent + first_line_margin;
    auto new_pos            = fmt_ctx->place_to_left(el_pos);

    // An inside marker is the first inline box of the first line, so its space is reserved at the
    // inline-start edge: the left edge for LTR and the right edge for RTL.
    const auto    direction  = src_el()->css().get_direction();
    const bool    rtl        = direction == css_direction_rtl;
    const pixel_t line_left  = new_pos.left + text_indent + (rtl ? 0_px : first_line_margin);
    const pixel_t line_right = new_pos.left + new_pos.width - (rtl ? first_line_margin : 0_px);
    const bool    use_ellipsis =
        !rtl && css().get_text_overflow() == text_overflow_ellipsis && css().get_overflow_x() != overflow_visible;
    if(m_line_pool.empty())
    {
        m_line_boxes.emplace_back(new_pos.top, line_left, line_right, css().line_height(), css().get_font_metrics(),
                                  css().get_text_align(), src_el()->get_document()->mode(), direction, use_ellipsis);
    } else
    {
        line_box& line = m_line_pool.back();
        line.reset(new_pos.top, line_left, line_right, css().line_height(), css().get_font_metrics(),
                   css().get_text_align(), src_el()->get_document()->mode(), direction, use_ellipsis);
        m_line_boxes.push_back(std::move(line));
        m_line_pool.pop_back();
    }

    // Add items returned by finish_last_box function into the new line
    m_line_boxes.back().set_first_line_indent(line_width_indent);
    m_line_boxes.back().items().reserve(items.size() + 1);
    for(auto& it : items)
    {
        m_line_boxes.back().add_item(std::move(it));
    }

    return new_pos.top;
}

void litehtml::render_item_inline_context::place_inline(line_box_item item, const containing_block_context& self_size,
                                                        formatting_context* fmt_ctx)
{
    if(item.get_el()->src_el()->css().get_display() == display_none)
    {
        return;
    }

    if(item.get_el()->src_el()->is_float())
    {
        const auto& el = item.get_el();
        pixel_t     line_top = 0_px;
        if(!m_line_boxes.empty())
        {
            line_top = m_line_boxes.back().top();
        }
        const pixel_t adjusted_top   = fmt_ctx->get_cleared_top(el, line_top);
        const pixel_t rendered_width = el->render(0_px, adjusted_top, self_size, fmt_ctx);
        if(!m_line_boxes.empty() &&
           (!m_pending_floats.empty() ||
            (adjusted_top == m_line_boxes.back().top() &&
             !m_line_boxes.back().can_fit_float(el->width()))))
        {
            m_pending_floats.push_back(el);
            return;
        }
        const auto rw          = position_float(el, rendered_width, self_size, fmt_ctx);
        m_max_line_width       = std::max(m_max_line_width, rw);
        return;
    }

    if(item.get_type() == line_box_item::type_text_part)
    {
        if(item.get_el()->src_el()->is_inline_box())
        {
            auto min_rendered_width = item.get_el()->render(0_px, 0_px, self_size, fmt_ctx);
            if(min_rendered_width < item.get_el()->width() &&
               item.get_el()->src_el()->css().get_width().is_auto_or_none())
            {
                // Shrink an auto-width inline box to the width its wrapped content actually uses
                item.get_el()->render(0_px, 0_px, self_size.new_width(min_rendered_width), fmt_ctx);
            }
            // The line box needs the box's used width: width constraints such as min-width can keep the
            // used width above the rendered content width, and the atomic box cannot shrink below it.
            item.set_rendered_min_width(item.get_el()->width());
        } else if(item.get_el()->src_el()->css().get_display() == display_inline_text)
        {
            if(item.get_el()->is_text_fragment())
            {
                item.set_rendered_min_width(item.get_el()->pos().width);
            } else
            {
                item.get_el()->clear_text_fragments();
                litehtml::size sz;
                item.get_el()->src_el()->get_content_size(sz, self_size.render_width);
                item.get_el()->pos() = sz;
                item.set_rendered_min_width(sz.width);

                const white_space   ws         = item.get_el()->src_el()->css().get_white_space();
                const overflow_wrap ow         = item.get_el()->src_el()->css().get_overflow_wrap();
                const word_break    wb         = item.get_el()->src_el()->css().get_word_break();
                const bool          can_wrap   = allows_soft_wrap(ws);
                const bool          break_all  = can_wrap && wb == word_break_break_all;
                const bool          break_word = can_wrap && (ow == overflow_wrap_break_word ||
                                                              ow == overflow_wrap_anywhere ||
                                                              wb == word_break_break_word);

                if((break_all || break_word) && item.get_el()->src_el()->is_text() &&
                   !item.get_el()->src_el()->is_white_space() && !item.get_el()->src_el()->is_break())
                {
                    const std::string* txt  = item.get_el()->src_el()->rendered_text();
                    const uint_ptr     font = item.get_el()->src_el()->css().get_font();
                    const auto         doc  = item.get_el()->src_el()->get_document();
                    if(txt && !txt->empty() && font && doc && doc->container())
                    {
                        std::vector<size_t> cp_offsets;
                        cp_offsets.reserve(txt->size() + 1);
                        for(size_t i = 0; i < txt->size(); ++i)
                        {
                            if((static_cast<unsigned char>((*txt)[i]) & 0xC0) != 0x80)
                            {
                                cp_offsets.push_back(i);
                            }
                        }
                        cp_offsets.push_back(txt->size());
                        const size_t total_cps = cp_offsets.size() - 1;

                        const bool fits_current =
                            !m_line_boxes.empty() && m_line_boxes.back().can_hold(item) &&
                            sz.width <= m_line_boxes.back().available_width();

                        if(total_cps > 1 && !fits_current)
                        {
                            auto measure_slice = [&](size_t start_cp, size_t count) -> pixel_t {
                                const size_t b0 = cp_offsets[start_cp];
                                const size_t b1 = cp_offsets[start_cp + count];
                                const std::string slice = txt->substr(b0, b1 - b0);
                                return doc->container()->text_width(slice.c_str(), font);
                            };

                            auto make_probe = [&](size_t next_cp) -> line_box_item {
                                auto probe = item.get_el()->src_el()->create_render_item(item.get_el()->parent());
                                probe->set_is_text_fragment(true);
                                const pixel_t w = measure_slice(next_cp, 1);
                                probe->pos()    = {0_px, 0_px, w, sz.height};
                                line_box_item lbi(probe);
                                lbi.set_rendered_min_width(w);
                                return lbi;
                            };

                            if(m_line_boxes.empty() || (!break_all && m_line_boxes.back().has_content()))
                            {
                                new_box(make_probe(0), self_size, fmt_ctx);
                            }

                            if(sz.width <= m_line_boxes.back().available_width())
                            {
                                m_line_boxes.back().add_item(std::move(item));
                                return;
                            }

                            size_t cp_idx = 0;
                            while(cp_idx < total_cps)
                            {
                                const pixel_t avail      = m_line_boxes.back().available_width();
                                const bool    line_empty = !m_line_boxes.back().has_content();
                                const size_t  rem_cps    = total_cps - cp_idx;
                                const pixel_t rem_w      = measure_slice(cp_idx, rem_cps);

                                size_t  take    = 0;
                                pixel_t slice_w = 0_px;
                                if(rem_w <= avail)
                                {
                                    take    = rem_cps;
                                    slice_w = rem_w;
                                } else
                                {
                                    size_t lo = line_empty ? 1 : 0;
                                    size_t hi = rem_cps;
                                    while(lo < hi)
                                    {
                                        const size_t  mid = lo + (hi - lo + 1) / 2;
                                        const pixel_t mw  = measure_slice(cp_idx, mid);
                                        if(mw <= avail)
                                        {
                                            lo = mid;
                                        } else
                                        {
                                            hi = mid - 1;
                                        }
                                    }
                                    take = lo;
                                    if(take == 0)
                                    {
                                        new_box(make_probe(cp_idx), self_size, fmt_ctx);
                                        continue;
                                    }
                                    slice_w = measure_slice(cp_idx, take);
                                }

                                const size_t b0   = cp_offsets[cp_idx];
                                const size_t b1   = cp_offsets[cp_idx + take];
                                auto         frag = item.get_el()->src_el()->create_render_item(item.get_el()->parent());
                                frag->set_is_text_fragment(true);
                                frag->set_text_fragment_range(b0, b1 - b0);
                                frag->pos() = {0_px, 0_px, slice_w, sz.height};
                                item.get_el()->add_text_fragment(frag, b0, b1 - b0);
                                line_box_item frag_lbi(frag);
                                frag_lbi.set_rendered_min_width(slice_w);
                                m_line_boxes.back().add_item(std::move(frag_lbi));

                                cp_idx += take;
                                if(cp_idx < total_cps)
                                {
                                    new_box(make_probe(cp_idx), self_size, fmt_ctx);
                                }
                            }

                            if(const auto* frags = item.get_el()->text_fragments(); frags && !frags->empty())
                            {
                                item.get_el()->pos() = frags->front().item->pos();
                            }
                            return;
                        }
                    }
                }
            }
        }
    }

    bool                       add_box = true;
    std::vector<line_box_item> moved_items;

    if(!m_line_boxes.empty())
    {
        auto&      line      = m_line_boxes.back();
        const bool can_hold  = line.can_hold(item);
        const bool can_break = line.can_break_before(item);
        if(can_hold)
        {
            add_box = false;
        } else if(!can_break)
        {
            const auto break_index = line.last_break_opportunity();
            if(break_index && *break_index > 0 && *break_index < line.items().size())
            {
                moved_items = line.take_items_from(*break_index);
            } else
            {
                add_box = false;
            }
        }
    }
    if(add_box)
    {
        new_box(item, self_size, fmt_ctx);
        for(auto& moved : moved_items)
        {
            m_line_boxes.back().add_item(std::move(moved));
        }
    }

    if(!item.get_el()->src_el()->is_inline())
    {
        if(m_line_boxes.size() == 1)
        {
            if(collapse_top_margin())
            {
                pixel_t shift = item.get_el()->margin_top();
                if(shift >= 0_px)
                {
                    m_line_boxes.back().y_shift(-shift);
                }
            }
        } else
        {
            pixel_t shift = 0_px;

            pixel_t prev_margin = m_line_boxes[m_line_boxes.size() - 2].bottom_margin();

            if(prev_margin > item.get_el()->margin_top())
            {
                shift = item.get_el()->margin_top();
            } else
            {
                shift = prev_margin;
            }
            if(shift >= 0_px)
            {
                m_line_boxes.back().y_shift(-shift);
            }
        }
    }

    m_line_boxes.back().add_item(std::move(item));
}

void litehtml::render_item_inline_context::apply_vertical_align(vertical_align va, pixel_t baseline_shift)
{
    if(m_line_boxes.empty())
    {
        return;
    }

    pixel_t add = 0_px;

    if(baseline_shift >= 0_px)
    {
        // Move the content so that its first baseline lands on the baseline of the row the cell
        // belongs to (CSS 2.1 17.5.3).
        add = baseline_shift;
    } else
    {
        // The lines may already be shifted by an earlier call (see
        // render_item_block_context::apply_vertical_align): move them from where they are now
        const pixel_t content_top    = m_line_boxes.front().top();
        const pixel_t content_height = m_line_boxes.back().bottom() - content_top;
        pixel_t       target         = 0_px;

        if(m_pos.height > content_height)
        {
            switch(va)
            {
            case va_middle:
                target = (m_pos.height - content_height) / 2;
                break;
            case va_bottom:
                target = m_pos.height - content_height;
                break;
            default:
                target = 0_px;
                break;
            }
        }
        add = target - content_top;
    }

    if(add != 0_px)
    {
        for(auto& box : m_line_boxes)
        {
            box.y_shift(add);
        }
    }
}

std::optional<litehtml::pixel_t> litehtml::render_item_inline_context::get_first_in_flow_baseline()
{
    ensure_layout();
    if(!m_line_boxes.empty())
    {
        const auto& line = m_line_boxes.front();
        return line.bottom() - line.baseline() + content_offset_top();
    }
    return std::nullopt;
}

litehtml::pixel_t litehtml::render_item_inline_context::get_first_baseline()
{
    if(const auto baseline = get_first_in_flow_baseline())
    {
        return *baseline;
    }
    return src_el()->tag() == _button_ ? content_offset_top() + m_pos.height : height();
}

litehtml::pixel_t litehtml::render_item_inline_context::get_last_baseline()
{
    ensure_layout();
    pixel_t bl;
    if(!m_line_boxes.empty())
    {
        const auto& line = m_line_boxes.back();
        bl               = line.bottom() - line.baseline() + content_offset_top();
    } else
    {
        bl = src_el()->tag() == _button_ ? content_offset_top() + m_pos.height : height();
    }
    return bl;
}

bool litehtml::render_item_inline_context::has_in_flow_line_boxes() const
{
    return !m_line_boxes.empty();
}

void litehtml::render_item_inline_context::calc_intrinsic_size()
{
    pixel_t line_max_width = 0_px;
    pixel_t line_height    = 0_px;
    pixel_t spaces_width   = 0_px;
    // Intrinsic minimum width is the widest run of inline items with no line break opportunity between
    // them, not the widest single item: adjacent text such as a closing quote and the preceding word must
    // stay together.
    pixel_t min_run_width = 0_px;
    pixel_t cloned_width  = 0_px;

    pixel_t first_line_indent = 0_px;
    if(!css().get_text_indent().has_percentage())
    {
        first_line_indent = css().get_text_indent().calc_percent(0_px);
    }

    white_space ws = src_el()->css().get_white_space();

    bool           first_line_started = false;
    bool           at_line_start      = true;
    bool           spaces_have_wrap   = false;

    auto start_first_line = [&]() {
        if(first_line_started)
        {
            return;
        }
        first_line_started = true;
        line_max_width += first_line_indent;
        min_run_width += first_line_indent;
        m_intrinsic_min_size.width =
            std::max(m_intrinsic_min_size.width, min_run_width + cloned_width);
    };

    bool skip_spaces = ws == white_space_normal || ws == white_space_nowrap || ws == white_space_pre_line;

    for_each_inline_impl(
        [&](const std::shared_ptr<render_item>& el, iterator_item_type item_type) {
            switch(item_type)
            {
            case iterator_item_type_child:
                {
                    const white_space item_ws = line_wrap_white_space(el);
                    if(skip_spaces && el->src_el()->is_white_space())
                    {
                        if(at_line_start)
                        {
                            return;
                        }
                        if(spaces_width == 0_px)
                        {
                            spaces_width += el->get_intrinsic_max_size().width;
                        }
                        if(allows_soft_wrap(item_ws))
                        {
                            spaces_have_wrap = true;
                            min_run_width    = 0_px;
                        }
                        return;
                    }
                    if(spaces_width != 0_px && !spaces_have_wrap)
                    {
                        min_run_width += spaces_width;
                        m_intrinsic_min_size.width =
                            std::max(m_intrinsic_min_size.width, min_run_width + cloned_width);
                    }
                    if(allows_soft_wrap(item_ws) && el->src_el()->allows_soft_wrap_before())
                    {
                        // Continuation pieces emitted by split_text start a new soft-wrap run;
                        // generated-content pieces stay glued.
                        m_intrinsic_min_size.width =
                            std::max(m_intrinsic_min_size.width, min_run_width + cloned_width);
                        min_run_width = 0_px;
                    }
                    const bool is_float = el->src_el()->is_float();
                    if(!is_float)
                    {
                        start_first_line();
                        at_line_start = false;
                    }
                    line_max_width += el->get_intrinsic_max_size().width;
                    line_height     = std::max(line_height, el->get_intrinsic_min_size().height);

                    if(el->src_el()->is_break() ||
                       (is_float && el->src_el()->css().get_clear() != clear_none))
                    {
                        // Avoid the nested std::max(0_px, line_max_width) form: MSVC 19.52
                        // miscompiles its reference result and crashes the final intrinsic-width
                        // update (VS Developer Community #11181980).
                        const pixel_t line_width = line_max_width > 0_px ? line_max_width : 0_px;
                        if(line_width > m_intrinsic_max_size.width)
                        {
                            m_intrinsic_max_size.width = line_width;
                        }
                        m_intrinsic_min_size.height = std::max(m_intrinsic_min_size.height, line_height);

                        line_max_width = cloned_width;
                        line_height    = 0_px;
                        min_run_width  = 0_px;
                        at_line_start  = true;
                    } else
                    {
                        line_max_width += spaces_width;
                    }
                    spaces_width     = 0_px;
                    spaces_have_wrap = false;
                    if(el->src_el()->css().get_display() == display_inline_text && !is_float)
                    {
                        const overflow_wrap ow = el->src_el()->css().get_overflow_wrap();
                        const word_break    wb = el->src_el()->css().get_word_break();
                        const bool          char_breakable =
                            allows_soft_wrap(item_ws) &&
                            (wb == word_break_break_all || ow == overflow_wrap_anywhere ||
                             wb == word_break_break_word);
                        if(char_breakable && el->src_el()->is_text() && !el->src_el()->is_white_space())
                        {
                            pixel_t            char_min = 0_px;
                            const std::string* txt      = el->src_el()->rendered_text();
                            const uint_ptr     font     = el->src_el()->css().get_font();
                            const auto         doc      = el->src_el()->get_document();
                            if(txt && !txt->empty() && font && doc && doc->container())
                            {
                                if(txt->size() <= 256)
                                {
                                    for(size_t i = 0; i < txt->size();)
                                    {
                                        size_t next = i + 1;
                                        while(next < txt->size() &&
                                              (static_cast<unsigned char>((*txt)[next]) & 0xC0) == 0x80)
                                        {
                                            ++next;
                                        }
                                        const std::string ch = txt->substr(i, next - i);
                                        char_min = std::max(char_min, doc->container()->text_width(ch.c_str(), font));
                                        i        = next;
                                    }
                                } else
                                {
                                    char_min = std::min(el->get_intrinsic_min_size().width, el->src_el()->css().get_font_size());
                                }
                            } else
                            {
                                char_min = el->get_intrinsic_min_size().width;
                            }
                            const pixel_t run_prefix = min_run_width;
                            min_run_width            = 0_px;
                            m_intrinsic_min_size.width =
                                std::max(m_intrinsic_min_size.width, run_prefix + char_min + cloned_width);
                        } else
                        {
                            // Plain text can be glued to the adjacent text without a break opportunity.
                            min_run_width += el->get_intrinsic_min_size().width;
                            m_intrinsic_min_size.width =
                                std::max(m_intrinsic_min_size.width, min_run_width + cloned_width);
                        }
                    } else if(is_float)
                    {
                        // Floats are out of flow and offer break opportunities on both sides.
                        min_run_width = 0_px;
                        m_intrinsic_min_size.width =
                            std::max(m_intrinsic_min_size.width, el->get_intrinsic_min_size().width + cloned_width);
                        at_line_start = true;
                    } else
                    {
                        // Atomic inline boxes continue the current unbreakable run, including any
                        // first-line text-indent or inline-box left offset before them.
                        if(allows_soft_wrap(item_ws))
                        {
                            m_intrinsic_min_size.width = std::max(
                                m_intrinsic_min_size.width,
                                min_run_width + el->get_intrinsic_min_size().width + cloned_width);
                            min_run_width = 0_px;
                        } else
                        {
                            min_run_width += el->get_intrinsic_min_size().width;
                            m_intrinsic_min_size.width = std::max(
                                m_intrinsic_min_size.width, min_run_width + cloned_width);
                        }
                    }
                    m_intrinsic_max_size.height =
                        std::max(m_intrinsic_max_size.height, el->get_intrinsic_max_size().height);
                }
                break;
            case iterator_item_type_start_parent:
                if(el->css().get_box_decoration_break() == box_decoration_break_clone)
                {
                    cloned_width += el->get_intrinsic_min_size().width;
                } else
                {
                    // The inline box's left edge stays on the line with the content that follows it,
                    // so it belongs to the current unbreakable run.
                    min_run_width += el->content_offset_left();
                }
                start_first_line();
                line_max_width += el->get_intrinsic_max_size().width;
                line_height     = std::max(line_height, el->get_intrinsic_min_size().height);

                m_intrinsic_min_size.width = std::max(m_intrinsic_min_size.width, el->get_intrinsic_min_size().width);
                m_intrinsic_max_size.height =
                    std::max(m_intrinsic_max_size.height, el->get_intrinsic_max_size().height);
                break;
            case iterator_item_type_end_parent:
                if(el->css().get_box_decoration_break() == box_decoration_break_clone)
                {
                    cloned_width -= el->get_intrinsic_min_size().width;
                } else
                {
                    min_run_width += el->content_offset_right();
                    m_intrinsic_min_size.width =
                        std::max(m_intrinsic_min_size.width, min_run_width + cloned_width);
                }
                break;
            case iterator_item_type_out_of_flow:
                break;
            }
        },
        /*const_process=*/true);
    // Same nested-std::max workaround as in the loop above.
    const pixel_t line_width = line_max_width > 0_px ? line_max_width : 0_px;
    if(line_width > m_intrinsic_max_size.width)
    {
        m_intrinsic_max_size.width = line_width;
    }
    m_intrinsic_max_size.width += content_offset_width();
    m_intrinsic_min_size.height  = std::max(m_intrinsic_min_size.height, line_height) + content_offset_height();
    m_intrinsic_min_size.width  += content_offset_width();
    m_intrinsic_max_size.height += content_offset_height();
    m_intrinsic_max_size.width   = std::max(m_intrinsic_max_size.width, m_intrinsic_min_size.width);
}

void litehtml::render_item_inline_context::fragment_atoms(pixel_t /*x*/, pixel_t y,
                                                          std::vector<fragment_atom>& atoms) const
{
    for(size_t i = 0; i < m_line_boxes.size(); i++)
    {
        fragment_atom atom;
        atom.top    = y + m_line_boxes[i].top();
        atom.bottom = y + m_line_boxes[i].bottom();
        atom.owner  = const_cast<render_item_inline_context*>(this);
        atom.index  = i;
        atoms.push_back(atom);
    }
}

void litehtml::render_item_inline_context::apply_fragment_shifts(const fragment_shifts& shifts,
                                                                 const fragment_shift&  parent_shift)
{
    const auto iter = shifts.find(this);
    if(iter == shifts.end() || iter->second.empty())
    {
        return;
    }
    // The content box moves with the first line, so the first line keeps its position inside
    // the box and only the following lines move to their columns.
    const fragment_shift own_shift  = iter->second.front();
    m_pos.x                        += own_shift.dx - parent_shift.dx;
    m_pos.y                        += own_shift.dy - parent_shift.dy;
    for(size_t i = 0; i < m_line_boxes.size() && i < iter->second.size(); i++)
    {
        const fragment_shift& line_shift = iter->second[i];
        m_line_boxes[i].shift(line_shift.dx - own_shift.dx, line_shift.dy - own_shift.dy);
    }
}

// CSS 2.1 E.2 step 7.2 paints inline content line box by line box, in tree order.
void litehtml::render_item_inline_context::draw_children(uint_ptr hdc, pixel_t x, pixel_t y, const position* clip,
                                                         draw_flag flag, int zindex,
                                                         const render_item* stacking_context,
                                                         const clipping*    cur_clipping,
                                                         const clipping*    abs_clipping,
                                                         const clipping*    fixed_clipping)
{
    if(flag != draw_inlines && flag != draw_outline)
    {
        render_item_block::draw_children(hdc, x, y, clip, flag, zindex, stacking_context, cur_clipping, abs_clipping,
                                         fixed_clipping);
        return;
    }

    if(clip)
    {
        auto bounds = m_bounds;
        bounds.x += x - get_scroll_left();
        bounds.y += y - get_scroll_top();
        if(!clip->does_intersect(&bounds))
        {
            return;
        }
    }

    position pos = m_pos;
    pos.x += x - get_scroll_left();
    pos.y += y - get_scroll_top();

    clipping        own_clipping;
    const clipping* child_cur_clipping = make_children_clipping(x, y, cur_clipping, own_clipping);
    if(flag == draw_outline)
    {
        draw_inline_outlines(hdc, pos.x, pos.y, clip, child_cur_clipping);
        render_item_block::draw_children(hdc, x, y, clip, flag, zindex, stacking_context, cur_clipping, abs_clipping,
                                         fixed_clipping);
        return;
    }

    const clipping* child_abs_clipping = children_abs_clipping(child_cur_clipping, abs_clipping);
    const clipping* child_fixed_clipping = has_transform() ? child_cur_clipping : fixed_clipping;

    for(auto& line : m_line_boxes)
    {
        for(auto& item : line.items())
        {
            const auto& el = item.get_el();
            if(!el || el->skip() || !inline_item_paintable(el, this))
            {
                continue;
            }
            switch(item.get_type())
            {
            case line_box_item::type_inline_start:
            case line_box_item::type_inline_continue:
                if(el->is_visible())
                {
                    el->src_el()->draw_inline_box_background(hdc, item.get_inline_box_index(), pos.x, pos.y, clip,
                                                              child_cur_clipping, el);
                }
                break;
            case line_box_item::type_inline_end:
                break;
            case line_box_item::type_text_part:
                if(el->src_el()->is_inline_box())
                {
                    // The layer skips the hidden box's own draw but still paints its descendants.
                    draw_element_layer(el, hdc, pos.x, pos.y, clip, child_cur_clipping, child_cur_clipping,
                                       child_abs_clipping, child_fixed_clipping);
                } else if(el->is_visible())
                {
                    el->src_el()->draw(hdc, pos.x, pos.y, clip, child_cur_clipping, el);
                    el->src_el()->draw_outline(hdc, pos.x, pos.y, clip, child_cur_clipping, el);
                }
                break;
            }
        }
    }
}

void litehtml::render_item_inline_context::draw_inline_outlines(uint_ptr hdc, pixel_t x, pixel_t y,
                                                                const position* clip, const clipping* clip_chain)
{
    std::vector<const render_item*> drawn;
    for(auto& line : m_line_boxes)
    {
        for(auto& item : line.items())
        {
            const auto& el = item.get_el();
            if(!el || el->skip() || !inline_item_paintable(el, this))
            {
                continue;
            }
            if(!is_one_of(item.get_type(), line_box_item::type_inline_start, line_box_item::type_inline_continue) ||
               !el->is_visible())
            {
                continue;
            }
            if(std::find(drawn.begin(), drawn.end(), el.get()) != drawn.end())
            {
                continue;
            }
            drawn.push_back(el.get());
            el->src_el()->draw_outline(hdc, x, y, clip, clip_chain, el);
        }
    }
}
