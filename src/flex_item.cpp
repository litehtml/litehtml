#include <algorithm>
#include <cmath>
#include <cstdint>
#include "document.h"
#include "flex_item.h"
#include "flex_line.h"
#include "types.h"

bool litehtml::flex_item::can_reuse_layout() const
{
    // A definite height suppresses bottom-margin collapsing in block content.
    return el->css().get_height().is_auto_or_none() && el->src_el()->is_block_formatting_context() &&
           !el->src_el()->is_replaced() && el->src_el()->get_document()->mode() == no_quirks_mode &&
           !is_one_of(el->css().get_display(), display_table, display_inline_table, display_table_cell) &&
           !el->height_affects_margin_collapse();
}

void litehtml::flex_item::render(pixel_t x, pixel_t y, const containing_block_context& size,
                                 formatting_context* fmt_ctx)
{
    const auto same_value = [](const containing_block_context::typed_pixel& a,
                               const containing_block_context::typed_pixel& b) {
        return a.type == b.type && a.value == b.value;
    };
    bool reuse   = false;
    bool promote = false;
    if(m_last_layout && can_reuse_layout() && (size.size_mode & containing_block_context::size_mode_exact_height) != 0)
    {
        const auto& previous = *m_last_layout;
        constexpr uint32_t reused_mode =
            ~(containing_block_context::size_mode_exact_height |
              containing_block_context::size_mode_indefinite_height);
        reuse = (previous.size_mode & reused_mode) == (size.size_mode & reused_mode) &&
                previous.height_indefinite == size.height_indefinite &&
                same_value(previous.width, size.width) && same_value(previous.render_width, size.render_width) &&
                previous.unclamped_render_width == size.unclamped_render_width &&
                same_value(previous.min_width, size.min_width) && same_value(previous.max_width, size.max_width) &&
                same_value(previous.min_height, size.min_height) && same_value(previous.max_height, size.max_height) &&
                same_value(previous.quirks_height, size.quirks_height) && previous.context_idx == size.context_idx &&
                previous.outline_percentage_width == size.outline_percentage_width &&
                el->pos().width == m_last_position.width && el->pos().height == m_last_position.height;
        if(reuse && (previous.size_mode != size.size_mode || !same_value(previous.height, size.height)))
        {
            promote = (previous.size_mode & containing_block_context::size_mode_exact_height) == 0 &&
                      !el->height_dependent(el->src_el()->get_document()->layout_generation()) &&
                      (el->css().get_min_height().is_auto_or_none() ||
                       el->css().get_min_height().is_intrinsic_sizing() ||
                       el->css().get_min_height().calc_percent(0_px) == 0_px) &&
                      (el->css().get_max_height().is_auto_or_none() ||
                       el->css().get_max_height().is_intrinsic_sizing()) &&
                      size.height.value == m_last_position.height + el->box_sizing_height();
            reuse   = promote;
        }
    }
    if(reuse)
    {
        // A natural-to-definite height promotion also requires a height-independent subtree.
        el->get_margins() = m_last_margins;
        el->pos().move_to(x + el->content_offset_left(), y + el->content_offset_top());
        if(promote && (size.size_mode & containing_block_context::size_mode_content) == 0)
        {
            // Match render(): (height + box) - box can differ from height in the last bit.
            el->pos().height        = size.height.value;
            el->pos().height       -= el->box_sizing_height();
            m_last_position.height  = el->pos().height;
        }
    } else
    {
        el->render(x, y, size, fmt_ctx, false);
        m_last_position = el->pos();
        m_last_margins  = el->get_margins();
    }
    m_last_layout = size;
}

