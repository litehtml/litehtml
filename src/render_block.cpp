#include "render_block.h"

#include "document.h"
#include "document_container.h"
#include "formatting_context.h"
#include "html_tag.h"
#include "render_block_context.h"
#include "render_inline_context.h"
#include "render_multicol.h"
#include "types.h"
#include <algorithm>

namespace
{
    struct aspect_ratio_transfer
    {
        bool height_from_ratio = false;
    };

    litehtml::pixel_t clamp_transferred_width(litehtml::pixel_t value,
                                              const litehtml::containing_block_context& self_size)
    {
        using namespace litehtml;
        if(self_size.max_width.type != containing_block_context::cbc_value_type_none)
        {
            value = std::min(value, self_size.max_width.value);
        }
        if(self_size.min_width.type != containing_block_context::cbc_value_type_none)
        {
            value = std::max(value, self_size.min_width.value);
        }
        return value;
    }

    // Transfers a CSS aspect ratio between width and height for non-replaced block boxes.
    // Replaced elements keep their natural-ratio handling in render_image.cpp.
    aspect_ratio_transfer apply_block_aspect_ratio(litehtml::render_item& item,
                                                   litehtml::containing_block_context& self_size)
    {
        using namespace litehtml;
        aspect_ratio_transfer result;

        const auto& aspect = item.css().get_aspect_ratio();
        if(!aspect.has_ratio() || item.src_el()->is_replaced())
        {
            return result;
        }

        const auto display = item.css().get_display();
        if(!is_one_of(display, display_block, display_list_item, display_inline_block, display_flex,
                      display_inline_flex, display_grid, display_inline_grid))
        {
            return result;
        }

        const bool width_auto  = self_size.width.type == containing_block_context::cbc_value_type_auto;
        const bool height_auto = self_size.height.type == containing_block_context::cbc_value_type_auto;
        if(!width_auto && !height_auto)
        {
            return result;
        }

        const float   ratio       = aspect.value();
        const bool    border_box  = item.css().get_box_sizing() == box_sizing_border_box;
        const pixel_t box_width   = item.box_sizing_width();
        const pixel_t box_height  = item.box_sizing_height();
        const auto    height_from_width = [&](pixel_t content_width) -> pixel_t {
            if(border_box)
            {
                return std::max(0_px, (content_width + box_width) / ratio - box_height);
            }
            return std::max(0_px, content_width / ratio);
        };
        if(!height_auto && width_auto)
        {
            const pixel_t content_height = std::max(0_px, self_size.height.value - box_height);
            const pixel_t content_width   = clamp_transferred_width(
                item.transferred_content_width(content_height).value_or(0_px), self_size);
            self_size.width.value            = content_width + box_width;
            self_size.width.type             = containing_block_context::cbc_value_type_absolute;
            self_size.render_width           = {content_width, containing_block_context::cbc_value_type_absolute};
            self_size.unclamped_render_width = content_width;
            return result;
        }

        if(height_auto)
        {
            const pixel_t content_width  = std::max(0_px, self_size.render_width.value);
            const pixel_t content_height = height_from_width(content_width);
            self_size.height            = {content_height + box_height,
                                           containing_block_context::cbc_value_type_absolute};
            self_size.height_indefinite = false;
            self_size.quirks_height     = self_size.height;
            result.height_from_ratio = true;
        }
        return result;
    }
} // namespace

litehtml::pixel_t litehtml::render_item_block::place_float(const std::shared_ptr<render_item>& el, pixel_t top,
                                                           const containing_block_context& self_size,
                                                           formatting_context* fmt_ctx, bool reflow_line)
{
    const pixel_t line_top   = fmt_ctx->get_cleared_top(el, top);
    const pixel_t ret_width  = el->render(0_px, line_top, self_size, fmt_ctx);
    return position_float(el, ret_width, self_size, fmt_ctx, reflow_line);
}