void litehtml::flex_item::init(const litehtml::containing_block_context& self_size, flex_align_items align_items,
                               litehtml::formatting_context* fmt_ctx)
{
    grow = static_cast<int>(std::nearbyint(el->css().get_flex_grow() * 1000.0));
    // Negative numbers are invalid.
    // https://www.w3.org/TR/css-flexbox-1/#valdef-flex-grow-number
    grow = std::max(grow, 0);

    shrink = static_cast<int>(std::nearbyint(el->css().get_flex_shrink() * 1000.0));
    // Negative numbers are invalid.
    // https://www.w3.org/TR/css-flexbox-1/#valdef-flex-shrink-number
    if(shrink < 0)
    {
        shrink = 1000;
    }

    el->calc_outlines(self_size.render_width);
    order = el->css().get_order();

    if(el->css().get_flex_align_self() == flex_align_items_auto)
    {
        align = align_items;
    } else
    {
        align = el->css().get_flex_align_self();
    }

    direction_specific_init(self_size, fmt_ctx);

    if(base_size < min_size)
    {
        main_size = min_size;
    } else if(!max_size.is_default() && base_size > max_size)
    {
        main_size = max_size;
    } else
    {
        main_size = base_size;
    }

    frozen = false;
}

bool litehtml::flex_content_basis(const render_item& el)
{
    bool flex_basis_predefined = el.css().get_flex_basis().is_predefined();
    int  predef                = flex_basis_predefined ? el.css().get_flex_basis().predef() : flex_basis_auto;
    if(!flex_basis_predefined && el.css().get_flex_basis().val() < 0)
    {
        flex_basis_predefined = true;
    }
    return flex_basis_predefined &&
           (is_one_of(predef, flex_basis_content, flex_basis_max_content, flex_basis_min_content,
                      flex_basis_fit_content) ||
            (predef == flex_basis_auto && el.css().get_width().is_auto_or_none()));
}

litehtml::pixel_t litehtml::clamp_flex_content_height(const render_item& el, pixel_t content_height,
                                                      std::optional<pixel_t> percentage_base)
{
    const auto    doc        = el.src_el()->get_document();
    const auto    fm         = el.css().get_font_metrics();
    const auto&   min_height = el.css().get_min_height();
    const auto&   max_height = el.css().get_max_height();
    const pixel_t bs_height  = el.box_sizing_height();
    const auto    clamp      = [&](const css_length& value) {
        return std::max(0_px, doc->to_pixels(value, fm, percentage_base.value_or(0_px)) - bs_height);
    };
    if(!max_height.is_predefined() && (!max_height.has_percentage() || percentage_base.has_value()))
    {
        content_height = std::min(content_height, clamp(max_height));
    }
    if(!min_height.is_predefined() && (!min_height.has_percentage() || percentage_base.has_value()))
    {
        content_height = std::max(content_height, clamp(min_height));
    }
    return content_height;
}

bool litehtml::flex_item::is_stretched_in_single_line() const
{
    auto parent = el->parent();
    return ((align & 0xFF) == flex_align_items_stretch || (align & 0xFF) == flex_align_items_normal) && parent &&
           parent->css().get_flex_wrap() == flex_wrap_nowrap && !auto_margin_cross_start && !auto_margin_cross_end;
}

bool litehtml::flex_item::is_stretched_replaced_width() const
{
    return el->src_el()->is_replaced() && el->css().get_width().is_auto_or_none() &&
           is_stretched_in_single_line();
}

bool litehtml::flex_item::is_stretched_replaced_height() const
{
    return el->src_el()->is_replaced() && el->css().get_height().is_auto_or_none() &&
           is_stretched_in_single_line();
}

void litehtml::flex_item::place(flex_line& ln, pixel_t main_pos, const containing_block_context& self_size,
                                formatting_context* fmt_ctx)
{
    if(ln.gap_size() != 0_px)
    {
        // Column sizing must subtract the allocated margins before rendering.
        apply_main_auto_margins();
    }
    apply_main_size(self_size, fmt_ctx);
    apply_main_auto_margins();
    set_main_position(main_pos);
    if(!apply_cross_auto_margins(ln))
    {
        const auto base_align = static_cast<flex_align_items>(static_cast<int>(align) & 0xFF);
        const auto effective_align =
            (static_cast<int>(align) & flex_align_items_safe) != 0 && ln.cross_size < get_el_cross_size()
                ? flex_align_items_start
                : base_align;
        switch(effective_align)
        {
        case flex_align_items_baseline:
            align_baseline(ln, self_size, fmt_ctx);
            break;
        case flex_align_items_flex_end:
            if(ln.reverse_cross)
            {
                /// If cross axis is reversed position item from start
                set_cross_position(ln.cross_start);
            } else
            {
                set_cross_position(ln.cross_start + ln.cross_size - get_el_cross_size());
            }
            break;
        case flex_align_items_end:
            set_cross_position(ln.cross_start +
                               (ln.logical_cross_reverse ? 0_px : ln.cross_size - get_el_cross_size()));
            break;
        case flex_align_items_center:
            set_cross_position(ln.cross_start + ln.cross_size / 2_px - get_el_cross_size() / 2_px);
            break;
        case flex_align_items_flex_start:
            if(ln.reverse_cross) /// If cross axis is reversed position item from end
            {
                set_cross_position(ln.cross_start + ln.cross_size - get_el_cross_size());
            } else
            {
                set_cross_position(ln.cross_start);
            }
            break;
        case flex_align_items_start:
            set_cross_position(ln.cross_start +
                               (ln.logical_cross_reverse ? ln.cross_size - get_el_cross_size() : 0_px));
            break;
        case flex_align_items_self_start:
        case flex_align_items_self_end:
            {
                const bool self_reverse = ln.cross_is_horizontal && el->css().get_direction() == css_direction_rtl;
                const bool align_right  = ((align & 0xFF) == flex_align_items_self_start) == self_reverse;
                set_cross_position(ln.cross_start + (align_right ? ln.cross_size - get_el_cross_size() : 0_px));
                break;
            }
        default:
            align_stretch(ln, self_size, fmt_ctx);
            break;
        }
    }
}

litehtml::pixel_t litehtml::flex_item::get_last_baseline(baseline::_baseline_type type) const
{
    if(type == baseline::baseline_type_top)
    {
        return el->get_last_baseline();
    }
    if(type == baseline::baseline_type_bottom)
    {
        return el->height() - el->get_last_baseline();
    }
    return 0_px;
}

litehtml::pixel_t litehtml::flex_item::get_first_baseline(litehtml::baseline::_baseline_type type) const
{
    if(type == baseline::baseline_type_top)
    {
        return el->get_first_baseline();
    }
    if(type == baseline::baseline_type_bottom)
    {
        return el->height() - el->get_first_baseline();
    }
    return 0_px;
}

////////////////////////////////////////////////////////////////////////////////////