litehtml::pixel_t litehtml::render_item_block::position_float(const std::shared_ptr<render_item>& el,
                                                              pixel_t rendered_width,
                                                              const containing_block_context& self_size,
                                                              formatting_context* fmt_ctx, bool reflow_line)
{
    formatting_context::new_position new_pos;
    formatting_context::el_position  el_pos;
    el_pos.el_pos           = el->pos();
    el_pos.el_pos          += el->get_margins();
    el_pos.el_pos          += el->get_paddings();
    el_pos.el_pos          += el->get_borders();
    el_pos.container_width  = self_size.render_width;
    if(el->src_el()->css().get_float() == float_left)
    {
        new_pos = fmt_ctx->place_to_left(el_pos);
    } else if(el->src_el()->css().get_float() == float_right)
    {
        el->pos().x     = self_size.render_width.value - el_pos.el_pos.width + el->content_offset_left();
        el_pos.el_pos.x = self_size.render_width.value - el_pos.el_pos.width;
        new_pos         = fmt_ctx->place_to_right(el_pos);
    }
    if(new_pos.found)
    {
        el->pos().x = new_pos.left + el->content_offset_left();
        el->pos().y = new_pos.top + el->content_offset_top();
    }
    auto ret_width = rendered_width + self_size.render_width.value - new_pos.width;
    fmt_ctx->add_float(el, self_size.context_idx);
    if(reflow_line)
    {
        fix_line_width(el->src_el()->css().get_float(), self_size, fmt_ctx);
    }

    return ret_width;
}

std::shared_ptr<litehtml::render_item> litehtml::render_item_block::init()
{
    std::shared_ptr<render_item> ret;

    // Initialize indexes for list items
    if(src_el()->css().get_display() == display_list_item &&
       src_el()->css().get_list_style_type() >= list_style_type_armenian)
    {
        if(auto p = src_el()->parent())
        {
            int val = atoi(p->get_attr("start", "1"));
            for(const auto& child : p->children())
            {
                if(child == src_el())
                {
                    src_el()->set_attr("list_index", std::to_string(val).c_str());
                    break;
                }
                if(child->css().get_display() == display_list_item)
                {
                    val++;
                }
            }
        }
    }
    // Split inline blocks with box blocks inside
    for(size_t i = 0; i < m_children.size();)
    {
        const auto& el = m_children[i];
        if(el->src_el()->css().get_display() == display_inline && !el->children().empty())
        {
            auto split_el = el->split_inlines();
            if(std::get<0>(split_el))
            {
                auto& first  = std::get<0>(split_el);
                auto& second = std::get<1>(split_el);
                auto& third  = std::get<2>(split_el);

                first->parent(shared_from_this());
                second->parent(shared_from_this());
                third->parent(shared_from_this());

                m_children[i]  = std::move(first);
                auto insert_at = m_children.begin() + static_cast<std::ptrdiff_t>(i + 1);
                insert_at      = m_children.insert(insert_at, std::move(second));
                m_children.insert(insert_at + 1, std::move(third));
                continue;
            }
        }
        ++i;
    }

    const auto is_out_of_flow = [](const std::shared_ptr<render_item>& el) {
        return is_one_of(el->src_el()->css().get_position(), element_position_absolute, element_position_fixed);
    };

    bool has_block_level = false;
    bool has_inlines     = false;
    bool has_out_of_flow = false;
    for(const auto& el : m_children)
    {
        if(is_out_of_flow(el))
        {
            has_out_of_flow = true;
            continue;
        }
        if(!el->src_el()->is_float())
        {
            if(el->src_el()->is_block_box())
            {
                has_block_level = true;
            } else if(el->src_el()->is_inline())
            {
                has_inlines = true;
            }
        }
        if(has_block_level && has_inlines)
        {
            break;
        }
    }
    // A container with no in-flow inline content keeps the block path used for positioned-only
    // boxes; its out-of-flow children still get their own layout pass before positioned layout.
    if(!has_inlines && has_out_of_flow)
    {
        has_block_level = true;
    }
    // A multi-column container always flows its content as block level boxes, so inline runs are
    // wrapped into anonymous blocks the same way a block formatting context does.
    const bool is_multicol = src_el()->css().is_multicol_container();
    if(has_block_level || is_multicol)
    {
        ret = is_multicol ? std::make_shared<render_item_multicol>(src_el())
                          : std::make_shared<render_item_block_context>(src_el());
        ret->parent(parent());

        decltype(m_children) new_children;
        decltype(m_children) inlines;
        new_children.reserve(m_children.size());
        inlines.reserve(m_children.size());
        bool not_ws_added = false;
        // CSS 2.1 16.1: an anonymous block's first line gets text-indent only when the block is
        // its parent's first child, so later wrappers must not inherit the parent's indent.
        const auto make_anonymous_block = [&](bool first_child) {
            auto anon_el =
                std::make_shared<html_tag>(src_el(), first_child ? "display: block" : "display: block; text-indent: 0");
            auto anon_ri = std::make_shared<render_item_block>(anon_el);
            anon_ri->children().reserve(inlines.size());
            for(const auto& inl : inlines)
            {
                anon_ri->add_child(inl);
            }
            anon_ri->parent(ret);
            return anon_ri;
        };
        for(auto& el : m_children)
        {
            if(el->src_el()->is_inline())
            {
                inlines.push_back(std::move(el));
                if(!inlines.back()->src_el()->is_white_space())
                {
                    not_ws_added = true;
                }
            } else if(el->src_el()->is_float() && not_ws_added)
            {
                // A float that follows inline content stays in the same anonymous block so line
                // layout places it on the current line and reflows the inline content around it.
                inlines.push_back(std::move(el));
            } else
            {
                if(not_ws_added)
                {
                    new_children.push_back(make_anonymous_block(new_children.empty()));
                    not_ws_added = false;
                }
                el->parent(ret);
                new_children.push_back(std::move(el));
                inlines.clear();
            }
        }
        if(!inlines.empty() && not_ws_added)
        {
            new_children.push_back(make_anonymous_block(new_children.empty()));
        }
        ret->children() = std::move(new_children);
    }

    if(!ret)
    {
        ret = std::make_shared<render_item_inline_context>(src_el());
        ret->parent(parent());
        ret->children() = std::move(m_children);
        for(const auto& el : ret->children())
        {
            el->parent(ret);
        }
    }

    ret->src_el()->add_render(ret);

    for(auto& el : ret->children())
    {
        el = el->init();
    }

    return ret;
}