void litehtml::flex_item_row_direction::direction_specific_init(const litehtml::containing_block_context& self_size,
                                                                litehtml::formatting_context* /* fmt_ctx */)
{
    if(el->css().get_margins().left.is_predefined())
    {
        auto_margin_main_start = 0_px;
    }
    if(el->css().get_margins().right.is_predefined())
    {
        auto_margin_main_end = 0_px;
    }
    if(el->css().get_margins().top.is_predefined())
    {
        auto_margin_cross_start = true;
    }
    if(el->css().get_margins().bottom.is_predefined())
    {
        auto_margin_cross_end = true;
    }
    const auto& width       = el->css().get_width();
    const auto  width_value = [&](const css_length& value) {
        return value.is_intrinsic_sizing() ? el->resolve_intrinsic_width(value, self_size.render_width)
                                           : value.calc_percent(self_size.render_width);
    };
    if(!el->css().get_max_width().is_auto_or_none())
    {
        max_size = width_value(el->css().get_max_width()) + el->render_offset_width();
    }
    if(!el->css().get_min_width().is_auto_or_none())
    {
        min_size = width_value(el->css().get_min_width()) + el->render_offset_width();
    } else if(is_scrollable_overflow(el->css().get_overflow_x()))
    {
        min_size = el->content_offset_width();
    } else if(width.is_auto_or_none())
    {
        min_size = el->get_intrinsic_min_size().width;
    } else
    {
        min_size = std::min(el->get_intrinsic_min_size().width, width_value(width) + el->render_offset_width());
    }
    // A definite maximum caps an automatic minimum, not an explicitly specified minimum.
    if(el->css().get_min_width().is_auto_or_none() && !max_size.is_default())
    {
        min_size = std::min(min_size, pixel_t(max_size));
    }
    if(!max_size.is_default() && pixel_t(max_size) < min_size)
    {
        max_size = min_size;
    }
    // A table can't be narrower than its minimum content width.
    if(el->css().get_display() == display_table)
    {
        min_size = std::max(min_size, el->get_intrinsic_min_size().width);
        if(!max_size.is_default() && pixel_t(max_size) < min_size)
        {
            max_size = min_size;
        }
    }

    bool flex_basis_predefined = el->css().get_flex_basis().is_predefined();
    int  predef                = flex_basis_auto;
    if(flex_basis_predefined)
    {
        predef = el->css().get_flex_basis().predef();
    } else
    {
        if(el->css().get_flex_basis().val() < 0)
        {
            flex_basis_predefined = true;
        }
    }
    const bool content_basis = flex_content_basis(*el);

    const auto& height          = el->css().get_height();
    const auto& percentage_base = self_size.height_for_percentages(el->src_el()->get_document()->mode());
    const bool  height_is_auto =
        height.is_predefined() ||
        (height.has_percentage() && percentage_base.type == containing_block_context::cbc_value_type_auto);
    const bool stretched_cross = is_stretched_in_single_line() &&
                                 self_size.height.type != containing_block_context::cbc_value_type_auto &&
                                 !self_size.height_indefinite;

    // The preferred cross-axis content height when the cross size is definite: the used CSS height,
    // or the outer size a single-line container with a definite cross size stretches the item to.
    // Definite min/max cross sizes clamp it (CSS Sizing 4 4.4).
    const auto transferred_content_height = [&]() -> std::optional<pixel_t> {
        std::optional<pixel_t> content_height;
        if(!height_is_auto)
        {
            content_height = std::max(0_px, el->src_el()->get_document()->to_pixels(
                                                  height, el->css().get_font_metrics(), percentage_base.value) -
                                                  el->box_sizing_height());
        } else if(height.is_auto_or_none() && stretched_cross)
        {
            content_height = std::max(0_px, self_size.height.value - el->content_offset_height());
        }
        if(!content_height)
        {
            return std::nullopt;
        }
        const std::optional<pixel_t> definite_percentage_base =
            percentage_base.type != containing_block_context::cbc_value_type_auto
                ? std::optional<pixel_t>(percentage_base.value)
                : std::nullopt;
        return clamp_flex_content_height(*el, *content_height, definite_percentage_base);
    };

    // A stretched replaced item has a definite cross height in a single-line container; transfer it
    // through the intrinsic ratio to get the flex base main size (CSS Flexbox 1 9.2). A non-replaced
    // box with a preferred aspect ratio and a definite cross size transfers that size through the
    // ratio to its content-based main size as well (CSS Sizing 4 4.2); a content-based flex basis
    // ignores the specified main size, so the transferred size replaces the intrinsic content width.
    const bool replaced_stretch_transfer =
        content_basis && el->src_el()->is_replaced() && height.is_auto_or_none() && stretched_cross;
    const bool non_replaced_ratio_transfer =
        content_basis && !el->src_el()->is_replaced() && el->css().get_aspect_ratio().has_ratio();
    std::optional<pixel_t> transferred_base_width;
    if(replaced_stretch_transfer || non_replaced_ratio_transfer)
    {
        if(const auto content_height = transferred_content_height())
        {
            if(const auto content_width = el->transferred_content_width(*content_height))
            {
                transferred_base_width = *content_width + el->content_offset_width();
            }
        }
    }

    if(flex_basis_predefined)
    {
        if(predef == flex_basis_auto && width.is_auto_or_none())
        {
            // if width is not predefined, use content size as base size
            predef = flex_basis_content;
        }

        switch(predef)
        {
        case flex_basis_auto:
            base_size = (width.is_intrinsic_sizing() ? el->resolve_intrinsic_width(width, self_size.render_width)
                                                     : width.calc_percent(self_size.render_width)) +
                        el->render_offset_width();
            break;
        case flex_basis_fit_content:
            base_size = std::min(transferred_base_width.value_or(el->get_intrinsic_max_size().width),
                                 self_size.render_width.value);
            break;
        case flex_basis_content:
        case flex_basis_max_content:
            base_size = transferred_base_width.value_or(el->get_intrinsic_max_size().width);
            break;
        case flex_basis_min_content:
            base_size = transferred_base_width.value_or(el->get_intrinsic_min_size().width);
            break;
        default:
            base_size = min_size;
            break;
        }
    } else
    {
        // Row layout already has a resolved inner width, including for auto/percentage CSS widths.
        base_size = el->css().get_flex_basis().calc_percent(self_size.render_width) + el->render_offset_width();
    }

    scaled_flex_shrink_factor = (base_size - el->render_offset_width()) * pixel_t(shrink);
}

void litehtml::flex_item_row_direction::apply_main_auto_margins()
{
    // apply auto margins to item
    if(!auto_margin_main_start.is_default())
    {
        el->get_margins().left  = auto_margin_main_start;
        el->pos().x            += auto_margin_main_start;
    }
    if(!auto_margin_main_end.is_default())
    {
        el->get_margins().right = auto_margin_main_end;
    }
}

bool litehtml::flex_item_row_direction::apply_cross_auto_margins(const flex_line& ln)
{
    if(auto_margin_cross_end || auto_margin_cross_start)
    {
        int margins_num = 0;
        if(auto_margin_cross_end)
        {
            margins_num++;
        }
        if(auto_margin_cross_start)
        {
            margins_num++;
        }
        pixel_t margin = (ln.cross_size - el->height()) / pixel_t(margins_num);
        if(auto_margin_cross_start)
        {
            el->get_margins().top = margin;
            el->pos().y           = el->content_offset_top();
        }
        if(auto_margin_cross_end)
        {
            el->get_margins().bottom = margin;
        }
        return true;
    }
    return false;
}

void litehtml::flex_item_row_direction::set_main_position(pixel_t pos)
{
    el->pos().x = pos + el->content_offset_left();
}

void litehtml::flex_item_row_direction::set_cross_position(pixel_t pos)
{
    el->pos().y = pos + el->content_offset_top();
}

void litehtml::flex_item_row_direction::align_stretch(flex_line& ln, const containing_block_context& self_size,
                                                      formatting_context* fmt_ctx)
{
    set_cross_position(ln.cross_start);
    if(el->css().get_height().is_auto_or_none())
    {
        auto size_mode = containing_block_context::size_mode_exact_width |
                         containing_block_context::size_mode_exact_height;
        if(is_stretched_replaced_height())
        {
            size_mode |= containing_block_context::size_mode_alignment_stretch;
        }
        render(el->left(), el->top(),
               self_size.new_width_height(el->pos().width + el->box_sizing_width(),
                                          ln.cross_size - el->content_offset_height() + el->box_sizing_height(),
                                          size_mode),
               fmt_ctx);
        apply_main_auto_margins();
    }
}

void litehtml::flex_item_row_direction::align_baseline(litehtml::flex_line& ln,
                                                       const containing_block_context& /*self_size*/,
                                                       formatting_context* /*fmt_ctx*/)
{
    if(align & flex_align_items_last)
    {
        set_cross_position(ln.cross_start + ln.last_baseline.get_offset_from_top(ln.cross_size) -
                           el->get_last_baseline());
    } else
    {
        set_cross_position(ln.cross_start + ln.first_baseline.get_offset_from_top(ln.cross_size) -
                           el->get_first_baseline());
    }
}

litehtml::pixel_t litehtml::flex_item_row_direction::get_el_main_size()
{
    return el->width();
}

litehtml::pixel_t litehtml::flex_item_row_direction::get_el_cross_size()
{
    return el->height();
}

////////////////////////////////////////////////////////////////////////////////////