litehtml::pixel_t litehtml::render_item_block::_render(pixel_t x, pixel_t y,
                                                       const containing_block_context& containing_block_size,
                                                       formatting_context* fmt_ctx, bool second_pass)
{
    containing_block_context self_size = calculate_containing_block_context(containing_block_size);
    const auto aspect_ratio = apply_block_aspect_ratio(*this, self_size);
    m_height_from_aspect_ratio = aspect_ratio.height_from_ratio;
    m_flow_content_height = 0_px;

    // A definite height clamped by min/max-height is the percentage base for the box's children.
    if(is_one_of(self_size.height.type, containing_block_context::cbc_value_type_absolute,
                 containing_block_context::cbc_value_type_percentage))
    {
        const pixel_t box_sizing = box_sizing_height();
        pixel_t       height     = self_size.height.value - box_sizing;
        if(self_size.max_height.type != containing_block_context::cbc_value_type_none)
        {
            height = std::min(height, self_size.max_height.value);
        }
        if(self_size.min_height.type != containing_block_context::cbc_value_type_none)
        {
            height = std::max(height, self_size.min_height.value);
        }
        self_size.height.value = height + box_sizing;
    }

    // A width clamped by min/max-width still reports the width its content takes without the clamp
    const bool clamped = self_size.width.type != containing_block_context::cbc_value_type_absolute && !second_pass &&
                         !is_root() && self_size.unclamped_render_width != self_size.render_width.value;
    const bool intrinsic_min_height = css().get_min_height().is_intrinsic_sizing();
    const bool intrinsic_max_height = css().get_max_height().is_intrinsic_sizing();
    bool       content_measured     = false;
    pixel_t    measured_width       = 0_px;
    if(intrinsic_min_height || intrinsic_max_height)
    {
        auto               measure      = self_size;
        auto               old_margins  = m_margins;
        const auto         old_top      = m_top_margin_collapse;
        const auto         old_bottom   = m_bottom_margin_collapse;
        formatting_context measure_ctx  = *fmt_ctx;
        measure.min_height              = {0_px, containing_block_context::cbc_value_type_none};
        measure.max_height              = {0_px, containing_block_context::cbc_value_type_none};
        measure.size_mode              |= containing_block_context::size_mode_measure_height;
        m_pos.height                    = 0_px;
        measured_width                  = _render_content(x, y, second_pass, measure, &measure_ctx);
        auto natural_height             = m_pos.height;
        if(src_el()->is_block_formatting_context())
        {
            natural_height = std::max(natural_height, measure_ctx.get_floats_height());
        }
        natural_height             = std::max(0_px, natural_height);
        m_intrinsic_content_height = natural_height;

        const bool flex_or_grid =
            is_one_of(css().get_display(), display_flex, display_inline_flex, display_grid, display_inline_grid);
        const bool intrinsic_bounds_only = (intrinsic_min_height || css().get_min_height().is_auto_or_none()) &&
                                           (intrinsic_max_height || css().get_max_height().is_auto_or_none());
        const bool same_container_height =
            self_size.height.type == containing_block_context::cbc_value_type_auto ||
            std::max(0_px, self_size.height.value - box_sizing_height()) == natural_height;
        content_measured = !clamped && (!flex_or_grid || (intrinsic_bounds_only && same_container_height));
        if(content_measured)
        {
            *fmt_ctx = std::move(measure_ctx);
        } else
        {
            m_margins                 = old_margins;
            m_top_margin_collapse     = old_top;
            m_bottom_margin_collapse  = old_bottom;
            m_pos.height              = 0_px;
        }

        if(intrinsic_min_height)
        {
            self_size.min_height = {natural_height, containing_block_context::cbc_value_type_absolute};
        }
        if(intrinsic_max_height)
        {
            self_size.max_height = {natural_height, containing_block_context::cbc_value_type_absolute};
        }
    }

    //*****************************************
    // Render content
    //*****************************************
    pixel_t natural_width = 0_px;
    if(clamped)
    {
        const auto               old_margins    = m_margins;
        const auto               old_top        = m_top_margin_collapse;
        const auto               old_bottom     = m_bottom_margin_collapse;
        containing_block_context natural_size    = self_size;
        formatting_context       natural_fmt_ctx = *fmt_ctx; // keep the measuring pass from leaving floats behind
        natural_size.width.value = natural_size.render_width.value = self_size.unclamped_render_width;
        natural_size.size_mode  |= containing_block_context::size_mode_measure_width;
        natural_width = _render_content(x, y, second_pass, natural_size, &natural_fmt_ctx);
        m_margins                 = old_margins;
        m_top_margin_collapse     = old_top;
        m_bottom_margin_collapse  = old_bottom;
    }
    auto ret_width = content_measured ? measured_width : _render_content(x, y, second_pass, self_size, fmt_ctx);
    if(clamped)
    {
        ret_width = natural_width;
    }
    //*****************************************

    if(src_el()->css().get_display() == display_list_item)
    {
        if(m_pos.height == 0_px)
        {
            m_pos.height = css().line_height().computed_value;
        }
    }

    if(self_size.width.type == containing_block_context::cbc_value_type_absolute)
    {
        m_pos.width = self_size.render_width;
        ret_width   = m_pos.width;
    }

    // Set block height
    if(self_size.height.type != containing_block_context::cbc_value_type_auto &&
       ((containing_block_size.size_mode & containing_block_context::size_mode_content) == 0))
    {
        pixel_t block_height = self_size.height.value;
        if(aspect_ratio.height_from_ratio && css().get_overflow_y() == overflow_visible &&
           css().get_min_height().is_auto_or_none())
        {
            block_height = std::max(block_height, m_flow_content_height + box_sizing_height());
        }
        m_pos.height  = block_height;
        m_pos.height -= box_sizing_height();
    } else if(src_el()->is_block_formatting_context())
    {
        // add the floats' height to the block height
        pixel_t floats_height = fmt_ctx->get_floats_height();
        m_pos.height          = std::max(floats_height, m_pos.height);
    }
    if((containing_block_size.size_mode & containing_block_context::size_mode_content) != 0)
    {
        if(self_size.height.type == containing_block_context::cbc_value_type_absolute)
        {
            m_pos.height = std::min<pixel_t>(m_pos.height, self_size.height);
        }
    }

    const auto apply_min_height = [&]() {
        if(self_size.min_height.type != containing_block_context::cbc_value_type_none)
        {
            m_pos.height = std::max<pixel_t>(m_pos.height, self_size.min_height);
        } else if(m_pos.height < 0_px)
        {
            m_pos.height = 0;
        }
    };
    const auto apply_max_height = [&]() {
        if(self_size.max_height.type != containing_block_context::cbc_value_type_none)
        {
            m_pos.height = std::min<pixel_t>(m_pos.height, self_size.max_height);
        }
    };
    apply_max_height();
    apply_min_height();

    if(src_el()->centers_in_flow_content())
    {
        apply_vertical_align(va_middle);
    }

    // calculate the final position
    m_pos.move_to(x, y);
    m_pos.x += content_offset_left();
    m_pos.y += content_offset_top();

    if(src_el()->css().get_display() == display_list_item)
    {
        const auto& image_id = src_el()->css().get_list_style_image_id();
        if(image_id)
        {
            size sz;
            src_el()->get_document()->container()->get_image_size(*image_id, sz);
            m_pos.height = std::max(m_pos.height, sz.height);
        }
    }

    ret_width += content_offset_width();

    return ret_width;
}