void litehtml::flex_item_column_direction::direction_specific_init(const litehtml::containing_block_context& self_size,
                                                                   litehtml::formatting_context*             fmt_ctx)
{
    const auto& height          = el->css().get_height();
    const auto& percentage_base = self_size.height_for_percentages(el->src_el()->get_document()->mode());
    const bool  height_is_auto =
        height.is_predefined() ||
        (height.has_percentage() && percentage_base.type == containing_block_context::cbc_value_type_auto);
    const bool container_main_definite =
        self_size.height.type != containing_block_context::cbc_value_type_auto && !self_size.height_indefinite;

    if(el->css().get_margins().top.is_predefined())
    {
        auto_margin_main_start = 0_px;
    }
    if(el->css().get_margins().bottom.is_predefined())
    {
        auto_margin_main_end = 0_px;
    }
    if(el->css().get_margins().left.is_predefined())
    {
        auto_margin_cross_start = true;
    }
    if(el->css().get_margins().right.is_predefined())
    {
        auto_margin_cross_end = true;
    }

    bool flex_basis_predefined = el->css().get_flex_basis().is_predefined();
    int  predef                = flex_basis_auto;
    if(flex_basis_predefined)
    {
        predef = el->css().get_flex_basis().predef();
    } else
    {
        if(el->css().get_flex_basis().val() < 0)
        {
            flex_basis_predefined = true;
        }
    }

    main_size_definite = container_main_definite;
    if(!main_size_definite)
    {
        if(!flex_basis_predefined)
        {
            main_size_definite = !el->css().get_flex_basis().has_percentage();
        } else if(predef == flex_basis_auto)
        {
            main_size_definite = !height_is_auto;
        }
    }

    const bool stretch_cross = el->css().get_width().is_auto_or_none() && is_stretched_in_single_line() &&
                               (self_size.size_mode & containing_block_context::size_mode_measure_width) == 0;

    pixel_t render_width;
    // intrinsic size doesn't include width property processing, so we need to check it here
    // Percentages resolve against the container's content box, not its border-box width.
    if(el->css().get_width().is_intrinsic_sizing())
    {
        render_width = el->resolve_intrinsic_width(el->css().get_width(), self_size.render_width);
    } else if(!el->css().get_width().is_predefined())
    {
        render_width = el->css().get_width().calc_percent(self_size.render_width);
    } else
    {
        render_width =
            std::min(self_size.render_width.value, el->get_intrinsic_max_size().width) - el->render_offset_width();
        render_width = std::max(render_width, el->get_intrinsic_min_size().width - el->render_offset_width());
    }

    uint32_t size_mode = containing_block_context::size_mode_exact_width;
    if(!flex_basis_predefined || predef != flex_basis_auto)
    {
        size_mode |= containing_block_context::size_mode_ignore_css_height;
    }
    if(is_stretched_replaced_width())
    {
        size_mode |= containing_block_context::size_mode_alignment_stretch;
    }

    stretch_full_width = false;
    auto full_width    = self_size.render_width.value - el->content_offset_width() + el->box_sizing_width();
    if(stretch_cross && full_width != render_width && el->css().get_height().is_predefined())
    {
        // An auto-height stretched item is already laid out at its used cross width. Its intrinsic
        // height tells whether the main size still depends on that width, avoiding a second layout.
        const pixel_t intrinsic_height = el->get_intrinsic_max_size().height;
        render(0_px, 0_px, self_size.new_width(full_width, size_mode), fmt_ctx);
        if(el->height() != intrinsic_height)
        {
            stretch_full_width   = true;
            stretch_render_width = full_width;
        }
    } else
    {
        render(0_px, 0_px, self_size.new_width(render_width, size_mode), fmt_ctx);
        if(stretch_cross && full_width != render_width)
        {
            auto measured_height = el->height();
            render(0_px, 0_px, self_size.new_width(full_width, size_mode), fmt_ctx);
            if(el->height() != measured_height)
            {
                stretch_full_width   = true;
                stretch_render_width = full_width;
            }
        }
    }

    auto       content_height       = el->height() - el->content_offset_height();
    const bool intrinsic_min_height = el->css().get_min_height().is_intrinsic_sizing();
    const bool intrinsic_max_height = el->css().get_max_height().is_intrinsic_sizing();
    const auto intrinsic_height     = el->get_intrinsic_content_height() + el->content_offset_height();

    const bool    is_table        = is_one_of(el->css().get_display(), display_table, display_inline_table);
    const pixel_t captions_height = is_table ? el->captions_height() : 0_px;
    // A table's height and flex-basis size the table box; the flex item is the table wrapper box,
    // which also contains the captions (CSS 2.1 17.4). box-sizing applies to the table box.
    const pixel_t table_offsets  = el->content_offset_height() - el->get_margins().height();
    const auto    table_box_size = [&](pixel_t value) {
        if(el->css().get_box_sizing() == box_sizing_border_box)
        {
            return std::max(value, table_offsets) + el->get_margins().height();
        }
        return value + el->render_offset_height();
    };

    if(intrinsic_max_height)
    {
        max_size = intrinsic_height;
    } else if(!el->css().get_max_height().is_predefined())
    {
        max_size = el->css().get_max_height().calc_percent(self_size.height) + el->render_offset_height();
    }

    if(intrinsic_min_height)
    {
        min_size = intrinsic_height;
    } else if(!is_table && el->css().get_min_height().is_auto_or_none() &&
              is_scrollable_overflow(el->css().get_overflow_y()))
    {
        min_size = el->content_offset_height();
    } else if(el->css().get_min_height().is_predefined())
    {
        if(!height_is_auto)
        {
            min_size = std::min(el->get_intrinsic_min_size().height,
                                height.calc_percent(percentage_base.value) + el->render_offset_height());
        } else
        {
            // The content height at the used cross width accounts for grid rows, wrapping
            // and collapsed margins, unlike the context-free intrinsic height estimate.
            min_size = el->height();
        }
    } else if(intrinsic_max_height)
    {
        min_size = el->css().get_min_height().calc_percent(self_size.height) + el->render_offset_height();
    } else
    {
        min_size = std::min(el->get_intrinsic_min_size().height,
                            el->css().get_min_height().calc_percent(self_size.height) + el->render_offset_height());
    }
    if(intrinsic_max_height && el->css().get_min_height().is_auto_or_none())
    {
        min_size = std::min(min_size, pixel_t(max_size));
    } else if((intrinsic_min_height || intrinsic_max_height) && !max_size.is_default() && pixel_t(max_size) < min_size)
    {
        max_size = min_size;
    }

    if(flex_basis_predefined)
    {
        if(predef == flex_basis_auto && height_is_auto)
        {
            predef = flex_basis_fit_content;
        }
        switch(predef)
        {
        case flex_basis_auto:
            if(is_table)
            {
                // The rendered height of a table also contains the captions and the table's minimum
                // content height, so it must not turn the height property into an extra min-size.
                base_size = table_box_size(height.calc_percent(percentage_base.value)) + captions_height;
            } else
            {
                base_size = height.calc_percent(percentage_base.value) + el->render_offset_height();
                if(base_size < content_height)
                {
                    base_size = content_height;
                }
            }
            break;
        case flex_basis_content:
        case flex_basis_max_content:
        case flex_basis_fit_content:
            base_size = content_height + el->content_offset_height();
            break;
        case flex_basis_min_content:
            base_size = is_table ? min_size + captions_height : min_size;
            break;
        default:
            base_size = is_table ? min_size + captions_height : min_size;
        }
    } else
    {
        if(el->css().get_flex_basis().has_percentage())
        {
            if(self_size.height.type == containing_block_context::cbc_value_type_absolute &&
               !self_size.height_indefinite)
            {
                const pixel_t basis = el->css().get_flex_basis().calc_percent(self_size.height);
                base_size = is_table ? table_box_size(basis) + captions_height : basis + el->render_offset_height();
            } else
            {
                base_size = content_height;
            }
        } else
        {
            const pixel_t basis = el->css().get_flex_basis().val();
            base_size = is_table ? table_box_size(basis) + captions_height : basis + el->render_offset_height();
        }
    }

    scaled_flex_shrink_factor = (base_size - el->render_offset_height()) * pixel_t(shrink);
}

void litehtml::flex_item_column_direction::apply_main_auto_margins()
{
    // apply auto margins to item
    if(!auto_margin_main_start.is_default())
    {
        el->get_margins().top  = auto_margin_main_start;
        el->pos().y           += auto_margin_main_start;
    }
    if(!auto_margin_main_end.is_default())
    {
        el->get_margins().bottom = auto_margin_main_end;
    }
}

bool litehtml::flex_item_column_direction::apply_cross_auto_margins(const flex_line& ln)
{
    if(!auto_margin_cross_end && !auto_margin_cross_start)
    {
        return false;
    }

    const pixel_t free_space = ln.cross_size - el->width();
    if(free_space > 0_px)
    {
        const int     count  = static_cast<int>(auto_margin_cross_start) + static_cast<int>(auto_margin_cross_end);
        const pixel_t margin = free_space / count;
        if(auto_margin_cross_start)
        {
            el->get_margins().left = margin;
        }
        if(auto_margin_cross_end)
        {
            el->get_margins().right = margin;
        }
    } else if(ln.reverse_cross)
    {
        // Overflow is absorbed by the cross-end margin, even when it was not auto.
        el->get_margins().left += free_space;
    } else
    {
        el->get_margins().right += free_space;
    }
    set_cross_position(ln.cross_start);
    return true;
}

void litehtml::flex_item_column_direction::set_main_position(pixel_t pos)
{
    el->pos().y = pos + el->content_offset_top();
}

void litehtml::flex_item_column_direction::set_cross_position(pixel_t pos)
{
    el->pos().x = pos + el->content_offset_left();
}

void litehtml::flex_item_column_direction::apply_main_size(const containing_block_context& self_size,
                                                           formatting_context*             fmt_ctx)
{
    // Non-stretch alignments don't re-render, so the item would keep its pre-flex height.
    if(el->height() != main_size)
    {
        auto size_mode = containing_block_context::size_mode_exact_width |
                         containing_block_context::size_mode_exact_height;
        if(!main_size_definite)
        {
            size_mode |= containing_block_context::size_mode_indefinite_height;
        }
        if(is_stretched_replaced_width())
        {
            size_mode |= containing_block_context::size_mode_alignment_stretch;
        }
        render(0_px, 0_px,
               self_size.new_width_height(el->width() - el->content_offset_width() + el->box_sizing_width(),
                                          main_size - el->content_offset_height() + el->box_sizing_height(),
                                          size_mode),
               fmt_ctx);
    }
}

void litehtml::flex_item_column_direction::align_stretch(flex_line& ln, const containing_block_context& self_size,
                                                         formatting_context* fmt_ctx)
{
    /// MAIN:  Y
    /// CROSS: X
    // Already rendered at the final size by the line or apply_main_size.
    if(el->width() == ln.cross_size && el->height() == main_size)
    {
        set_cross_position(ln.cross_start);
        return;
    }
    const uint32_t indefinite_height =
        main_size_definite ? 0 : containing_block_context::size_mode_indefinite_height;
    if(!el->css().get_width().is_auto_or_none())
    {
        render(ln.cross_start, el->pos().y - el->content_offset_top(),
               self_size.new_width_height(ln.cross_size - el->content_offset_width() + el->box_sizing_width(),
                                          main_size - el->content_offset_height() + el->box_sizing_height(),
                                          containing_block_context::size_mode_exact_height | indefinite_height),
               fmt_ctx);
    } else
    {
        auto size_mode = containing_block_context::size_mode_exact_width |
                         containing_block_context::size_mode_exact_height | indefinite_height;
        if(is_stretched_replaced_width())
        {
            size_mode |= containing_block_context::size_mode_alignment_stretch;
        }
        render(ln.cross_start, el->pos().y - el->content_offset_top(),
               self_size.new_width_height(
                   std::max(0_px, ln.cross_size - el->content_offset_width() + el->box_sizing_width()),
                   main_size - el->content_offset_height() + el->box_sizing_height(), size_mode),
               fmt_ctx);
    }
    /// Apply auto margins after rendering
    apply_main_auto_margins();
    if(ln.reverse_cross)
    {
        set_cross_position(ln.cross_start + ln.cross_size - get_el_cross_size());
    }
}

void litehtml::flex_item_column_direction::align_baseline(litehtml::flex_line& ln,
                                                          const containing_block_context& /*self_size*/,
                                                          formatting_context* /*fmt_ctx*/)
{
    const pixel_t group_border_left = (align & flex_align_items_last) ? ln.last_baseline_left : ln.first_baseline_left;
    set_cross_position(group_border_left - el->get_margins().left);
}

litehtml::pixel_t litehtml::flex_item_column_direction::get_el_main_size()
{
    return el->height();
}

litehtml::pixel_t litehtml::flex_item_column_direction::get_el_cross_size()
{
    return el->width();
}
