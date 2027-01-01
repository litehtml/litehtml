#include "render_item.h"
#include "css_values.h"
#include "document.h"
#include "document_container.h"
#include "perf.h"
#include "types.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <typeinfo>

namespace
{
    // CSS 2.1 17.2: the margin properties do not apply to the internal table boxes.
    bool margins_apply(const litehtml::css_properties& style)
    {
        return !litehtml::is_one_of(style.get_display(), litehtml::display_table_cell, litehtml::display_table_row,
                                    litehtml::display_table_row_group, litehtml::display_table_header_group,
                                    litehtml::display_table_footer_group, litehtml::display_table_column,
                                    litehtml::display_table_column_group);
    }

    // CSS 2.1 8.3: vertical margins do not apply to non-replaced inline elements.
    bool vertical_margins_apply(const litehtml::css_properties& style, bool is_replaced)
    {
        return margins_apply(style) && (style.get_display() != litehtml::display_inline || is_replaced);
    }

    // The table paints its internal boxes (cells, rows, columns and captions) itself instead of
    // going through the generic draw traversal, so an opacity layer cannot wrap them. They must not
    // become stacking contexts either, or their positioned descendants would be unreachable in the
    // positioned pass.
    bool supports_atomic_painting(const litehtml::css_properties& style)
    {
        return !litehtml::is_one_of(style.get_display(), litehtml::display_table_cell, litehtml::display_table_row,
                                    litehtml::display_table_row_group, litehtml::display_table_header_group,
                                    litehtml::display_table_footer_group, litehtml::display_table_column,
                                    litehtml::display_table_column_group, litehtml::display_table_caption);
    }
} // namespace

// Draws the element's own boxes and, when it establishes a stacking context, everything it
// paints as one atomic unit. An element with opacity less than 1 is drawn into an isolated
// container layer that is composited with that opacity afterwards
// (https://drafts.csswg.org/css-color-4/#propdef-opacity). An element with a mask is drawn into
// an isolated layer that is composited through the mask (https://drafts.csswg.org/css-masking-1/).
// Masking is applied before opacity, as required by the compositing order. An element with a
// mix-blend-mode is drawn into an isolated layer blended with what is below it, after its
// opacity (https://drafts.fxtf.org/compositing-1/#mix-blend-mode).
void litehtml::draw_element_layer(const std::shared_ptr<litehtml::render_item>& el, litehtml::uint_ptr hdc,
                                  litehtml::pixel_t x, litehtml::pixel_t y, const litehtml::position* clip,
                                  const litehtml::clipping* draw_clipping, const litehtml::clipping* cur_clipping,
                                  const litehtml::clipping* abs_clipping, const litehtml::clipping* fixed_clipping)
{
    const float                   opacity   = el->src_el()->css().get_opacity();
    litehtml::document::ptr       doc       = el->src_el()->get_document();
    litehtml::document_container* container = doc->container();
    const bool                    layer     = opacity < 1.0f && el->creates_stacking_context();
    const litehtml::mask&         mask      = el->src_el()->css().get_mask();
    const bool                    masked    = !mask.is_empty() && el->creates_stacking_context();
    const litehtml::mix_blend_mode blend     = el->src_el()->css().get_mix_blend_mode();
    const bool blended = blend != litehtml::mix_blend_mode_normal && el->creates_stacking_context();
    litehtml::transform_matrix     xform{};
    const bool transformed =
        el->has_paint_transform() && el->creates_stacking_context() && el->compute_paint_transform(x, y, xform);

    if(transformed)
    {
        container->push_transform(hdc, xform);
        doc->enter_paint_transform();
    }
    if(blended)
    {
        container->push_blend(hdc, blend);
    }
    if(layer)
    {
        container->push_opacity(hdc, opacity);
    }
    if(masked)
    {
        std::vector<litehtml::mask_layer> layers;
        litehtml::position                pos  = el->pos();
        pos.x                                 += x;
        pos.y                                 += y;
        mask.get_layers(pos, el->src_el().get(), el, layers);
        container->push_mask(hdc, layers);
    }
    const litehtml::position* draw_clip = transformed ? nullptr : clip;
    if(el->is_visible())
    {
        el->src_el()->draw(hdc, x, y, draw_clip, draw_clipping, el);
        el->src_el()->draw_outline(hdc, x, y, draw_clip, draw_clipping, el);
    }
    // A hidden box still paints descendants that restore visibility, inside the same layer.
    el->draw_stacking_context(hdc, x, y, draw_clip, el->creates_stacking_context(), cur_clipping, abs_clipping,
                              fixed_clipping);
    if(masked)
    {
        container->pop_mask(hdc);
    }
    if(layer)
    {
        container->pop_opacity(hdc);
    }
    if(blended)
    {
        container->pop_blend(hdc);
    }
    if(transformed)
    {
        container->pop_transform(hdc);
        doc->exit_paint_transform();
    }
}

litehtml::render_item::render_item(std::shared_ptr<element> _src_el) :
    m_element(std::move(_src_el))
{
    document::ptr doc = src_el()->get_document();
    auto          fm  = css().get_font_metrics();

    if(margins_apply(css()))
    {
        m_margins.left  = doc->to_pixels(src_el()->css().get_margins().left, fm, 0_px);
        m_margins.right = doc->to_pixels(src_el()->css().get_margins().right, fm, 0_px);
        if(vertical_margins_apply(css(), src_el()->is_replaced()))
        {
            m_margins.top    = doc->to_pixels(src_el()->css().get_margins().top, fm, 0_px);
            m_margins.bottom = doc->to_pixels(src_el()->css().get_margins().bottom, fm, 0_px);
        }
    }

    m_padding.left   = doc->to_pixels(src_el()->css().get_padding().left, fm, 0_px);
    m_padding.right  = doc->to_pixels(src_el()->css().get_padding().right, fm, 0_px);
    m_padding.top    = doc->to_pixels(src_el()->css().get_padding().top, fm, 0_px);
    m_padding.bottom = doc->to_pixels(src_el()->css().get_padding().bottom, fm, 0_px);

    m_borders.left   = doc->to_pixels(src_el()->css().get_borders().left.width, fm, 0_px);
    m_borders.right  = doc->to_pixels(src_el()->css().get_borders().right.width, fm, 0_px);
    m_borders.top    = doc->to_pixels(src_el()->css().get_borders().top.width, fm, 0_px);
    m_borders.bottom = doc->to_pixels(src_el()->css().get_borders().bottom.width, fm, 0_px);
    reset_margin_collapse();
}

litehtml::borders litehtml::render_item::css_styled_borders() const
{
    const auto&   css_borders = src_el()->css().get_borders();
    const auto    fm          = css().get_font_metrics();
    document::ptr doc         = src_el()->get_document();

    borders ret;
    ret.left.width   = doc->to_pixels(css_borders.left.width, fm, 0_px);
    ret.left.style   = css_borders.left.style;
    ret.left.color   = css_borders.left.color;
    ret.right.width  = doc->to_pixels(css_borders.right.width, fm, 0_px);
    ret.right.style  = css_borders.right.style;
    ret.right.color  = css_borders.right.color;
    ret.top.width    = doc->to_pixels(css_borders.top.width, fm, 0_px);
    ret.top.style    = css_borders.top.style;
    ret.top.color    = css_borders.top.color;
    ret.bottom.width = doc->to_pixels(css_borders.bottom.width, fm, 0_px);
    ret.bottom.style = css_borders.bottom.style;
    ret.bottom.color = css_borders.bottom.color;
    return ret;
}

litehtml::borders litehtml::render_item::get_styled_borders() const
{
    const auto& css_borders = src_el()->css().get_borders();

    borders ret;
    ret.left.width   = m_borders.left;
    ret.left.style   = css_borders.left.style;
    ret.left.color   = css_borders.left.color;
    ret.right.width  = m_borders.right;
    ret.right.style  = css_borders.right.style;
    ret.right.color  = css_borders.right.color;
    ret.top.width    = m_borders.top;
    ret.top.style    = css_borders.top.style;
    ret.top.color    = css_borders.top.color;
    ret.bottom.width = m_borders.bottom;
    ret.bottom.style = css_borders.bottom.style;
    ret.bottom.color = css_borders.bottom.color;
    return ret;
}

void litehtml::render_item::update_height_dependency(uint64_t generation)
{
    // Flex measurement can reuse a natural height only when making it definite cannot change descendants.
    // Text has no height properties of its own.
    m_height_dependent = false;
    if(src_el()->is_text())
    {
        return;
    }
    const auto& style = css();
    const bool  flex  = is_one_of(style.get_display(), display_flex, display_inline_flex);
    // A multi-column container's layout depends on whether its height is definite: it changes the
    // used column height and how much content flows into each column.
    // Intrinsic min/max-height constraints depend on content and width, not on whether height is
    // definite, so only percentage/intrinsic height properties make the layout height-dependent.
    m_height_dependent = style.is_multicol_container() || style.get_height().has_percentage() ||
                         style.get_min_height().has_percentage() || style.get_max_height().has_percentage() ||
                         style.get_height().is_intrinsic_sizing() || style.get_row_gap().has_percentage() ||
                         style.get_offsets().top.has_percentage() || style.get_offsets().bottom.has_percentage() ||
                         is_one_of(style.get_display(), display_grid, display_inline_grid) ||
                         (flex && style.get_flex_wrap() != flex_wrap_nowrap);
    if(m_height_dependent)
    {
        return;
    }
    const bool column =
        flex && is_one_of(style.get_flex_direction(), flex_direction_column, flex_direction_column_reverse);
    for(const auto& child : m_children)
    {
        if(!child->height_dependent(generation) && !column)
        {
            continue;
        }
        const auto& child_style = child->css();
        // Positioned descendants get their final containing block in render_positioned().
        if(is_one_of(child_style.get_position(), element_position_absolute, element_position_fixed))
        {
            continue;
        }
        if(column && child_style.get_flex_basis().has_percentage())
        {
            m_height_dependent = true;
            return;
        }
        if(!child->height_dependent(generation))
        {
            continue;
        }
        const auto& child_height = child_style.get_height();
        const bool  fixed_height =
            !child_height.is_predefined() && !child_height.has_percentage() && !child_height.is_intrinsic_sizing() &&
            !child_style.get_min_height().has_percentage() && !child_style.get_max_height().has_percentage() &&
            !child_style.get_min_height().is_intrinsic_sizing() &&
            !child_style.get_max_height().is_intrinsic_sizing() && !child_style.get_offsets().top.has_percentage() &&
            !child_style.get_offsets().bottom.has_percentage();
        if(!fixed_height)
        {
            m_height_dependent = true;
            return;
        }
    }
}

void litehtml::render_item::invalidate_intrinsic_sizes() const
{
    if(const document::ptr doc = src_el()->get_document())
    {
        doc->invalidate_layout_cache();
    }
}

void litehtml::render_item::update_intrinsic_size()
{
    m_intrinsic_max_size.width  = 0_px;
    m_intrinsic_max_size.height = 0_px;
    m_intrinsic_min_size.width  = 0_px;
    m_intrinsic_min_size.height = 0_px;

    // Update intrisict size for all children first
    std::for_each(m_children.begin(), m_children.end(),
                  [](const std::shared_ptr<render_item>& el) { el->update_intrinsic_size(); });

    document::ptr doc = src_el()->get_document();
    auto          fm  = css().get_font_metrics();

    // Collect the layout features the post-layout passes depend on while the whole tree is visited.
    doc->note_layout_features(css());

    // Calculate outlines for this element first, because it is needed for intrisict size calculation
    // Percent based outlines should be calculated to the zero
    calc_outlines(0_px);
    calc_intrinsic_size();
    // Replaced elements store the same outer intrinsic size as the other render items, so only the
    // text has a content-only intrinsic size.
    const auto intrinsic_offset   = src_el()->is_text() ? 0_px : content_offset_width();
    m_intrinsic_content_min_width = std::max(0_px, m_intrinsic_min_size.width - intrinsic_offset);
    m_intrinsic_content_max_width =
        std::max(m_intrinsic_content_min_width, m_intrinsic_max_size.width - intrinsic_offset);

    // Flex items have their intrisict size calculated based on the flex container, so we skip this step for them
    // We also skip this step for text elements, because they have their intrisict size calculated based on the text
    // content
    if(!src_el()->is_text() && !src_el()->is_flex_item())
    {
        const auto& width = css().get_width();
        const bool  fixed_intrinsic_width =
            width.is_intrinsic_sizing() && width.predef() != sizing_fit_content && !width.has_percentage() &&
            (!is_one_of(css().get_display(), display_inline, display_inline_text) || src_el()->is_replaced());
        if(fixed_intrinsic_width)
        {
            const auto used_width      = resolve_intrinsic_width(width, 0_px) + render_offset_width();
            m_intrinsic_max_size.width = m_intrinsic_min_size.width = used_width;
        } else if(!width.is_predefined() && !width.has_percentage())
        {
            auto w = doc->to_pixels(css().get_width(), fm, 0_px);
            if(css().get_display() == display_table_cell)
            {
                // The specified width is the cell's content width; the padding and the borders are
                // added to it (CSS 2.1 17.5.2 and the row-width equation of 17.6.2).
                if(!css().get_max_width().is_intrinsic_sizing() ||
                   w <= resolve_intrinsic_width(css().get_max_width(), 0_px))
                {
                    m_intrinsic_max_size.width = m_intrinsic_min_size.width =
                        std::max(w + render_offset_width(), m_intrinsic_min_size.width);
                }
            } else if(is_one_of(css().get_display(), display_table, display_inline_table))
            {
                // The used width of a table is the greater of its 'width' and the minimum width its
                // columns require (CSS 2.1 17.5.2.2), so its contents can widen it past 'width'.
                m_intrinsic_max_size.width = m_intrinsic_min_size.width =
                    std::max(std::max(w, box_sizing_width()) + render_offset_width(), m_intrinsic_min_size.width);
            } else
            {
                // If width is defined and not percentage, then we can set the intrisict size to that value
                m_intrinsic_max_size.width = std::max(w, box_sizing_width()) + render_offset_width();
                // A cyclic percentage max-width keeps replaced elements compressible despite a specified width.
                const auto& max_width = css().get_max_width();
                if(!src_el()->is_replaced() || max_width.is_predefined() || !max_width.has_percentage())
                {
                    m_intrinsic_min_size.width = m_intrinsic_max_size.width;
                }
            }
        } else if(!width.is_intrinsic_sizing() && is_scrollable_overflow(css().get_overflow_x()) &&
                  !is_one_of(css().get_display(), display_table_cell, display_table))
        {
            m_intrinsic_min_size.width = content_offset_width();
        }

        if(!css().get_height().is_predefined() && !css().get_height().has_percentage())
        {
            auto h =
                std::max(doc->to_pixels(css().get_height(), fm, 0_px), box_sizing_height()) + render_offset_height();
            if(css().get_display() == display_table_cell)
            {
                m_intrinsic_max_size.height = m_intrinsic_min_size.height = std::max(h, m_intrinsic_min_size.height);
            } else
            {
                // If height is defined and not percentage, then we can set the intrisict size to that value
                m_intrinsic_max_size.height = m_intrinsic_min_size.height = h;
            }
        }
    }

    // Clamp the intrisict size to the min/max width properties if they are defined and not percentage
    // Skipping this for inline elements, because they are not affected by min/max width properties
    if(!is_one_of(css().get_display(), display_inline_text, display_inline))
    {
        if(!css().get_max_width().is_predefined() && !css().get_max_width().has_percentage())
        {
            m_intrinsic_max_size.width = std::min(
                m_intrinsic_max_size.width,
                std::max(doc->to_pixels(css().get_max_width(), fm, 0_px), box_sizing_width()) + render_offset_width());
            // A table can't be narrower than its minimum content width.
            if(css().get_display() == display_table)
            {
                m_intrinsic_max_size.width = std::max(m_intrinsic_max_size.width, m_intrinsic_min_size.width);
            }
        }
        if(!css().get_max_height().is_predefined() && !css().get_max_height().has_percentage())
        {
            m_intrinsic_max_size.height =
                std::min(m_intrinsic_max_size.height,
                         std::max(doc->to_pixels(css().get_max_height(), fm, 0_px), box_sizing_height()) +
                             render_offset_height());
        }

        if(!css().get_min_width().is_predefined() && !css().get_min_width().has_percentage())
        {
            const auto min_width =
                std::max(doc->to_pixels(css().get_min_width(), fm, 0_px), box_sizing_width()) + render_offset_width();
            m_intrinsic_min_size.width = std::max(m_intrinsic_min_size.width, min_width);
            m_intrinsic_max_size.width = std::max(m_intrinsic_max_size.width, min_width);
        }
        if(!css().get_min_height().is_predefined() && !css().get_min_height().has_percentage())
        {
            const auto min_height = std::max(doc->to_pixels(css().get_min_height(), fm, 0_px), box_sizing_height()) +
                                    render_offset_height();
            m_intrinsic_min_size.height = std::max(m_intrinsic_min_size.height, min_height);
            m_intrinsic_max_size.height = std::max(m_intrinsic_max_size.height, min_height);
        }

        if(css().get_display() != display_table_cell &&
           (css().get_min_width().is_intrinsic_sizing() || css().get_max_width().is_intrinsic_sizing()))
        {
            const auto known_limit = [&](const css_length& value) -> std::optional<pixel_t> {
                if(value.is_intrinsic_sizing())
                {
                    if(value.predef() == sizing_fit_content || value.has_percentage())
                    {
                        return std::nullopt;
                    }
                    return resolve_intrinsic_width(value, 0_px) + render_offset_width();
                }
                if(!value.is_predefined() && !value.has_percentage())
                {
                    return doc->to_pixels(value, fm, 0_px) + render_offset_width();
                }
                return std::nullopt;
            };
            if(const auto maximum = known_limit(css().get_max_width()))
            {
                m_intrinsic_min_size.width = std::min(m_intrinsic_min_size.width, *maximum);
                m_intrinsic_max_size.width = std::min(m_intrinsic_max_size.width, *maximum);
            }
            if(const auto minimum = known_limit(css().get_min_width()))
            {
                m_intrinsic_min_size.width = std::max(m_intrinsic_min_size.width, *minimum);
                m_intrinsic_max_size.width = std::max(m_intrinsic_max_size.width, *minimum);
            }
        }
    }

    // Finally, make sure that the min width is not greater than the max width
    if(m_intrinsic_min_size.width > m_intrinsic_max_size.width)
    {
        m_intrinsic_min_size.width = m_intrinsic_max_size.width;
    }
}

litehtml::pixel_t litehtml::render_item::resolve_intrinsic_width(const css_length& value, pixel_t available_width) const
{
    const auto minimum = m_intrinsic_content_min_width + box_sizing_width();
    const auto maximum = std::max(minimum, m_intrinsic_content_max_width + box_sizing_width());
    switch(value.predef())
    {
    case sizing_min_content:
        return minimum;
    case sizing_max_content:
        return maximum;
    case sizing_fit_content_function:
        if(const auto* argument = value.fit_content_argument())
        {
            const auto limit =
                src_el()->get_document()->to_pixels(*argument, css().get_font_metrics(), available_width);
            return std::min(maximum, std::max(minimum, limit));
        }
        [[fallthrough]];
    // Fall through to sizing_fit_content if no argument is provided
    case sizing_fit_content:
    default:
        return std::min(maximum, std::max(minimum, available_width - render_offset_width()));
    }
}

namespace
{
    bool same_layout_input(const litehtml::containing_block_context& a, const litehtml::containing_block_context& b)
    {
        const auto same = [](const litehtml::containing_block_context::typed_pixel& l,
                             const litehtml::containing_block_context::typed_pixel& r) {
            return l.type == r.type && l.value == r.value;
        };
        return same(a.width, b.width) && same(a.render_width, b.render_width) &&
               a.unclamped_render_width == b.unclamped_render_width && same(a.min_width, b.min_width) &&
               same(a.max_width, b.max_width) && same(a.height, b.height) && same(a.min_height, b.min_height) &&
               same(a.max_height, b.max_height) && same(a.quirks_height, b.quirks_height) &&
               a.height_indefinite == b.height_indefinite && a.context_idx == b.context_idx &&
               a.size_mode == b.size_mode && a.outline_percentage_width == b.outline_percentage_width;
    }
} // namespace

litehtml::pixel_t litehtml::render_item::render(pixel_t x, pixel_t y,
                                                const containing_block_context& containing_block_size,
                                                formatting_context* fmt_ctx, bool second_pass)
{
    // Remember the inputs so the item can be laid out again in place after a style change.
    m_cb_context    = containing_block_size;
    m_render_origin = position(x, y, 0_px, 0_px);
    m_outer_floats  = fmt_ctx && fmt_ctx->has_floats();

    if(src_el()->is_block_formatting_context() || (fmt_ctx == nullptr))
    {
        const uint64_t generation = src_el()->get_document()->layout_generation();
        for(int i = 0; m_layout_cache && i < layout_entries_count && generation != 0; i++)
        {
            layout_entry& entry = m_layout_cache->entries[i];
            if(entry.generation == generation && entry.second_pass == second_pass &&
               same_layout_input(entry.size, containing_block_size))
            {
                m_pos                     = entry.pos;
                m_pos.x                  += x;
                m_pos.y                  += y;
                m_margins                 = entry.margin_box;
                m_top_margin_collapse     = entry.top_margin_collapse;
                m_bottom_margin_collapse  = entry.bottom_margin_collapse;
                m_padding                 = entry.padding_box;
                m_borders                 = entry.border_box;
                entry.last_use           = ++m_layout_cache->tick;
                m_layout_cache->used  = i;
                m_layout_stale        = i != m_layout_cache->current;
                if(m_layout_stale)
                {
                    mark_stale_subtree();
                }
                return entry.result;
            }
        }
        return execute_render(x, y, containing_block_size, second_pass, generation, -1);
    }

    if(m_layout_cache)
    {
        m_layout_cache->current = m_layout_cache->used = -1;
    }
    m_layout_stale = false;

    calc_outlines(containing_block_size.outline_width());

    m_pos.clear();
    m_pos.move_to(x, y);

    pixel_t content_left = content_offset_left();
    pixel_t content_top  = content_offset_top();

    m_pos.x += content_left;
    m_pos.y += content_top;

    fmt_ctx->push_position(x + content_left, y + content_top);
    auto ret = _render(x, y, containing_block_size, fmt_ctx, second_pass);
    fmt_ctx->pop_position(x + content_left, y + content_top);
    return ret;
}

litehtml::pixel_t litehtml::render_item::execute_render(pixel_t x, pixel_t y,
                                                        const containing_block_context& containing_block_size,
                                                        bool second_pass, uint64_t generation, int slot)
{
    if(m_layout_cache)
    {
        m_layout_cache->current = m_layout_cache->used = -1;
    }
    m_layout_stale = false;

    calc_outlines(containing_block_size.outline_width());

    m_pos.clear();
    m_pos.move_to(x, y);
    m_pos.x += content_offset_left();
    m_pos.y += content_offset_top();

    LITEHTML_PERF_COUNT("layout: block layouts");
    formatting_context fmt;
    auto               ret = _render(x, y, containing_block_size, &fmt, second_pass);
    fmt.apply_relative_shift(containing_block_size);

    if(generation != 0)
    {
        if(!m_layout_cache)
        {
            m_layout_cache = std::make_unique<layout_cache>();
        }
        auto& cache = *m_layout_cache;
        if(slot < 0)
        {
            // Take a free entry or the least recently used one.
            for(int i = 0; i < layout_entries_count; i++)
            {
                if(cache.entries[i].generation != generation)
                {
                    slot = i;
                    break;
                }
                if(slot < 0 || cache.entries[i].last_use < cache.entries[slot].last_use)
                {
                    slot = i;
                }
            }
        }
        layout_entry& entry  = cache.entries[slot];
        entry.generation     = generation;
        entry.last_use       = ++cache.tick;
        entry.size           = containing_block_size;
        entry.second_pass    = second_pass;
        entry.pos            = m_pos;
        entry.pos.x         -= x;
        entry.pos.y         -= y;
        entry.margin_box              = m_margins;
        entry.top_margin_collapse     = m_top_margin_collapse;
        entry.bottom_margin_collapse  = m_bottom_margin_collapse;
        entry.padding_box             = m_padding;
        entry.border_box              = m_borders;
        entry.result         = ret;
        cache.current = cache.used = slot;
    }
    return ret;
}

void litehtml::render_item::ensure_layout()
{
    if(!m_layout_stale)
    {
        return;
    }
    LITEHTML_PERF_COUNT("layout: stale re-layouts");
    const int           slot  = m_layout_cache->used;
    const layout_entry& entry = m_layout_cache->entries[slot];
    // Restore the item's own box afterwards: the parent may have moved or resized it.
    const position                 pos          = m_pos;
    const margins                  margin       = m_margins;
    const collapsed_margin         top_margin   = m_top_margin_collapse;
    const collapsed_margin         bottom_margin = m_bottom_margin_collapse;
    const margins                  padding      = m_padding;
    const margins                  border       = m_borders;
    const containing_block_context size         = entry.size;
    execute_render(0_px, 0_px, size, entry.second_pass, entry.generation, slot);
    m_pos                     = pos;
    m_margins                 = margin;
    m_top_margin_collapse     = top_margin;
    m_bottom_margin_collapse  = bottom_margin;
    m_padding                 = padding;
    m_borders                 = border;
}

void litehtml::render_item::mark_stale_subtree()
{
    for(render_item* item = this; item && !item->m_stale_subtree;)
    {
        item->m_stale_subtree = true;
        item                  = item->m_parent.lock().get();
    }
}

void litehtml::render_item::ensure_layout_tree()
{
    if(!m_stale_subtree)
    {
        return;
    }
    m_stale_subtree = false;
    ensure_layout();
    for(const auto& el : m_children)
    {
        el->ensure_layout_tree();
    }
}

std::optional<litehtml::pixel_t> litehtml::render_item::get_first_in_flow_baseline()
{
    ensure_layout();
    for(const auto& child : m_children)
    {
        const auto& style = child->css();
        if(style.get_display() == display_none || style.get_float() != float_none ||
           is_one_of(style.get_position(), element_position_absolute, element_position_fixed))
        {
            continue;
        }
        if(const auto baseline = child->get_first_in_flow_baseline())
        {
            return content_offset_top() + child->top() + *baseline;
        }
    }
    return std::nullopt;
}

bool litehtml::render_item::has_definite_size() const
{
    const auto& style = css();
    if(style.get_width().is_intrinsic_sizing() || style.get_height().is_intrinsic_sizing())
    {
        return false;
    }
    // Only boxes whose width and height come from CSS can be definite. An inline, table-internal
    // or otherwise content-sized box cannot be laid out again on its own.
    if(!src_el()->is_block_box() && !src_el()->is_block_formatting_context() && !src_el()->is_replaced())
    {
        return false;
    }
    const containing_block_context self_size = calculate_containing_block_context(m_cb_context);
    const auto                     definite  = [](const containing_block_context::typed_pixel& value,
                                                  const containing_block_context::typed_pixel& base) {
        return value.type == containing_block_context::cbc_value_type_absolute ||
               (value.type == containing_block_context::cbc_value_type_percentage &&
                base.type == containing_block_context::cbc_value_type_absolute);
    };
    return !self_size.height_indefinite && definite(self_size.width, m_cb_context.width) &&
           definite(self_size.height, m_cb_context.height);
}

void litehtml::render_item::calc_outlines(pixel_t parent_width)
{
    if(!ignores_padding())
    {
        m_padding.left  = m_element->css().get_padding().left.calc_percent(parent_width);
        m_padding.right = m_element->css().get_padding().right.calc_percent(parent_width);
    }

    if(!m_borders_overridden)
    {
        m_borders.left   = m_element->css().get_borders().left.width.calc_percent(parent_width);
        m_borders.right  = m_element->css().get_borders().right.width.calc_percent(parent_width);
        m_borders.top    = m_element->css().get_borders().top.width.calc_percent(parent_width);
        m_borders.bottom = m_element->css().get_borders().bottom.width.calc_percent(parent_width);
    }

    if(margins_apply(m_element->css()))
    {
        m_margins.left  = m_element->css().get_margins().left.calc_percent(parent_width);
        m_margins.right = m_element->css().get_margins().right.calc_percent(parent_width);

        if(vertical_margins_apply(m_element->css(), src_el()->is_replaced()))
        {
            m_margins.top    = m_element->css().get_margins().top.calc_percent(parent_width);
            m_margins.bottom = m_element->css().get_margins().bottom.calc_percent(parent_width);
        } else
        {
            m_margins.top = m_margins.bottom = 0_px;
        }
    }

    if(!ignores_padding())
    {
        m_padding.top    = m_element->css().get_padding().top.calc_percent(parent_width);
        m_padding.bottom = m_element->css().get_padding().bottom.calc_percent(parent_width);
    } else
    {
        m_padding = margins();
    }
    reset_margin_collapse();
}

litehtml::pixel_t litehtml::render_item::calc_auto_margins(pixel_t parent_width, bool containing_block_rtl)
{
    if(is_one_of(css().get_display(), display_block, display_table, display_flex, display_grid) &&
       src_el()->css().get_position() != element_position_absolute && src_el()->css().get_float() == float_none)
    {
        if(src_el()->css().get_margins().left.is_predefined() && src_el()->css().get_margins().right.is_predefined())
        {
            pixel_t el_width = m_pos.width + m_borders.left + m_borders.right + m_padding.left + m_padding.right;
            if(el_width <= parent_width)
            {
                m_margins.left  = (parent_width - el_width) / 2_px;
                m_margins.right = (parent_width - el_width) - m_margins.left;
            } else
            {
                m_margins.left  = 0;
                m_margins.right = 0;
            }
            return m_margins.left;
        }
        if(src_el()->css().get_margins().left.is_predefined() && !src_el()->css().get_margins().right.is_predefined())
        {
            pixel_t el_width =
                m_pos.width + m_borders.left + m_borders.right + m_padding.left + m_padding.right + m_margins.right;
            m_margins.left = parent_width - el_width;
            m_margins.left = std::max<pixel_t>(m_margins.left, 0_px);
            return m_margins.left;
        }
        if(!src_el()->css().get_margins().left.is_predefined() && src_el()->css().get_margins().right.is_predefined())
        {
            pixel_t el_width =
                m_pos.width + m_borders.left + m_borders.right + m_padding.left + m_padding.right + m_margins.left;
            m_margins.right = parent_width - el_width;
            m_margins.right = std::max<pixel_t>(m_margins.right, 0_px);
        } else if(containing_block_rtl)
        {
            // CSS 2.1 10.3.3: in RTL an over-constrained block ignores margin-left and solves for it.
            pixel_t el_width = m_pos.width + m_borders.left + m_borders.right + m_padding.left + m_padding.right +
                               m_margins.right;
            pixel_t new_left = parent_width - el_width;
            pixel_t delta    = new_left - m_margins.left;
            m_margins.left   = new_left;
            return delta;
        }
    }
    return 0_px;
}

void litehtml::render_item::apply_relative_shift(const containing_block_context& containing_block_size)
{
    apply_relative_shift(relative_shift(containing_block_size));
}

void litehtml::render_item::apply_relative_shift(const position& shift)
{
    m_pos.x += shift.x;
    m_pos.y += shift.y;
}

namespace
{
    litehtml::position calculate_relative_shift(const litehtml::element& el,
                                                const litehtml::containing_block_context& containing_block_size,
                                                bool rtl)
    {
        litehtml::position shift;
        if(el.css().get_position() == litehtml::element_position_relative)
        {
            const litehtml::css_offsets offsets = el.css().get_offsets();
            if(!offsets.right.is_predefined() && (offsets.left.is_predefined() || rtl))
            {
                shift.x = -offsets.right.calc_percent(containing_block_size.width);
            } else if(!offsets.left.is_predefined())
            {
                shift.x = offsets.left.calc_percent(containing_block_size.width);
            }
            if(!offsets.top.is_predefined())
            {
                shift.y = offsets.top.calc_percent(containing_block_size.height);
            } else if(!offsets.bottom.is_predefined())
            {
                shift.y = -offsets.bottom.calc_percent(containing_block_size.height);
            }
        }
        return shift;
    }
} // namespace

litehtml::position litehtml::render_item::relative_shift(const containing_block_context& containing_block_size) const
{
    const auto containing_block = parent();
    const bool rtl              = containing_block && containing_block->css().get_direction() == css_direction_rtl;
    return calculate_relative_shift(*src_el(), containing_block_size, rtl);
}

litehtml::position litehtml::render_item::split_inline_ancestor_relative_shift(
    const containing_block_context& containing_block_size) const
{
    position shift;
    const auto containing_block = parent();
    const bool rtl              = containing_block && containing_block->css().get_direction() == css_direction_rtl;
    for(auto el = src_el() ? src_el()->layout_parent() : nullptr;
        el && el->css().get_display() == display_inline; el = el->layout_parent())
    {
        const position ancestor_shift = calculate_relative_shift(*el, containing_block_size, rtl);
        shift.x                      += ancestor_shift.x;
        shift.y                      += ancestor_shift.y;
    }
    return shift;
}

litehtml::split_inlines_result litehtml::render_item::split_inlines()
{
    // An out-of-flow box is not part of the inline formatting context. Keep it under a positioned
    // inline ancestor, whose padding box is its containing block (CSS 2.1 9.2.1.1, 10.1), rather
    // than hoisting it out and losing that inline containing block.
    bool positioned_inline_ancestor = false;
    for(auto el = src_el(); el; el = el->parent())
    {
        if(el->is_positioned())
        {
            positioned_inline_ancestor = el->css().get_display() == display_inline;
            break;
        }
    }

    split_inlines_result ret;
    for(const auto& child : m_children)
    {
        if(child->src_el()->is_block_box() && child->src_el()->css().get_float() == float_none &&
           (child->src_el()->in_normal_flow() || !positioned_inline_ancestor))
        {
            std::get<0>(ret) = clone();
            std::get<1>(ret) = child;
            std::get<2>(ret) = clone();
            std::get<0>(ret)->set_inline_fragment_edges(has_inline_start_edge(), false);
            std::get<2>(ret)->set_inline_fragment_edges(false, has_inline_end_edge());
            std::get<0>(ret)->children().reserve(m_children.size());
            std::get<2>(ret)->children().reserve(m_children.size());

            std::get<1>(ret)->parent(std::get<0>(ret));
            std::get<2>(ret)->parent(std::get<0>(ret));

            bool found = false;
            for(const auto& ch : m_children)
            {
                if(ch == child)
                {
                    found = true;
                    continue;
                }
                if(!found)
                {
                    std::get<0>(ret)->add_child(ch);
                } else
                {
                    std::get<2>(ret)->add_child(ch);
                }
            }
            break;
        }
        // Only an inline box can be broken by a block-level descendant. An inline-block, an inline-table,
        // a replaced box and the internal table boxes are atomic: a table cell establishes its own block
        // formatting context, so a block-level box inside a cell must not split the inline boxes around
        // the table (CSS 2.1 9.2.1.1, 17.2.1).
        if(!child->children().empty() && child->src_el()->css().get_display() == display_inline)
        {
            auto child_split = child->split_inlines();
            if(std::get<0>(child_split))
            {
                std::get<0>(ret) = clone();
                std::get<1>(ret) = std::get<1>(child_split);
                std::get<2>(ret) = clone();
                std::get<0>(ret)->set_inline_fragment_edges(has_inline_start_edge(), false);
                std::get<2>(ret)->set_inline_fragment_edges(false, has_inline_end_edge());
                std::get<0>(ret)->children().reserve(m_children.size());
                std::get<2>(ret)->children().reserve(m_children.size());

                std::get<2>(ret)->parent(std::get<0>(ret));

                bool found = false;
                for(const auto& ch : m_children)
                {
                    if(ch == child)
                    {
                        found = true;
                        continue;
                    }
                    if(!found)
                    {
                        std::get<0>(ret)->add_child(ch);
                    } else
                    {
                        std::get<2>(ret)->add_child(ch);
                    }
                }
                std::get<0>(ret)->add_child(std::get<0>(child_split));
                std::get<2>(ret)->add_child(std::get<2>(child_split));
                break;
            }
        }
    }
    return ret;
}

void litehtml::render_item::render_positioned(render_type rt)
{
    position view_port;
    src_el()->get_document()->container()->get_viewport(view_port);
    render_positioned_children(*this, shared_from_this(), view_port, rt);
}

bool litehtml::render_item::has_transform() const
{
    return !css().get_transform().empty() &&
           !is_one_of(css().get_display(), display_inline, display_inline_text, display_none, display_contents) &&
           supports_atomic_painting(css());
}

bool litehtml::render_item::has_paint_transform() const
{
    if(!has_transform())
    {
        return false;
    }
    for(const auto& op : css().get_transform())
    {
        if(op.type != transform_translate)
        {
            return true;
        }
    }
    return false;
}

bool litehtml::render_item::compute_paint_transform(pixel_t x, pixel_t y, transform_matrix& out) const
{
    if(!has_paint_transform())
    {
        return false;
    }
    const pixel_t bw = m_pos.width + m_padding.width() + m_borders.width();
    const pixel_t bh = m_pos.height + m_padding.height() + m_borders.height();
    const double  bx = static_cast<double>(x + m_pos.x - m_padding.left - m_borders.left);
    const double  by = static_cast<double>(y + m_pos.y - m_padding.top - m_borders.top);

    double ox = static_cast<double>(bw) * 0.5;
    double oy = static_cast<double>(bh) * 0.5;
    const auto& origin = css().get_transform_origin();
    if(origin.size() >= 2)
    {
        ox = static_cast<double>(origin[0].calc_percent(bw));
        oy = static_cast<double>(origin[1].calc_percent(bh));
    }

    const double cx = bx + ox;
    const double cy = by + oy;
    transform_matrix cur{1.0, 0.0, 0.0, 1.0, cx, cy};

    for(const auto& op : css().get_transform())
    {
        transform_matrix step{};
        switch(op.type)
        {
        case transform_translate:
            step.x0 = static_cast<double>(op.tx.calc_percent(bw));
            step.y0 = static_cast<double>(op.ty.calc_percent(bh));
            break;
        case transform_rotate:
            {
                const double c = std::cos(op.a);
                const double s = std::sin(op.a);
                step.xx        = c;
                step.yx        = s;
                step.xy        = -s;
                step.yy        = c;
                break;
            }
        case transform_scale:
            step.xx = op.a;
            step.yy = op.b;
            break;
        case transform_skew:
            {
                const double ca = std::cos(op.a);
                const double cb = std::cos(op.b);
                if(std::abs(ca) < 1e-4 || std::abs(cb) < 1e-4)
                {
                    return false;
                }
                step.xy = std::tan(op.a);
                step.yx = std::tan(op.b);
                break;
            }
        case transform_matrix_op:
            step.xx = op.a;
            step.yx = op.b;
            step.xy = op.c;
            step.yy = op.d;
            step.x0 = op.e;
            step.y0 = op.f;
            break;
        }
        cur = transform_multiply(cur, step);
    }

    cur = transform_multiply(cur, transform_matrix{1.0, 0.0, 0.0, 1.0, -cx, -cy});
    if(!std::isfinite(cur.xx) || !std::isfinite(cur.yx) || !std::isfinite(cur.xy) || !std::isfinite(cur.yy) ||
       !std::isfinite(cur.x0) || !std::isfinite(cur.y0))
    {
        return false;
    }
    const double det = cur.xx * cur.yy - cur.xy * cur.yx;
    if(!std::isfinite(det) || std::abs(det) < 1e-6)
    {
        return false;
    }
    out = cur;
    return true;
}

int litehtml::render_item::stacking_z_index() const
{
    if(has_transform() && css().get_position() == element_position_static && !is_flex_item() && !is_grid_item())
    {
        return 0;
    }
    return css().get_z_index();
}

const std::vector<int>& litehtml::render_item::stacking_z_order()
{
    m_stacking_z_order.clear();
    m_stacking_z_order.reserve(m_stacking_contexts.size());
    for(const auto& context : m_stacking_contexts)
    {
        m_stacking_z_order.push_back(context->stacking_z_index());
    }
    std::sort(m_stacking_z_order.begin(), m_stacking_z_order.end());
    m_stacking_z_order.erase(std::unique(m_stacking_z_order.begin(), m_stacking_z_order.end()),
                             m_stacking_z_order.end());
    return m_stacking_z_order;
}

bool litehtml::render_item::is_viewport_fixed() const
{
    if(css().get_position() != element_position_fixed)
    {
        return false;
    }
    for(auto ancestor = parent(); ancestor; ancestor = ancestor->parent())
    {
        if(ancestor->has_transform())
        {
            return false;
        }
    }
    return true;
}

void litehtml::render_item::reset_translations()
{
    m_pos.x -= m_translation.width;
    m_pos.y -= m_translation.height;
    for(auto& fragment : m_fragment_boxes)
    {
        fragment.x -= m_translation.width;
        fragment.y -= m_translation.height;
    }
    m_translation = {};
    for(const auto& child : m_children)
    {
        child->reset_translations();
    }
}

void litehtml::render_item::apply_translation()
{
    if(has_transform() && !has_paint_transform())
    {
        const auto& ops = css().get_transform();
        for(const auto& op : ops)
        {
            if(op.type == transform_translate)
            {
                m_translation.width  += op.tx.calc_percent(content_width());
                m_translation.height += op.ty.calc_percent(content_height());
            }
        }
        m_pos.x += m_translation.width;
        m_pos.y += m_translation.height;
        for(auto& fragment : m_fragment_boxes)
        {
            fragment.x += m_translation.width;
            fragment.y += m_translation.height;
        }
    }
}

void litehtml::render_item::apply_translations(render_type rt)
{
    apply_translation();
    for(const auto& child : m_children)
    {
        child->apply_translations(rt);
    }
    // Fixed boxes are registered only by passes that lay them out (see render_positioned_children).
    if(rt != render_no_fixed && css().get_display() != display_none && is_viewport_fixed())
    {
        calc_bounds();
        src_el()->get_document()->add_fixed_box(m_bounds);
    }
}

bool litehtml::render_item::register_stacking_child(const std::shared_ptr<render_item>& el,
                                                    const std::shared_ptr<render_item>& stacking_parent)
{
    // https://drafts.csswg.org/css-color-4/#propdef-opacity: an element with opacity less than 1
    // is painted in the layer of positioned elements with stack level 0, even when it is not
    // positioned. creates_stacking_context() covers that case (and the flex/grid z-index one).
    const bool creates_context = el->creates_stacking_context();
    if(el->src_el()->is_positioned() || creates_context)
    {
        stacking_parent->m_stacking_contexts.push_back(el);
        el->m_stacking_context = stacking_parent;
    } else
    {
        el->m_stacking_context.reset();
    }
    return creates_context;
}

void litehtml::render_item::refresh_stacking_children(const std::shared_ptr<render_item>& stacking_parent)
{
    m_stacking_contexts.clear();
    m_has_stacked_descendants = false;

    for(const auto& el : m_children)
    {
        const bool creates_context = register_stacking_child(el, stacking_parent);
        const bool stacked         = el->src_el()->is_positioned() || creates_context;
        el->refresh_stacking_children(creates_context ? el : stacking_parent);
        m_has_stacked_descendants |= stacked || el->m_has_stacked_descendants;
    }
}

void litehtml::render_item::refresh_stacking_contexts()
{
    refresh_stacking_children(shared_from_this());
}

void litehtml::render_item::render_positioned_children(render_item&                        containing_block,
                                                       const std::shared_ptr<render_item>& stacking_parent,
                                                       const position& view_port, render_type rt)
{
    m_stacking_contexts.clear();
    m_has_stacked_descendants = false;

    for(auto& el : m_children)
    {
        const auto el_position = el->css().get_position();
        if(el->css().get_display() != display_none &&
           ((el_position == element_position_absolute && rt != render_fixed_only) ||
            (el_position == element_position_fixed && rt != render_no_fixed)))
        {
            auto* block = &containing_block;
            if(el_position == element_position_fixed)
            {
                for(auto ancestor = el->parent(); ancestor; ancestor = ancestor->parent())
                {
                    if(ancestor->has_transform())
                    {
                        block = ancestor.get();
                        break;
                    }
                }
            }
            block->render_positioned_element(el, view_port);
        }
        const bool creates_context = register_stacking_child(el, stacking_parent);
        const bool stacked         = el->src_el()->is_positioned() || creates_context;

        el->render_positioned_children(el_position == element_position_static && !el->has_transform() ? containing_block
                                                                                                      : *el,
                                       creates_context ? el : stacking_parent, view_port, rt);
        m_has_stacked_descendants |= stacked || el->m_has_stacked_descendants;
    }
}

litehtml::pixel_t litehtml::render_item::alignment_offset(flex_align_items align, pixel_t free_space,
                                                          bool horizontal_axis, bool container_rtl, bool item_rtl)
{
    if((static_cast<int>(align) & flex_align_items_safe) != 0 && free_space < 0_px)
    {
        return horizontal_axis && container_rtl ? free_space : 0_px;
    }
    switch(static_cast<flex_align_items>(static_cast<int>(align) & 0xFF))
    {
    case flex_align_items_center:
        return free_space / 2;
    case flex_align_items_end:
    case flex_align_items_flex_end:
        return horizontal_axis && container_rtl ? 0_px : free_space;
    case flex_align_items_self_start:
        return horizontal_axis ? (item_rtl ? free_space : 0_px) : 0_px;
    case flex_align_items_self_end:
        return horizontal_axis ? (item_rtl ? 0_px : free_space) : free_space;
    case flex_align_items_left:
        return 0_px;
    case flex_align_items_right:
        return horizontal_axis ? free_space : 0_px;
    case flex_align_items_baseline:
        // First-baseline falls back to the container's start, last-baseline to its end.
        {
            const bool is_end = (static_cast<int>(align) & flex_align_items_last) != 0;
            if(horizontal_axis)
            {
                return is_end != container_rtl ? free_space : 0_px;
            }
            return is_end ? free_space : 0_px;
        }
    default:
        return horizontal_axis && container_rtl ? free_space : 0_px;
    }
}

void litehtml::render_item::render_positioned_element(const std::shared_ptr<render_item>& el, const position& view_port)
{
    const bool               viewport_fixed = el->is_viewport_fixed();
    containing_block_context containing_block_size;
    position                 containing_block;
    std::optional<position>  grid_area;
    if(viewport_fixed || (is_root() && !src_el()->is_positioned() && !has_transform()))
    {
        containing_block.width  = view_port.width;
        containing_block.height = view_port.height;
    } else if(src_el()->css().get_display() == display_inline)
    {
        position first_box;
        position last_box;
        position fallback_last_box;
        bool     has_boxes = false;
        bool     has_last  = false;
        for_inline_boxes([&](const position& box, bool first, bool last) {
            if(!has_boxes)
            {
                first_box = box;
                has_boxes = true;
            }
            if(first)
            {
                first_box = box;
            }
            fallback_last_box = box;
            if(last)
            {
                last_box = box;
                has_last = true;
            }
            return true;
        });
        if(has_boxes)
        {
            if(!has_last)
            {
                last_box = fallback_last_box;
            }
            const pixel_t first_padding_left  = first_box.x + m_borders.left;
            const pixel_t first_padding_top   = first_box.y + m_borders.top;
            const pixel_t last_padding_right  = last_box.x + last_box.width - m_borders.right;
            const pixel_t last_padding_bottom = last_box.y + last_box.height - m_borders.bottom;
            const bool    rtl                 = css().get_direction() == css_direction_rtl;
            const pixel_t cb_left             = rtl ? last_box.x + m_borders.left : first_padding_left;
            const pixel_t cb_right  = rtl ? first_box.x + first_box.width - m_borders.right : last_padding_right;
            const pixel_t cb_top    = first_padding_top;
            const pixel_t cb_bottom = last_padding_bottom;
            containing_block        = {cb_left, cb_top, std::max(0_px, cb_right - cb_left),
                                       std::max(0_px, cb_bottom - cb_top)};
            // Absolute coordinates are expressed relative to the parent block's content box, like
            // element_static_offset() expects; account for the inline fragments and relative shift.
            containing_block.x = cb_left - m_pos.x + m_padding.left;
            containing_block.y = cb_top - m_pos.y + m_padding.top;
        } else
        {
            containing_block = {0_px, 0_px, m_pos.width + m_padding.width(), m_pos.height + m_padding.height()};
        }
    } else
    {
        containing_block = {0_px, 0_px, m_pos.width + m_padding.width(), m_pos.height + m_padding.height()};
        grid_area        = positioned_grid_area(el, containing_block);
        if(grid_area)
        {
            containing_block = *grid_area;
        }
    }
    containing_block_size.width         = containing_block.width;
    containing_block_size.height        = containing_block.height;
    containing_block_size.height.type   = containing_block_context::cbc_value_type_absolute;
    containing_block_size.quirks_height = containing_block_size.height;
    // An exact used width must not replace the containing block's outline percentage base.
    containing_block_size.outline_percentage_width = containing_block_size.width.value;

    css_length css_left   = el->src_el()->css().get_offsets().left;
    css_length css_right  = el->src_el()->css().get_offsets().right;
    css_length css_top    = el->src_el()->css().get_offsets().top;
    css_length css_bottom = el->src_el()->css().get_offsets().bottom;

    bool need_render = false;

    css_length el_width  = el->src_el()->css().get_width();
    css_length el_height = el->src_el()->css().get_height();

    auto [el_static_offset_x, el_static_offset_y]  = element_static_offset(el);
    el_static_offset_x                            -= containing_block.x;
    el_static_offset_y                            -= containing_block.y;
    const pixel_t base_static_x       = el->m_pos.x + el_static_offset_x - el->content_offset_left();
    const pixel_t base_static_y       = el->m_pos.y + el_static_offset_y - el->content_offset_top();
    const pixel_t static_margin_width = el->width();
    pixel_t       el_static_x         = base_static_x;
    pixel_t       el_static_y         = base_static_y;

    // A direct position:absolute child of a grid container uses the grid's static-position
    // rectangle for its static position and aligns its margin box within it (CSS Grid 1 §9.2,
    // CSS Position 3 §3.5.3, CSS Box Alignment 3 §6.2.2).
    position         grid_static_rect;
    flex_align_items grid_align_horizontal = flex_align_items_normal;
    flex_align_items grid_align_vertical   = flex_align_items_normal;
    bool             grid_rtl              = false;
    bool             item_rtl              = false;
    const auto       grid_parent           = el->parent();
    const bool       grid_child =
        grid_parent && el->css().get_position() == element_position_absolute &&
        is_one_of(grid_parent->css().get_display(), display_grid, display_inline_grid);
    if(grid_child)
    {
        if(grid_parent.get() == this && grid_area)
        {
            // When the grid container establishes the containing block, the grid area resolved
            // from the grid-placement properties is the static-position rectangle.
            grid_static_rect = {0_px, 0_px, grid_area->width, grid_area->height};
        } else
        {
            // Otherwise the grid container's content box is the static-position rectangle.
            grid_static_rect = {base_static_x, base_static_y, grid_parent->m_pos.width, grid_parent->m_pos.height};
        }
        el_static_x = grid_static_rect.x;
        el_static_y = grid_static_rect.y;
        grid_align_horizontal = el->css().get_grid_justify_self();
        if(grid_align_horizontal == flex_align_items_auto)
        {
            grid_align_horizontal = grid_parent->css().get_grid_justify_items();
        }
        grid_align_vertical = el->css().get_flex_align_self();
        if(grid_align_vertical == flex_align_items_auto)
        {
            grid_align_vertical = grid_parent->css().get_flex_align_items();
        }
        grid_rtl = grid_parent->css().get_direction() == css_direction_rtl;
        item_rtl = el->css().get_direction() == css_direction_rtl;
    }
    const auto aligned_static_x = [&](pixel_t margin_box_width) -> pixel_t {
        if(!grid_child || !css_left.is_predefined() || !css_right.is_predefined())
        {
            return el_static_x;
        }
        const pixel_t free_space = grid_static_rect.width - margin_box_width;
        return el_static_x + alignment_offset(grid_align_horizontal, free_space, true, grid_rtl, item_rtl);
    };
    const auto aligned_static_y = [&](pixel_t margin_box_height) -> pixel_t {
        if(!grid_child || !css_top.is_predefined() || !css_bottom.is_predefined())
        {
            return el_static_y;
        }
        const pixel_t free_space = grid_static_rect.height - margin_box_height;
        return el_static_y + alignment_offset(grid_align_vertical, free_space, false, grid_rtl, item_rtl);
    };
    // CSS Box Alignment for an absolutely positioned grid child: `normal`/`stretch` fill the
    // inset-modified containing block, any other alignment shrink-wraps an auto size and aligns
    // the margin box inside it (`baseline` maps to the start edge, `last baseline` to the end).
    const auto stretches_axis = [](flex_align_items align) {
        const auto value = static_cast<flex_align_items>(static_cast<int>(align) & 0xFF);
        return is_one_of(value, flex_align_items_normal, flex_align_items_stretch, flex_align_items_auto);
    };
    const bool grid_block_inset_alignment  = grid_child && !stretches_axis(grid_align_vertical);
    const bool grid_inline_inset_alignment = grid_child && !stretches_axis(grid_align_horizontal);

    const auto& padding             = el->css().get_padding();
    const auto& margins             = el->css().get_margins();
    const bool  percentage_outlines = padding.left.has_percentage() || padding.right.has_percentage() ||
                                      padding.top.has_percentage() || padding.bottom.has_percentage() ||
                                      margins.left.has_percentage() || margins.right.has_percentage() ||
                                      margins.top.has_percentage() || margins.bottom.has_percentage();
    const bool  intrinsic_width = el_width.is_intrinsic_sizing() || el->css().get_min_width().is_intrinsic_sizing() ||
                                  el->css().get_max_width().is_intrinsic_sizing();
    const bool intrinsic_height = el_height.is_intrinsic_sizing() || el->css().get_min_height().is_intrinsic_sizing() ||
                                  el->css().get_max_height().is_intrinsic_sizing();
    const bool resolved_width   = intrinsic_width && !el_width.is_auto_or_none();
    const bool resolved_height  = intrinsic_height && !el_height.is_auto_or_none();
    if(intrinsic_width || intrinsic_height || percentage_outlines)
    {
        auto measure = containing_block_size;
        if((intrinsic_height || percentage_outlines) && el_width.is_auto_or_none() && !css_left.is_predefined() &&
           !css_right.is_predefined())
        {
            measure.width.value =
                std::max(0_px, measure.width.value - css_left.calc_percent(containing_block_size.width) -
                                   css_right.calc_percent(containing_block_size.width));
            measure.render_width = measure.width;
        }
        el->render(0_px, 0_px, measure, nullptr);
        if(resolved_width)
        {
            el_width.set_value((el->m_pos.width + el->box_sizing_width()).value(), css_units_px);
        }
        if(resolved_height)
        {
            el_height.set_value((el->m_pos.height + el->box_sizing_height()).value(), css_units_px);
        }
    }

    // The height is a css height, so it is specified in the box sizing of the element and
    // the paddings and the borders are added to it only for a content-box element.
    auto fix_height_min_max = [&](pixel_t height) {
        auto max_height = el->css().get_max_height();
        auto min_height = el->css().get_min_height();
        if(!resolved_height && max_height.is_intrinsic_sizing())
        {
            height = std::min(height, el->m_pos.height + el->box_sizing_height());
        } else if(!resolved_height && !max_height.is_predefined())
        {
            pixel_t max_height_value = max_height.calc_percent(containing_block_size.height);
            height                   = std::min(height, max_height_value);
        }
        if(!resolved_height && min_height.is_intrinsic_sizing())
        {
            height = std::max(height, el->m_pos.height + el->box_sizing_height());
        } else if(!resolved_height && !min_height.is_predefined())
        {
            pixel_t min_height_value = min_height.calc_percent(containing_block_size.height);
            height                   = std::max(height, min_height_value);
        }
        height += el->content_offset_height() - el->box_sizing_height();
        return height;
    };

    // see fix_height_min_max
    auto fix_width_min_max = [&](pixel_t width) {
        auto max_width = el->css().get_max_width();
        auto min_width = el->css().get_min_width();
        if(!resolved_width && max_width.is_intrinsic_sizing())
        {
            width = std::min(width, el->resolve_intrinsic_width(max_width, containing_block_size.width));
        } else if(!resolved_width && !max_width.is_predefined())
        {
            pixel_t max_width_value = max_width.calc_percent(containing_block_size.width);
            width                   = std::min(width, max_width_value);
        }
        if(!resolved_width && min_width.is_intrinsic_sizing())
        {
            width = std::max(width, el->resolve_intrinsic_width(min_width, containing_block_size.width));
        } else if(!resolved_width && !min_width.is_predefined())
        {
            pixel_t min_width_value = min_width.calc_percent(containing_block_size.width);
            width                   = std::max(width, min_width_value);
        }
        width += el->content_offset_width() - el->box_sizing_width();
        return width;
    };

    pixel_t bottom = 0_px;
    pixel_t top    = 0_px;
    pixel_t height = 0_px;

    // Calculate vertical position
    // https://www.w3.org/TR/CSS22/visudet.html#abs-non-replaced-height
    // 10.6.4 Absolutely positioned, non-replaced elements
    if(css_top.is_predefined() && !css_bottom.is_predefined() && el_height.is_predefined())
    {
        // 1. 'top' and 'height' are 'auto' and 'bottom' is not 'auto', then the height is based on the
        // content per 10.6.7, set 'auto' values for 'margin-top' and 'margin-bottom' to 0, and solve for 'top'
        if(el->css().get_margins().top.is_predefined())
        {
            el->m_margins.top = 0;
        }
        if(el->css().get_margins().bottom.is_predefined())
        {
            el->m_margins.bottom = 0;
        }
        height = el->height();
        bottom = css_bottom.calc_percent(containing_block_size.height);
        top    = containing_block_size.height.value - height - bottom;
    } else if(css_top.is_predefined() && css_bottom.is_predefined() && !el_height.is_predefined())
    {
        // 2. 'top' and 'bottom' are 'auto' and 'height' is not 'auto', then set 'top' to the static position,
        // set 'auto' values for 'margin-top' and 'margin-bottom' to 0, and solve for 'bottom'
        if(el->css().get_margins().top.is_predefined())
        {
            el->m_margins.top = 0;
        }
        if(el->css().get_margins().bottom.is_predefined())
        {
            el->m_margins.bottom = 0;
        }
        height = fix_height_min_max(el_height.calc_percent(containing_block_size.height));
        top    = aligned_static_y(height);
    } else if(!css_top.is_predefined() && css_bottom.is_predefined() && el_height.is_predefined())
    {
        // 3. 'height' and 'bottom' are 'auto' and 'top' is not 'auto', then the height is based on the
        // content per 10.6.7, set 'auto' values for 'margin-top' and 'margin-bottom' to 0,
        // and solve for 'bottom'
        if(el->css().get_margins().top.is_predefined())
        {
            el->m_margins.top = 0;
        }
        if(el->css().get_margins().bottom.is_predefined())
        {
            el->m_margins.bottom = 0;
        }
        height = el->height();
        top    = css_top.calc_percent(containing_block_size.height);
    } else if(css_top.is_predefined() && !css_bottom.is_predefined() && !el_height.is_predefined())
    {
        // 4. 'top' is 'auto', 'height' and 'bottom' are not 'auto', then set 'auto' values for 'margin-top'
        // and 'margin-bottom' to 0, and solve for 'top'
        if(el->css().get_margins().top.is_predefined())
        {
            el->m_margins.top = 0;
        }
        if(el->css().get_margins().bottom.is_predefined())
        {
            el->m_margins.bottom = 0;
        }
        height = fix_height_min_max(el_height.calc_percent(containing_block_size.height));
        bottom = css_bottom.calc_percent(containing_block_size.height);
        top    = containing_block_size.height.value - height - bottom;
    } else if(!css_top.is_predefined() && !css_bottom.is_predefined() && el_height.is_predefined())
    {
        // 5. 'height' is 'auto', 'top' and 'bottom' are not 'auto', then 'auto' values for 'margin-top' and
        // 'margin-bottom' are set to 0 and solve for 'height'
        if(el->css().get_margins().top.is_predefined())
        {
            el->m_margins.top = 0;
        }
        if(el->css().get_margins().bottom.is_predefined())
        {
            el->m_margins.bottom = 0;
        }
        bottom = css_bottom.calc_percent(containing_block_size.height);
        top    = css_top.calc_percent(containing_block_size.height);
        pixel_t inset_free_height   = 0_px;
        bool    align_inset_height  = false;
        if(el->src_el()->is_replaced())
        {
            height = el->height() - el->content_offset_height();
            inset_free_height =
                (containing_block_size.height.value - top - bottom) - height - el->content_offset_height();
            if(inset_free_height > 0_px)
            {
                int divider = 0;
                if(el->css().get_margins().top.is_predefined())
                {
                    divider++;
                }
                if(el->css().get_margins().bottom.is_predefined())
                {
                    divider++;
                }
                if(divider != 0)
                {
                    if(el->css().get_margins().top.is_predefined())
                    {
                        el->m_margins.top = inset_free_height / pixel_t(divider);
                    }
                    if(el->css().get_margins().bottom.is_predefined())
                    {
                        el->m_margins.bottom = inset_free_height / pixel_t(divider);
                    }
                } else if(grid_block_inset_alignment)
                {
                    align_inset_height = true;
                }
            }
            height += el->content_offset_height();
        } else if(grid_block_inset_alignment)
        {
            height            = el->height();
            inset_free_height = (containing_block_size.height.value - top - bottom) - height;
            const bool top_auto    = el->css().get_margins().top.is_predefined();
            const bool bottom_auto = el->css().get_margins().bottom.is_predefined();
            if(top_auto && bottom_auto)
            {
                el->m_margins.top = el->m_margins.bottom = inset_free_height / 2_px;
                height += inset_free_height;
            } else if(top_auto)
            {
                el->m_margins.top = inset_free_height;
                height += inset_free_height;
            } else if(bottom_auto)
            {
                el->m_margins.bottom = inset_free_height;
                height += inset_free_height;
            } else
            {
                align_inset_height = true;
            }
        } else
        {
            height = containing_block_size.height.value - top - bottom;
        }
        if(intrinsic_height)
        {
            height = fix_height_min_max(height - el->render_offset_height());
        }
        if(!intrinsic_height && !el->css().get_max_height().is_predefined())
        {
            pixel_t max_height = el->css().get_max_height().calc_percent(containing_block_size.height);
            if(height - el->content_offset_height() > max_height)
            {
                pixel_t reminded = height - el->content_offset_height() - max_height;
                height           = max_height;
                int divider      = 0;
                if(el->css().get_margins().top.is_predefined())
                {
                    divider++;
                }
                if(el->css().get_margins().bottom.is_predefined())
                {
                    divider++;
                }
                if(divider != 0)
                {
                    if(el->css().get_margins().top.is_predefined())
                    {
                        el->m_margins.top = reminded / pixel_t(divider);
                    }
                    if(el->css().get_margins().bottom.is_predefined())
                    {
                        el->m_margins.bottom = reminded / pixel_t(divider);
                    }
                }
                height += el->content_offset_height();
            }
        }
        if(align_inset_height)
        {
            top += alignment_offset(grid_align_vertical, inset_free_height, false, grid_rtl, item_rtl);
        }
    } else if(!css_top.is_predefined() && css_bottom.is_predefined() && !el_height.is_predefined())
    {
        // 6. 'bottom' is 'auto', 'top' and 'height' are not 'auto', then set 'auto' values for 'margin-top'
        // and 'margin-bottom' to 0 and solve for 'bottom'
        if(el->css().get_margins().top.is_predefined())
        {
            el->m_margins.top = 0;
        }
        if(el->css().get_margins().bottom.is_predefined())
        {
            el->m_margins.bottom = 0;
        }
        height = fix_height_min_max(el_height.calc_percent(containing_block_size.height));
        top    = css_top.calc_percent(containing_block_size.height);
    } else if(css_top.is_predefined() && css_bottom.is_predefined() && el_height.is_predefined())
    {
        // If all three of 'top', 'height', and 'bottom' are auto, set 'top' to the static position and
        // apply rule number three.
        if(el->css().get_margins().top.is_predefined())
        {
            el->m_margins.top = 0;
        }
        if(el->css().get_margins().bottom.is_predefined())
        {
            el->m_margins.bottom = 0;
        }
        height = el->height();
        top    = aligned_static_y(height);
    } else
    {
        // If none of the three are 'auto':
        height           = fix_height_min_max(el_height.calc_percent(containing_block_size.height));
        top              = css_top.calc_percent(containing_block_size.height);
        bottom           = css_bottom.calc_percent(containing_block_size.height);
        pixel_t remained = containing_block_size.height.value - height - top - bottom;

        if(el->css().get_margins().top.is_predefined() && el->css().get_margins().bottom.is_predefined())
        {
            // If both 'margin-top' and 'margin-bottom' are 'auto', solve the equation under the extra
            // constraint that the two margins get equal values.
            el->m_margins.top = el->m_margins.bottom  = remained / 2_px;
            height                                   += el->m_margins.top + el->m_margins.bottom;
        } else
        {
            // If one of 'margin-top' or 'margin-bottom' is 'auto', solve the equation for that value.
            if(el->css().get_margins().top.is_predefined())
            {
                el->m_margins.top  = remained;
                height            += el->m_margins.top;
            }
            if(el->css().get_margins().bottom.is_predefined())
            {
                el->m_margins.bottom  = remained;
                height               += el->m_margins.bottom;
            }
            if(grid_block_inset_alignment && !el->css().get_margins().top.is_predefined() &&
               !el->css().get_margins().bottom.is_predefined())
            {
                top += alignment_offset(grid_align_vertical, remained, false, grid_rtl, item_rtl);
            }
        }
    }
    el->m_pos.y = top + el->content_offset_top();
    if(el->m_pos.height != height - el->content_offset_height())
    {
        el->m_pos.height = height - el->content_offset_height();
        need_render      = true;
    }

    // The static layout pass measures an 'auto' width against the immediate parent's content width,
    // while shrink-to-fit resolves against the containing block (CSS 2.1 10.3.7).  A zero-width
    // anonymous table cell would otherwise collapse an auto-width positioned child to zero.
    const auto shrink_to_fit_width = [&](pixel_t available_width) -> pixel_t {
        containing_block_context measure = containing_block_size;
        measure.width.value              = available_width;
        const containing_block_context used = el->calculate_containing_block_context(measure);
        return used.render_width.value + el->content_offset_width();
    };

    // Calculate horizontal position
    pixel_t right = 0_px;
    pixel_t left  = 0_px;
    pixel_t width = 0_px;
    // https://www.w3.org/TR/CSS22/visudet.html#abs-non-replaced-width
    // 10.3.7 Absolutely positioned, non-replaced elements
    if(css_left.is_predefined() && !css_right.is_predefined() && el_width.is_predefined())
    {
        // 1. 'left' and 'width' are 'auto' and 'right' is not 'auto', then the width is shrink-to-fit.
        // Then solve for 'left'
        if(el->css().get_margins().left.is_predefined())
        {
            el->m_margins.left = 0;
        }
        if(el->css().get_margins().right.is_predefined())
        {
            el->m_margins.right = 0;
        }
        right = css_right.calc_percent(containing_block_size.width);
        width = shrink_to_fit_width(containing_block_size.width.value - right);
        left  = containing_block_size.width.value - width - right;
    } else if(css_left.is_predefined() && css_right.is_predefined() && !el_width.is_predefined())
    {
        // 2. 'left' and 'right' are 'auto' and 'width' is not 'auto', then if the 'direction' property of
        // the element establishing the static-position containing block is 'ltr' set 'left' to the
        // static position, otherwise set 'right' to the static position. Then solve for 'left'
        // (if 'direction is 'rtl') or 'right' (if 'direction' is 'ltr').
        if(el->css().get_margins().left.is_predefined())
        {
            el->m_margins.left = 0;
        }
        if(el->css().get_margins().right.is_predefined())
        {
            el->m_margins.right = 0;
        }
        width = fix_width_min_max(el_width.calc_percent(containing_block_size.width));
        left  = aligned_static_x(width);
    } else if(!css_left.is_predefined() && css_right.is_predefined() && el_width.is_predefined())
    {
        // 3. 'width' and 'right' are 'auto' and 'left' is not 'auto', then the width is shrink-to-fit .
        // Then solve for 'right'
        if(el->css().get_margins().left.is_predefined())
        {
            el->m_margins.left = 0;
        }
        if(el->css().get_margins().right.is_predefined())
        {
            el->m_margins.right = 0;
        }
        left  = css_left.calc_percent(containing_block_size.width);
        width = shrink_to_fit_width(containing_block_size.width.value - left);
    } else if(css_left.is_predefined() && !css_right.is_predefined() && !el_width.is_predefined())
    {
        // 4. 'left' is 'auto', 'width' and 'right' are not 'auto', then solve for 'left'
        if(el->css().get_margins().left.is_predefined())
        {
            el->m_margins.left = 0;
        }
        if(el->css().get_margins().right.is_predefined())
        {
            el->m_margins.right = 0;
        }
        right = css_right.calc_percent(containing_block_size.width);
        width = fix_width_min_max(el_width.calc_percent(containing_block_size.width));
        left  = containing_block_size.width.value - right - width;
    } else if(!css_left.is_predefined() && !css_right.is_predefined() && el_width.is_predefined())
    {
        // 5. 'width' is 'auto', 'left' and 'right' are not 'auto', then solve for 'width'
        if(el->css().get_margins().left.is_predefined())
        {
            el->m_margins.left = 0;
        }
        if(el->css().get_margins().right.is_predefined())
        {
            el->m_margins.right = 0;
        }
        left  = css_left.calc_percent(containing_block_size.width);
        right = css_right.calc_percent(containing_block_size.width);
        pixel_t inset_free_width   = 0_px;
        bool    align_inset_width  = false;
        if(el->src_el()->is_replaced())
        {
            width            = el->width() - el->content_offset_width();
            inset_free_width = (containing_block_size.width.value - left - right) - width - el->content_offset_width();
            if(inset_free_width != 0_px)
            {
                int divider = 0;
                if(el->css().get_margins().left.is_predefined())
                {
                    divider++;
                }
                if(el->css().get_margins().right.is_predefined())
                {
                    divider++;
                }
                if(divider != 0)
                {
                    if(el->css().get_margins().left.is_predefined())
                    {
                        el->m_margins.left = inset_free_width / pixel_t(divider);
                    }
                    if(el->css().get_margins().right.is_predefined())
                    {
                        el->m_margins.right = inset_free_width / pixel_t(divider);
                    }
                } else if(grid_inline_inset_alignment)
                {
                    align_inset_width = true;
                }
            }
            width += el->content_offset_width();
        } else if(grid_inline_inset_alignment)
        {
            // `calculate_containing_block_context` treats opposing inline insets as filling the
            // available width; a non-stretch grid alignment instead shrink-wraps to fit content.
            const pixel_t available_width = containing_block_size.width.value - left - right;
            width = std::min(available_width, el->get_intrinsic_max_size().width);
            width = std::max(width, el->get_intrinsic_min_size().width);
            inset_free_width = available_width - width;
            const bool left_auto  = el->css().get_margins().left.is_predefined();
            const bool right_auto = el->css().get_margins().right.is_predefined();
            if(left_auto && right_auto)
            {
                el->m_margins.left = el->m_margins.right = inset_free_width / 2_px;
                width += inset_free_width;
            } else if(left_auto)
            {
                el->m_margins.left = inset_free_width;
                width += inset_free_width;
            } else if(right_auto)
            {
                el->m_margins.right = inset_free_width;
                width += inset_free_width;
            } else
            {
                align_inset_width = true;
            }
        } else
        {
            width = containing_block_size.width.value - left - right;
        }
        if(intrinsic_width)
        {
            width = fix_width_min_max(width - el->render_offset_width());
        }
        if(!intrinsic_width && !el->css().get_max_width().is_predefined())
        {
            pixel_t max_width = el->css().get_max_width().calc_percent(containing_block_size.height);
            if(width - el->content_offset_width() > max_width)
            {
                pixel_t reminded = width - el->content_offset_width() - max_width;
                width            = max_width;
                int divider      = 0;
                if(el->css().get_margins().left.is_predefined())
                {
                    divider++;
                }
                if(el->css().get_margins().right.is_predefined())
                {
                    divider++;
                }
                if(divider != 0)
                {
                    if(el->css().get_margins().left.is_predefined())
                    {
                        el->m_margins.left = reminded / pixel_t(divider);
                    }
                    if(el->css().get_margins().right.is_predefined())
                    {
                        el->m_margins.right = reminded / pixel_t(divider);
                    }
                }
                width += el->content_offset_width();
            }
        }
        if(el->src_el()->is_replaced() && css().get_direction() == css_direction_rtl &&
           !el->css().get_margins().left.is_predefined() && !el->css().get_margins().right.is_predefined())
        {
            left = containing_block_size.width.value - right - width;
        }
        if(align_inset_width)
        {
            left = css_left.calc_percent(containing_block_size.width) +
                   alignment_offset(grid_align_horizontal, inset_free_width, true, grid_rtl, item_rtl);
        }
    } else if(!css_left.is_predefined() && css_right.is_predefined() && !el_width.is_predefined())
    {
        // 6. 'right' is 'auto', 'left' and 'width' are not 'auto', then solve for 'right'
        if(el->css().get_margins().left.is_predefined())
        {
            el->m_margins.left = 0;
        }
        if(el->css().get_margins().right.is_predefined())
        {
            el->m_margins.right = 0;
        }
        left  = css_left.calc_percent(containing_block_size.width);
        width = fix_width_min_max(el_width.calc_percent(containing_block_size.width));
    } else if(css_left.is_predefined() && css_right.is_predefined() && el_width.is_predefined())
    {
        // If all three of 'left', 'width', and 'right' are 'auto': First set any 'auto' values for
        // 'margin-left' and 'margin-right' to 0. Then, if the 'direction' property of the element
        // establishing the static-position containing block is 'ltr' set 'left' to the static position
        // and apply rule number three below; otherwise, set 'right' to the static position and apply
        // rule number one below.
        if(el->css().get_margins().left.is_predefined())
        {
            el->m_margins.left = 0;
        }
        if(el->css().get_margins().right.is_predefined())
        {
            el->m_margins.right = 0;
        }
        if(grid_child || css().get_direction() != css_direction_rtl)
        {
            left  = el_static_x;
            width = shrink_to_fit_width(containing_block_size.width.value - left);
            left  = aligned_static_x(width);
        } else
        {
            // RTL resolves the all-auto case from the static right edge: shrink-to-fit has the
            // space from the containing block's left edge to that right edge.
            const pixel_t static_right = base_static_x + static_margin_width;
            width                      = shrink_to_fit_width(static_right);
            left                       = static_right - width;
        }
    } else
    {
        // If none of the three is 'auto':
        width            = fix_width_min_max(el_width.calc_percent(containing_block_size.width));
        left             = css_left.calc_percent(containing_block_size.width);
        right            = css_right.calc_percent(containing_block_size.width);
        pixel_t remained = containing_block_size.width.value - width - left - right;

        if(el->css().get_margins().left.is_predefined() && el->css().get_margins().right.is_predefined())
        {
            // If both 'margin-left' and 'margin-right' are 'auto', solve the equation under the extra
            // constraint that the two margins get equal values, unless this would make them negative,
            // in which case when direction of the containing block is 'ltr' ('rtl'), set 'margin-left'
            // ('margin-right') to zero and solve for 'margin-right' ('margin-left').
            el->m_margins.left = el->m_margins.right = remained / 2_px;
            if(el->m_margins.left < 0_px)
            {
                if(css().get_direction() == css_direction_rtl)
                {
                    el->m_margins.left  = remained;
                    el->m_margins.right = 0;
                } else
                {
                    el->m_margins.left  = 0;
                    el->m_margins.right = remained;
                }
            }
            width += el->m_margins.left + el->m_margins.right;
        } else
        {
            // If one of 'margin-left' or 'margin-right' is 'auto', solve the equation
            // for that value. If the values are over-constrained, ignore the value for 'left'
            // (in case the 'direction' property of the containing block is 'rtl') or 'right' (in case
            // 'direction' is 'ltr') and solve for that value.
            if(el->css().get_margins().left.is_predefined())
            {
                el->m_margins.left  = remained;
                width              += el->m_margins.left;
            }
            if(el->css().get_margins().right.is_predefined())
            {
                el->m_margins.right  = remained;
                width               += el->m_margins.right;
            }
            if(!el->css().get_margins().left.is_predefined() && !el->css().get_margins().right.is_predefined() &&
               css().get_direction() == css_direction_rtl)
            {
                left = containing_block_size.width.value - right - width;
            }
            if(grid_inline_inset_alignment && !el->css().get_margins().left.is_predefined() &&
               !el->css().get_margins().right.is_predefined())
            {
                left = css_left.calc_percent(containing_block_size.width) +
                       alignment_offset(grid_align_horizontal, remained, true, grid_rtl, item_rtl);
            }
        }
    }
    el->m_pos.x = left + el->content_offset_left();
    if(el->m_pos.width != width - el->content_offset_width())
    {
        el->m_pos.width = width - el->content_offset_width();
        need_render     = true;
    }

    if(!viewport_fixed)
    {
        el->m_pos.x -= el_static_offset_x;
        el->m_pos.y -= el_static_offset_y;
    }

    if(need_render)
    {
        // The width of the element is already resolved against its containing block, so it is
        // passed as an exact width. Passing it as a normal containing block width would make
        // the element resolve its own percentage width against itself, and its percentage
        // sized children would then be laid out into that wrong containing block.
        // An exact width is specified in the box sizing of the element, like the css width is,
        // because calculate_containing_block_context() subtracts the paddings and the borders
        // from it for a border-box element.
        position pos     = el->m_pos;
        auto     context = containing_block_size.new_width(el->m_pos.width + el->box_sizing_width(),
                                                           containing_block_context::size_mode_exact_width);
        if(el->src_el()->centers_in_flow_content())
        {
            // Center content in the height resolved from opposing insets.
            context.height     = {el->m_pos.height + el->box_sizing_height(),
                                  containing_block_context::cbc_value_type_absolute};
            context.size_mode |= containing_block_context::size_mode_exact_height;
        }
        el->render(el->left(), el->top(), context, nullptr, true);
        // An auto height is the content height at the resolved width. The static layout pass may
        // have measured it against the immediate parent's width (or skipped it for table cells),
        // leaving either a stale height or zero.
        const bool auto_inset_block_alignment =
            grid_block_inset_alignment && !css_top.is_predefined() && !css_bottom.is_predefined();
        if(el_height.is_predefined() &&
           (css_top.is_predefined() || css_bottom.is_predefined() || auto_inset_block_alignment))
        {
            const pixel_t rendered_height = el->m_pos.height;
            pos.height                    = rendered_height;
            if(css_top.is_predefined() && !css_bottom.is_predefined())
            {
                const pixel_t height_with_offsets = rendered_height + el->content_offset_height();
                const pixel_t resolved_top        = containing_block_size.height.value - height_with_offsets - bottom;
                pos.y                             = resolved_top + el->content_offset_top();
                if(!viewport_fixed)
                {
                    // pos.y is relative to the immediate parent; remove the static offset added by its ancestors.
                    pos.y -= el_static_offset_y;
                }
            } else if(grid_child && css_top.is_predefined() && css_bottom.is_predefined())
            {
                const pixel_t margin_box_height = rendered_height + el->content_offset_height();
                pos.y                           = aligned_static_y(margin_box_height) + el->content_offset_top();
                if(!viewport_fixed)
                {
                    pos.y -= el_static_offset_y;
                }
            } else if(auto_inset_block_alignment)
            {
                const bool top_auto    = el->css().get_margins().top.is_predefined();
                const bool bottom_auto = el->css().get_margins().bottom.is_predefined();
                const pixel_t border_padding_height =
                    el->content_offset_height() - el->m_margins.top - el->m_margins.bottom;
                pixel_t non_auto_margins = 0_px;
                if(!top_auto)
                {
                    non_auto_margins += el->m_margins.top;
                }
                if(!bottom_auto)
                {
                    non_auto_margins += el->m_margins.bottom;
                }
                const pixel_t margin_box_height = rendered_height + border_padding_height + non_auto_margins;
                const pixel_t top_inset         = css_top.calc_percent(containing_block_size.height);
                const pixel_t bottom_inset      = css_bottom.calc_percent(containing_block_size.height);
                const pixel_t free_space =
                    (containing_block_size.height.value - top_inset - bottom_inset) - margin_box_height;
                pixel_t resolved_top = top_inset;
                if(top_auto && bottom_auto)
                {
                    el->m_margins.top = el->m_margins.bottom = free_space / 2_px;
                } else if(top_auto)
                {
                    el->m_margins.top = free_space;
                } else if(bottom_auto)
                {
                    el->m_margins.bottom = free_space;
                } else
                {
                    resolved_top += alignment_offset(grid_align_vertical, free_space, false, grid_rtl, item_rtl);
                }
                pos.y = resolved_top + el->content_offset_top();
                if(!viewport_fixed)
                {
                    pos.y -= el_static_offset_y;
                }
            }
        }
        el->m_pos = pos;
    }

    el->ensure_layout_tree();
    // Calculate element bounds
    el->calc_bounds();
}

bool litehtml::render_item::creates_stacking_context() const
{
    if(is_root() || has_transform())
    {
        return true;
    }

    const auto& css = src_el()->css();
    if(is_one_of(css.get_position(), element_position_fixed, element_position_sticky))
    {
        return true;
    }
    if(is_one_of(css.get_position(), element_position_absolute, element_position_relative) && !css.z_index_is_auto())
    {
        return true;
    }
    if(!css.z_index_is_auto())
    {
        const auto par = parent();
        if(par &&
           is_one_of(par->css().get_display(), display_flex, display_inline_flex, display_grid, display_inline_grid))
        {
            return true;
        }
    }
    // https://drafts.csswg.org/css-color-4/#propdef-opacity — opacity less than 1 creates a
    // stacking context painted atomically with that opacity. Table internal boxes are excluded
    // because their painting does not go through the generic traversal (see supports_atomic_painting).
    if(css.get_opacity() < 1.0f && supports_atomic_painting(css))
    {
        return true;
    }
    // https://drafts.csswg.org/css-masking-1/#propdef-mask-image — a non-none mask creates a
    // stacking context. Table internal boxes are excluded for the same reason as opacity.
    if(!css.get_mask().is_empty() && supports_atomic_painting(css))
    {
        return true;
    }
    // https://drafts.fxtf.org/compositing-1/#mix-blend-mode — a blend mode other than normal
    // creates a stacking context. Table internal boxes are excluded for the same reason as opacity.
    if(css.get_mix_blend_mode() != mix_blend_mode_normal && supports_atomic_painting(css))
    {
        return true;
    }
    return false;
}

void litehtml::render_item::calc_bounds()
{
    // Bounds are tracked for hidden boxes too: their descendants can restore visibility.
    const margins shadow_extents = (src_el()->is_text() && src_el()->parent())
                                       ? src_el()->parent()->css().text_shadow_extents()
                                       : src_el()->css().text_shadow_extents();
    m_bounds = {content_left(), content_top(), content_width(), content_height()};
    if(m_bounds.width > 0_px || m_bounds.height > 0_px)
    {
        m_bounds += shadow_extents;
    }
    for_inline_boxes([&](const position& box, bool, bool) {
        position inline_bounds = {m_pos.x + box.x, m_pos.y + box.y, box.width, box.height};
        inline_bounds += shadow_extents;
        m_bounds.add_bounds(inline_bounds);
        return true;
    });
    if(const auto* frags = text_fragments(); frags && !frags->empty())
    {
        for(const auto& frag : *frags)
        {
            if(frag.item && !frag.item->skip())
            {
                position frag_bounds  = frag.item->pos();
                frag_bounds          += shadow_extents;
                m_bounds.add_bounds(frag_bounds);
            }
        }
    }

    if(!clips_overflow_x() || !clips_overflow_y())
    {
        for(auto& el : m_children)
        {
            if(!el->is_viewport_fixed())
            {
                el->calc_bounds();
                auto child_bounds  = el->m_bounds;
                child_bounds.x    += m_pos.x;
                child_bounds.y    += m_pos.y;
                m_bounds.add_bounds(child_bounds);
            }
        }
    }
}

void litehtml::render_item::finalize_layout(litehtml::size& sz, render_type rt)
{
    finalize_options options;
    options.rt         = rt;
    options.transforms = src_el()->get_document()->layout_has_transforms();
    options.fixed      = src_el()->get_document()->layout_has_fixed_boxes();
    calc_document_size_impl(sz, 0_px, 0_px, false, nullptr, &options);
}

void litehtml::render_item::calc_document_size(litehtml::size& sz, pixel_t x, pixel_t y, bool transformed_ancestor,
                                               pixel_t* min_x)
{
    calc_document_size_impl(sz, x, y, transformed_ancestor, min_x, nullptr);
}

void litehtml::render_item::calc_document_size_impl(litehtml::size& sz, pixel_t x, pixel_t y, bool transformed_ancestor,
                                                    pixel_t* min_x, const finalize_options* options)
{
    const bool viewport_fixed = is_viewport_fixed();
    // The post-layout work of apply_translations() and calc_bounds() is folded into this traversal:
    // the transforms must be applied before the bounds use m_pos, and the fixed boxes are registered
    // exactly where apply_translations() used to do it.
    if(options != nullptr)
    {
        if(options->transforms)
        {
            apply_translation();
        }
        if(options->fixed && options->rt != render_no_fixed && css().get_display() != display_none && viewport_fixed)
        {
            calc_bounds();
            src_el()->get_document()->add_fixed_box(m_bounds);
        }
    }

    const margins shadow_extents = (src_el()->is_text() && src_el()->parent())
                                       ? src_el()->parent()->css().text_shadow_extents()
                                       : src_el()->css().text_shadow_extents();
    m_bounds                     = {content_left(), content_top(), content_width(), content_height()};
    if(m_bounds.width > 0_px || m_bounds.height > 0_px)
    {
        m_bounds += shadow_extents;
    }
    const bool scroll_container = uses_overflow_scroll_view();
    if(!scroll_container)
    {
        m_scroll_view.reset();
    }

    // A viewport-fixed box and its whole subtree are fixed to the viewport and do not contribute to
    // any ancestor's scrollable overflow. Bounds, transforms and fixed scroll views are still computed.
    size     fixed_sink;
    size&    content_size  = viewport_fixed ? fixed_sink : sz;
    pixel_t* content_min_x = viewport_fixed ? nullptr : min_x;

    auto add_inline_box = [this, &content_size, &x, &y, content_min_x, shadow_extents](const position& box, bool,
                                                                                       bool) {
        content_size.width  = std::max(content_size.width, x + box.x + box.width);
        content_size.height = std::max(content_size.height, y + box.y + box.height);
        if(content_min_x)
        {
            *content_min_x = std::min(*content_min_x, x + box.x);
        }
        position inline_bounds  = {m_pos.x + box.x, m_pos.y + box.y, box.width, box.height};
        inline_bounds          += shadow_extents;
        m_bounds.add_bounds(inline_bounds);
        return true;
    };
    // std::ref keeps std::function from allocating a copy of the lambda for every element.
    auto inline_processed = for_inline_boxes(std::ref(add_inline_box));

    auto add_bounds = [this](const std::shared_ptr<render_item>& el) {
        if(!el->is_viewport_fixed())
        {
            auto child_bounds  = el->m_bounds;
            child_bounds.x    += m_pos.x;
            child_bounds.y    += m_pos.y;
            m_bounds.add_bounds(child_bounds);
        }
    };

    if(!inline_processed)
    {
        if(is_visible() && !viewport_fixed)
        {
            // Negative margins cannot exclude the border box from an element's scrollable overflow.
            const pixel_t overflow_left  = std::min(left(), content_left());
            const pixel_t overflow_right = content_min_x ? std::max(right(), content_right()) : right();
            content_size.width           = std::max(content_size.width, x + overflow_right);
            content_size.height          = std::max(content_size.height, y + bottom());
            if(content_min_x)
            {
                *content_min_x = std::min(*content_min_x, x + overflow_left);
            }
            // A transformed subtree propagates its visual overflow. At a transform
            // boundary an in-flow box also contributes its untransformed layout box to the
            // scroll area; out-of-flow boxes only contribute their post-transform box.
            const bool out_of_flow =
                is_one_of(css().get_position(), element_position_absolute, element_position_fixed);
            if(!transformed_ancestor && !out_of_flow)
            {
                content_size.width  = std::max(content_size.width, x + overflow_right - m_translation.width);
                content_size.height = std::max(content_size.height, y + bottom() - m_translation.height);
                if(content_min_x)
                {
                    *content_min_x = std::min(*content_min_x, x + overflow_left - m_translation.width);
                }
            }
        }

        if(scroll_container)
        {
            size    child_size;
            pixel_t child_min_x = 0_px;
            for(const auto& el : m_children)
            {
                el->calc_document_size_impl(child_size, 0_px, 0_px, false, &child_min_x, options);
                add_bounds(el);
            }
            if(!is_scrollable_overflow(css().get_overflow_x()))
            {
                child_size.width = 0_px;
                child_min_x      = 0_px;
            }
            if(!is_scrollable_overflow(css().get_overflow_y()))
            {
                child_size.height = 0_px;
            }
            bool scrolls_left = css().get_direction() == css_direction_rtl;
            if(is_one_of(css().get_display(), display_flex, display_inline_flex))
            {
                const auto flex_direction = css().get_flex_direction();
                if(flex_direction == flex_direction_row_reverse ||
                   (is_one_of(flex_direction, flex_direction_column, flex_direction_column_reverse) &&
                    css().get_flex_wrap() == flex_wrap_wrap_reverse))
                {
                    scrolls_left = !scrolls_left;
                }
            }
            if(!m_scroll_view)
            {
                m_scroll_view = std::make_shared<scroll_view>(m_pos, child_size, scrolls_left, child_min_x);
            } else
            {
                m_scroll_view->set(m_pos, child_size, scrolls_left, child_min_x);
            }
        } else
        {
            // Hidden boxes still lay out and may contain descendants that restore visibility.
            const bool clip_x = clips_overflow_x();
            const bool clip_y = clips_overflow_y();
            if(clip_x != clip_y || (!clip_x && css().get_display() != display_table))
            {
                // A single-axis clip traps descendant overflow only in that axis.
                size  child_size;
                auto& contribution = clip_x || clip_y ? child_size : content_size;
                for(const auto& el : m_children)
                {
                    el->calc_document_size_impl(contribution, x + m_pos.x, y + m_pos.y,
                                                transformed_ancestor || has_transform(),
                                                clip_x ? nullptr : content_min_x, options);
                    add_bounds(el);
                }
                if(clip_x)
                {
                    content_size.height = std::max(content_size.height, child_size.height);
                }
                if(clip_y)
                {
                    content_size.width = std::max(content_size.width, child_size.width);
                }
            } else
            {
                size child_size;
                for(const auto& el : m_children)
                {
                    el->calc_document_size_impl(child_size, 0_px, 0_px, false, nullptr, options);
                    add_bounds(el);
                }
            }
        }
    } else
    {
        size child_size;
        for(const auto& el : m_children)
        {
            el->calc_document_size_impl(child_size, 0_px, 0_px, false, nullptr, options);
            add_bounds(el);
        }
    }
}

void litehtml::render_item::draw_stacking_context(uint_ptr hdc, pixel_t x, pixel_t y, const position* clip,
                                                  bool with_positioned, const clipping* cur_clipping,
                                                  const clipping* abs_clipping, const clipping* fixed_clipping)
{
    // The element's own box is painted by the caller; children are always traversed because a
    // descendant of a hidden element can restore visibility (CSS 2.1 11.2).
    const auto& z_indexes = stacking_z_order();
    if(with_positioned)
    {
        for(const int z_index : z_indexes)
        {
            if(z_index < 0)
            {
                draw_children(hdc, x, y, clip, draw_positioned, z_index, this, cur_clipping, abs_clipping,
                              fixed_clipping);
            }
        }
    }

    bool process = true;
    if(clip)
    {
        auto bounds  = m_bounds;
        bounds.x    += x - get_scroll_left();
        bounds.y    += y - get_scroll_top();
        if(!clip->does_intersect(&bounds))
        {
            process = false;
        }
    }

    if(process)
    {
        draw_children(hdc, x, y, clip, draw_block, 0, this, cur_clipping, abs_clipping, fixed_clipping);
        draw_children(hdc, x, y, clip, draw_floats, 0, this, cur_clipping, abs_clipping, fixed_clipping);
        draw_children(hdc, x, y, clip, draw_inlines, 0, this, cur_clipping, abs_clipping, fixed_clipping);
        draw_children(hdc, x, y, clip, draw_outline, 0, this, cur_clipping, abs_clipping, fixed_clipping);
    }

    if(with_positioned)
    {
        for(const int z_index : z_indexes)
        {
            if(z_index == 0)
            {
                draw_children(hdc, x, y, clip, draw_positioned, z_index, this, cur_clipping, abs_clipping,
                              fixed_clipping);
            }
        }

        for(const int z_index : z_indexes)
        {
            if(z_index > 0)
            {
                draw_children(hdc, x, y, clip, draw_positioned, z_index, this, cur_clipping, abs_clipping,
                              fixed_clipping);
            }
        }
    }
}

const litehtml::clipping* litehtml::render_item::make_children_clipping(pixel_t x, pixel_t y,
                                                                        const clipping* cur_clipping,
                                                                        clipping&       own_clipping) const
{
    const bool clip_x = clips_overflow_x();
    const bool clip_y = clips_overflow_y();
    if(!clip_x && !clip_y)
    {
        return cur_clipping;
    }

    position clip_box  = overflow_clip_box();
    clip_box.x        += x;
    clip_box.y        += y;

    border_radiuses bdr_radius{};
    if(clip_x && clip_y)
    {
        position border_box  = clip_box;
        border_box          += m_borders;
        bdr_radius           = css().get_borders().radius.calc_percents(border_box.width, border_box.height);
        bdr_radius          -= m_borders;
    }

    own_clipping = clipping(clip_box, bdr_radius, cur_clipping, clip_x, clip_y,
                            src_el()->get_document()->paint_transform_depth());
    return &own_clipping;
}

const litehtml::clipping* litehtml::render_item::children_abs_clipping(const clipping* children_clipping,
                                                                       const clipping* abs_clipping) const
{
    // Positioned elements are containing blocks for absolutely positioned descendants, so the
    // clipping chain restarts at them. In-flow (static/relative) elements inherit the chain.
    return src_el()->css().get_position() != element_position_static || has_transform() ? children_clipping
                                                                                        : abs_clipping;
}

const std::vector<std::shared_ptr<litehtml::render_item>>& litehtml::render_item::children_in_paint_order(
    std::vector<std::shared_ptr<render_item>>& storage) const
{
    if(m_children.size() < 2 ||
       !is_one_of(css().get_display(), display_flex, display_inline_flex, display_grid, display_inline_grid))
    {
        return m_children;
    }

    bool sort_required  = false;
    int  previous_order = 0;
    bool has_previous   = false;
    for(const auto& child : m_children)
    {
        if(is_one_of(child->css().get_position(), element_position_absolute, element_position_fixed))
        {
            continue;
        }
        const int order = child->css().get_order();
        if(has_previous && order < previous_order)
        {
            sort_required = true;
            break;
        }
        previous_order = order;
        has_previous   = true;
    }
    if(!sort_required)
    {
        return m_children;
    }

    std::vector<size_t>                       slots;
    std::vector<std::shared_ptr<render_item>> flow;
    slots.reserve(m_children.size());
    flow.reserve(m_children.size());
    for(size_t index = 0; index < m_children.size(); ++index)
    {
        const auto& child = m_children[index];
        if(is_one_of(child->css().get_position(), element_position_absolute, element_position_fixed))
        {
            continue;
        }
        slots.push_back(index);
        flow.push_back(child);
    }
    std::stable_sort(flow.begin(), flow.end(),
                     [](const std::shared_ptr<render_item>& first, const std::shared_ptr<render_item>& second) {
                         return first->css().get_order() < second->css().get_order();
                     });
    // Out-of-flow children are not flex/grid items, so they keep their tree-order positions.
    storage = m_children;
    for(size_t i = 0; i < slots.size(); ++i)
    {
        storage[slots[i]] = std::move(flow[i]);
    }
    return storage;
}

void litehtml::render_item::draw_children(uint_ptr hdc, pixel_t x, pixel_t y, const position* clip, draw_flag flag,
                                          int zindex, const render_item* stacking_context, const clipping* cur_clipping,
                                          const clipping* abs_clipping, const clipping* fixed_clipping)
{
    if(flag == draw_positioned && !m_has_stacked_descendants)
    {
        return;
    }

    if(clip && flag != draw_positioned)
    {
        auto bounds  = m_bounds;
        bounds.x    += x - get_scroll_left();
        bounds.y    += y - get_scroll_top();
        if(!clip->does_intersect(&bounds))
        {
            return;
        }
    }

    position pos  = m_pos;
    pos.x        += x - get_scroll_left();
    pos.y        += y - get_scroll_top();

    clipping        own_clipping;
    const clipping* child_cur_clipping = make_children_clipping(x, y, cur_clipping, own_clipping);
    // Positioned elements are containing blocks for absolutely positioned descendants, so the
    // clipping chain restarts at them. In-flow (static/relative) elements inherit the chain.
    const clipping* child_abs_clipping   = children_abs_clipping(child_cur_clipping, abs_clipping);
    const clipping* child_fixed_clipping = has_transform() ? child_cur_clipping : fixed_clipping;

    std::vector<std::shared_ptr<render_item>> ordered_children;
    const auto&                               children = children_in_paint_order(ordered_children);
    for(const auto& el : children)
    {
        if(flag == draw_positioned && !el->is_stacked_member() && !el->m_has_stacked_descendants)
        {
            continue;
        }
        // Only the element's own box is gated by visibility: a hidden element still has its
        // subtree traversed because a descendant can restore visibility (CSS 2.1 11.2).
        const bool      el_visible     = el->is_visible();
        const auto      child_position = el->src_el()->css().get_position();
        const bool      child_fixed    = el->is_viewport_fixed();
        const clipping* draw_clipping =
            child_position == element_position_fixed
                ? (child_fixed ? nullptr : child_fixed_clipping)
                : (child_position == element_position_absolute ? child_abs_clipping : child_cur_clipping);
        const clipping* child_cur = child_fixed ? nullptr : draw_clipping;
        const clipping* child_abs = child_fixed ? nullptr : child_abs_clipping;

        bool process = true;
        bool recurse = false;
        switch(flag)
        {
        case draw_positioned:
            {
                const bool creates_context = el->creates_stacking_context();
                auto       owner           = el->m_stacking_context.lock();
                if(owner.get() == stacking_context)
                {
                    if(el->stacking_z_index() == zindex)
                    {
                        if(el->is_viewport_fixed())
                        {
                            // Fixed elements position is always relative to the (0,0)
                            draw_element_layer(el, hdc, 0_px, 0_px, clip, nullptr, nullptr, nullptr, nullptr);
                        } else
                        {
                            draw_element_layer(el, hdc, pos.x, pos.y, clip, draw_clipping, child_cur, child_abs,
                                               child_fixed_clipping);
                        }
                        process = recurse = !creates_context;
                    } else
                    {
                        process = recurse = !creates_context;
                    }
                } else if(owner)
                {
                    process = false;
                } else
                {
                    process = recurse = !creates_context;
                }
            }
            break;
        case draw_block:
            if(!el->src_el()->is_inline() && el->src_el()->css().get_float() == float_none &&
               !el->src_el()->is_positioned() && !el->is_stacked_member())
            {
                if(el->creates_stacking_context())
                {
                    draw_element_layer(el, hdc, pos.x, pos.y, clip, draw_clipping, child_cur, child_abs,
                                       child_fixed_clipping);
                    process = false;
                } else if(el_visible)
                {
                    el->src_el()->draw(hdc, pos.x, pos.y, clip, draw_clipping, el);
                }
            }
            break;
        case draw_outline:
            if(!el->src_el()->is_inline() && el->src_el()->css().get_float() == float_none &&
               !el->src_el()->is_positioned() && !el->is_stacked_member() && !el->creates_stacking_context())
            {
                if(el_visible)
                {
                    el->src_el()->draw_outline(hdc, pos.x, pos.y, clip, draw_clipping, el);
                }
            }
            break;
        case draw_floats:
            if(el->src_el()->css().get_float() != float_none && !el->src_el()->is_positioned() &&
               !el->is_stacked_member())
            {
                draw_element_layer(el, hdc, pos.x, pos.y, clip, draw_clipping, child_cur, child_abs,
                                   child_fixed_clipping);
                process = false;
            }
            break;
        case draw_inlines:
            if(el->src_el()->is_inline() && el->src_el()->css().get_float() == float_none &&
               !el->src_el()->is_positioned() && !el->is_stacked_member())
            {
                if(el->src_el()->is_inline_box())
                {
                    // CSS 2.1 E.2 step 7.2.1: an atomic inline-level box paints its content as if
                    // it created a new stacking context, so all of it is painted in the inline pass.
                    draw_element_layer(el, hdc, pos.x, pos.y, clip, draw_clipping, child_cur, child_abs,
                                       child_fixed_clipping);
                    process = false;
                } else if(el_visible)
                {
                    el->src_el()->draw(hdc, pos.x, pos.y, clip, draw_clipping, el);
                    el->src_el()->draw_outline(hdc, pos.x, pos.y, clip, draw_clipping, el);
                }
            }
            break;
        default:
            break;
        }

        if(process)
        {
            if(flag == draw_positioned)
            {
                if(recurse)
                {
                    el->draw_children(hdc, pos.x, pos.y, clip, flag, zindex, stacking_context, child_cur, child_abs,
                                      child_fixed_clipping);
                }
            } else
            {
                if(el->src_el()->css().get_float() == float_none && !el->src_el()->is_inline_box() &&
                   !el->src_el()->is_positioned() && !el->is_stacked_member() && !el->creates_stacking_context())
                {
                    el->draw_children(hdc, pos.x, pos.y, clip, flag, zindex, stacking_context, child_cur, child_abs,
                                      child_fixed_clipping);
                }
            }
        }
    }
}

std::shared_ptr<litehtml::element> litehtml::render_item::get_child_by_point(
    pixel_t x, pixel_t y, pixel_t client_x, pixel_t client_y, pixel_t doc_x, pixel_t doc_y, draw_flag flag, int zindex,
    const std::function<bool(const std::shared_ptr<render_item>&)>& check, const render_item* stacking_context)
{
    // In-flow passes are bounded by every ancestor's overflow box, so the box can be checked here as an
    // optimization. Positioned descendants are only clipped up to their containing block; is_point_visible()
    // validates the candidates instead. overflow does not apply to display:inline, and it has no m_pos box,
    // so clipping here would hide its children from hit testing.
    if(flag != draw_positioned && !inside_overflow_clip(overflow_clip_box(), x, y))
    {
        return nullptr;
    }

    if(flag != draw_positioned)
    {
        auto bounds  = m_bounds;
        bounds.x    -= get_scroll_left();
        bounds.y    -= get_scroll_top();
        if(!bounds.is_point_inside(x, y))
        {
            return nullptr;
        }
    }

    element::ptr ret = nullptr;

    position el_pos = m_pos;
    el_pos.x        = x - el_pos.x + get_scroll_left();
    el_pos.y        = y - el_pos.y + get_scroll_top();

    std::vector<std::shared_ptr<render_item>> ordered_children;
    const auto&                               children = children_in_paint_order(ordered_children);
    for(auto i = children.crbegin(); i != children.crend() && !ret; std::advance(i, 1))
    {
        const auto& el         = *i;
        const bool  el_hittable = el->is_hit_target();

        if(el->src_el()->css().get_display() == display_inline_text)
        {
            auto text_parent = el->src_el()->parent();
            if(el_hittable && flag == draw_inlines && !check && text_parent &&
               el->pos().is_point_inside(el_pos.x, el_pos.y))
            {
                ret = text_parent;
            }
        } else
        {
            bool process           = true;
            bool recurse           = false;
            bool check_in_flow     = false;
            bool check_inline_self = false;
            switch(flag)
            {
            case draw_positioned:
                {
                    auto owner = el->m_stacking_context.lock();
                    if(owner.get() == stacking_context)
                    {
                        if(el->stacking_z_index() == zindex)
                        {
                            if(el->creates_stacking_context())
                            {
                                if(el->is_viewport_fixed())
                                {
                                    ret = el->get_element_by_point(client_x, client_y, client_x, client_y, client_x,
                                                                   client_y, check);
                                    if(!ret && el_hittable && el->is_point_inside(client_x, client_y))
                                    {
                                        if(!check || check(el))
                                        {
                                            ret = el->src_el();
                                        }
                                    }
                                } else
                                {
                                    ret = el->get_element_by_point(el_pos.x, el_pos.y, client_x, client_y, doc_x, doc_y,
                                                                   check);
                                    if(!ret && el_hittable && el->is_point_inside(el_pos.x, el_pos.y) &&
                                       el->is_point_visible(doc_x, doc_y, client_x, client_y))
                                    {
                                        if(!check || check(el))
                                        {
                                            ret = el->src_el();
                                        }
                                    }
                                }
                                process = false;
                            } else
                            {
                                // Not a stacking context: its positioned descendants belong
                                // to this same stacking context and paint on top, so search
                                // them first and fall back to this element's in-flow content.
                                process       = true;
                                recurse       = true;
                                check_in_flow = true;
                            }
                        } else
                        {
                            process = !el->creates_stacking_context();
                            recurse = !el->creates_stacking_context();
                        }
                    } else if(owner)
                    {
                        process = false;
                    } else
                    {
                        process = !el->creates_stacking_context();
                        recurse = !el->creates_stacking_context();
                    }
                }
                break;
            case draw_block:
                if(!el->src_el()->is_inline() && el->src_el()->css().get_float() == float_none &&
                   !el->src_el()->is_positioned() && !el->is_stacked_member())
                {
                    if(el->creates_stacking_context())
                    {
                        ret = el->get_element_by_point(el_pos.x, el_pos.y, client_x, client_y, doc_x, doc_y, check);
                        if(!ret && el_hittable && el->is_point_inside(el_pos.x, el_pos.y))
                        {
                            if(!check || check(el))
                            {
                                ret = el->src_el();
                            }
                        }
                        process = false;
                    } else
                    {
                        ret = el->get_child_by_point(el_pos.x, el_pos.y, client_x, client_y, doc_x, doc_y, flag, zindex,
                                                     check, stacking_context);

                        if(!ret && el_hittable && el->is_point_inside(el_pos.x, el_pos.y))
                        {
                            if(!check || check(el))
                            {
                                ret = el->src_el();
                            }
                        }
                        process = false;
                    }
                }
                break;
            case draw_floats:
                if(el->src_el()->css().get_float() != float_none && !el->src_el()->is_positioned() &&
                   !el->is_stacked_member())
                {
                    ret = el->get_element_by_point(el_pos.x, el_pos.y, client_x, client_y, doc_x, doc_y, check);

                    if(!ret && el_hittable && el->is_point_inside(el_pos.x, el_pos.y))
                    {
                        ret = el->src_el();
                    }
                    process = false;
                }
                break;
            case draw_inlines:
                if(el->src_el()->is_inline() && el->src_el()->css().get_float() == float_none &&
                   !el->src_el()->is_positioned() && !el->is_stacked_member())
                {
                    if(el->src_el()->css().get_display() == display_inline_block ||
                       el->src_el()->css().get_display() == display_inline_table ||
                       el->src_el()->css().get_display() == display_inline_flex ||
                       el->src_el()->css().get_display() == display_inline_grid)
                    {
                        ret     = el->get_element_by_point(el_pos.x, el_pos.y, client_x, client_y, doc_x, doc_y, check);
                        process = false;
                    } else
                    {
                        // Plain inline: children paint on top, so hit-test them first
                        // and fall back to this element only if no child was hit.
                        process           = true;
                        check_inline_self = true;
                    }
                }
                break;
            default:
                break;
            }

            if(process && !ret)
            {
                if(flag == draw_positioned)
                {
                    if(recurse)
                    {
                        element::ptr child = el->get_child_by_point(el_pos.x, el_pos.y, client_x, client_y, doc_x,
                                                                    doc_y, flag, zindex, check, stacking_context);
                        if(child)
                        {
                            if(!check)
                            {
                                ret = child;
                            } else
                            {
                                child->run_on_renderers([&check, &ret, &child, doc_x, doc_y, client_x,
                                                         client_y](const std::shared_ptr<render_item>& ri) -> bool {
                                    if(check(ri) && ri->is_point_visible(doc_x, doc_y, client_x, client_y))
                                    {
                                        ret = child;
                                        return false;
                                    }
                                    return true;
                                });
                            }
                        }
                    }
                } else
                {
                    if(el->src_el()->css().get_float() == float_none &&
                       el->src_el()->css().get_display() != display_inline_block &&
                       el->src_el()->css().get_display() != display_inline_flex &&
                       el->src_el()->css().get_display() != display_inline_grid && !el->is_stacked_member() &&
                       !el->creates_stacking_context())
                    {
                        element::ptr child = el->get_child_by_point(el_pos.x, el_pos.y, client_x, client_y, doc_x,
                                                                    doc_y, flag, zindex, check, stacking_context);
                        if(child)
                        {
                            if(!check)
                            {
                                ret = child;
                            } else
                            {
                                child->run_on_renderers([&check, &ret, &child, doc_x, doc_y, client_x,
                                                         client_y](const std::shared_ptr<render_item>& ri) -> bool {
                                    if(check(ri) && ri->is_point_visible(doc_x, doc_y, client_x, client_y))
                                    {
                                        ret = child;
                                        return false;
                                    }
                                    return true;
                                });
                            }
                        }
                    }
                }
            }

            if(check_in_flow && !ret)
            {
                ret = el->get_element_by_point(el_pos.x, el_pos.y, client_x, client_y, doc_x, doc_y, check);
                if(!ret && el_hittable && el->is_point_inside(el_pos.x, el_pos.y) &&
                   el->is_point_visible(doc_x, doc_y, client_x, client_y))
                {
                    if(!check || check(el))
                    {
                        ret = el->src_el();
                    }
                }
            }

            if(check_inline_self && !ret && el_hittable && el->is_point_inside(el_pos.x, el_pos.y))
            {
                if(!check || check(el))
                {
                    ret = el->src_el();
                }
            }
        }
    }

    return ret;
}

std::shared_ptr<litehtml::element> litehtml::render_item::get_element_by_point(
    pixel_t x, pixel_t y, pixel_t client_x, pixel_t client_y, pixel_t doc_x, pixel_t doc_y,
    const std::function<bool(const std::shared_ptr<render_item>&)>& check)
{
    // A hidden box is never returned itself, but its descendants can restore visibility.
    element::ptr ret;

    const auto& z_indexes = stacking_z_order();

    for(auto iter = z_indexes.rbegin(); iter != z_indexes.rend(); ++iter)
    {
        if(*iter > 0)
        {
            ret = get_child_by_point(x, y, client_x, client_y, doc_x, doc_y, draw_positioned, *iter, check, this);
            if(ret)
            {
                return ret;
            }
        }
    }

    for(const int z_index : z_indexes)
    {
        if(z_index == 0)
        {
            ret = get_child_by_point(x, y, client_x, client_y, doc_x, doc_y, draw_positioned, z_index, check, this);
            if(ret)
            {
                return ret;
            }
        }
    }

    bool process  = true;
    auto bounds   = m_bounds;
    bounds.x     -= get_scroll_left();
    bounds.y     -= get_scroll_top();
    if(!bounds.is_point_inside(x, y))
    {
        process = false;
    }

    if(process)
    {

        ret = get_child_by_point(x, y, client_x, client_y, doc_x, doc_y, draw_inlines, 0, check, this);
        if(ret)
        {
            return ret;
        }

        ret = get_child_by_point(x, y, client_x, client_y, doc_x, doc_y, draw_floats, 0, check, this);
        if(ret)
        {
            return ret;
        }

        ret = get_child_by_point(x, y, client_x, client_y, doc_x, doc_y, draw_block, 0, check, this);
        if(ret)
        {
            return ret;
        }
    }

    for(auto iter = z_indexes.rbegin(); iter != z_indexes.rend(); ++iter)
    {
        if(*iter < 0)
        {
            ret = get_child_by_point(x, y, client_x, client_y, doc_x, doc_y, draw_positioned, *iter, check, this);
            if(ret)
            {
                return ret;
            }
        }
    }

    if(is_hit_target())
    {
        if(is_viewport_fixed())
        {
            if(is_point_inside(client_x, client_y))
            {
                if(!check || check(this->shared_from_this()))
                {
                    ret = src_el();
                }
            }
        } else
        {
            if(is_point_inside(x, y) && is_point_visible(doc_x, doc_y, client_x, client_y))
            {
                if(!check || check(this->shared_from_this()))
                {
                    ret = src_el();
                }
            }
        }
    }

    return ret;
}

bool litehtml::render_item::is_point_inside(pixel_t x, pixel_t y) const
{
    position pos = m_pos;

    pos += m_padding;
    pos += m_borders;
    return pos.is_point_inside(x, y);
}

bool litehtml::render_item::is_point_visible(pixel_t doc_x, pixel_t doc_y, pixel_t client_x, pixel_t client_y) const
{
    const auto self_position = src_el()->css().get_position();
    if(is_viewport_fixed())
    {
        return true;
    }

    // Content of a fixed element (or an absolutely positioned element whose containing block is fixed)
    // is painted in viewport coordinates.
    bool fixed_context = false;
    for(auto cur = parent(); cur; cur = cur->parent())
    {
        if(cur->is_viewport_fixed())
        {
            fixed_context = true;
            break;
        }
    }

    const pixel_t x = fixed_context ? client_x : doc_x;
    const pixel_t y = fixed_context ? client_y : doc_y;

    // Document position of a box; the ancestors' scroll offsets are applied like in draw_children().
    const auto placement = [](const render_item* item) {
        position pos = item->overflow_clip_box();
        if(item->is_viewport_fixed())
        {
            return pos;
        }
        for(auto cur = item->parent(); cur; cur = cur->parent())
        {
            pos.x += cur->m_pos.x - cur->get_scroll_left();
            pos.y += cur->m_pos.y - cur->get_scroll_top();
            if(cur->is_viewport_fixed())
            {
                break;
            }
        }
        return pos;
    };

    // An absolutely positioned element is not clipped by ancestors between itself and its containing
    // block; the containing block and every ancestor above it still apply.
    bool apply = !is_one_of(self_position, element_position_absolute, element_position_fixed);
    for(auto cur = parent(); cur; cur = cur->parent())
    {
        const auto cur_position = cur->css().get_position();
        if(cur->has_transform() || (self_position != element_position_fixed && cur_position != element_position_static))
        {
            apply = true;
        }
        if(apply && (cur->clips_overflow_x() || cur->clips_overflow_y()))
        {
            if(!cur->inside_overflow_clip(placement(cur.get()), x, y))
            {
                return false;
            }
        }
        if(cur->is_viewport_fixed())
        {
            break;
        }
    }
    return true;
}

bool litehtml::render_item::get_scrollbar_rect(bool vertical, pixel_t width, position& strip, position& thumb) const
{
    strip.clear();
    thumb.clear();
    if(!m_scroll_view || !is_visible() || width <= 0_px)
    {
        return false;
    }
    const position pad        = overflow_clip_box();
    const pixel_t  track_len  = vertical ? pad.height : pad.width;
    const pixel_t  max_scroll = vertical ? m_scroll_view->get_max_v_scroll()
                                         : m_scroll_view->get_max_h_scroll() - m_scroll_view->get_min_h_scroll();
    const pixel_t offset = vertical ? m_scroll_view->get_top()
                                    : m_scroll_view->get_left() - m_scroll_view->get_min_h_scroll();
    const pixel_t bar_width = std::min(width, vertical ? pad.width : pad.height);
    if(track_len <= 0_px || max_scroll <= 0_px || bar_width <= 0_px)
    {
        return false;
    }
    // The thumb length represents the visible part of the scrollable area; the minimum keeps it
    // draggable when the content is much larger than the viewport.
    const pixel_t min_thumb = std::min(3 * bar_width, track_len);
    const pixel_t thumb_len =
        std::clamp(track_len * track_len / (track_len + max_scroll), min_thumb, track_len);
    const pixel_t travel      = track_len - thumb_len;
    const pixel_t thumb_start = travel > 0_px ? std::clamp(offset / max_scroll * travel, 0_px, travel) : 0_px;
    const bool    rtl         = css().get_direction() == css_direction_rtl;

    if(vertical)
    {
        strip = position(rtl ? pad.left() : pad.right() - bar_width, pad.top(), bar_width, pad.height);
        thumb = position(strip.left(), strip.top() + thumb_start, bar_width, thumb_len);
    } else
    {
        strip = position(pad.left(), pad.bottom() - bar_width, pad.width, bar_width);
        thumb = position(strip.left() + thumb_start, strip.top(), thumb_len, bar_width);
    }
    return true;
}

void litehtml::render_item::get_rendering_boxes(const std::function<void(const position&)>& redraw_box,
                                                bool include_outline /* = true */) const
{
    pixel_t add_x = 0_px;
    pixel_t add_y = 0_px;

    if(!is_viewport_fixed())
    {
        auto cur_el = parent();

        while(cur_el)
        {
            if(cur_el->is_viewport_fixed())
            {
                position view_port;
                src_el()->get_document()->container()->get_viewport(view_port);
                add_x += cur_el->m_pos.x + view_port.left() - cur_el->get_scroll_left();
                add_y += cur_el->m_pos.y + view_port.top() - cur_el->get_scroll_top();
                break;
            }
            add_x  += cur_el->m_pos.x - cur_el->get_scroll_left();
            add_y  += cur_el->m_pos.y - cur_el->get_scroll_top();
            cur_el  = cur_el->parent();
        }
    } else
    {
        position view_port;
        src_el()->get_document()->container()->get_viewport(view_port);
        add_x = view_port.left();
        add_y = view_port.top();
    }

    // Outlines and text shadows are painted outside the border/text box, so they have to be part
    // of the reported area when the boxes are used for redraw invalidation.
    const pixel_t outline_extent = include_outline ? src_el()->css().outline_extent() : 0_px;
    const margins shadow_extents =
        include_outline ? ((src_el()->is_text() && src_el()->parent()) ? src_el()->parent()->css().text_shadow_extents()
                                                                       : src_el()->css().text_shadow_extents())
                        : margins{0_px, 0_px, 0_px, 0_px};
    const auto grow = [outline_extent, shadow_extents](position box) {
        const pixel_t l = std::max(outline_extent, shadow_extents.left);
        const pixel_t r = std::max(outline_extent, shadow_extents.right);
        const pixel_t t = std::max(outline_extent, shadow_extents.top);
        const pixel_t b = std::max(outline_extent, shadow_extents.bottom);
        box.x      -= l;
        box.y      -= t;
        box.width  += l + r;
        box.height += t + b;
        return box;
    };

    auto inline_processed = for_inline_boxes([&](const position& box, bool, bool) {
        position box_ = box;
        scroll_box(box_);
        box_.x += add_x;
        box_.y += add_y;
        redraw_box(grow(box_));
        return true;
    });

    if(!inline_processed)
    {
        if(!m_fragment_boxes.empty())
        {
            // A box split across columns is painted once per column, so every fragment has to be
            // redrawn; its own box only covers the first one.
            for(const auto& fragment : m_fragment_boxes)
            {
                position box = fragment;
                scroll_box(box);
                box.x += add_x;
                box.y += add_y;
                redraw_box(grow(box));
            }
            return;
        }

        position pos  = m_pos;
        pos          += m_padding;
        pos          += m_borders;
        pos.x        += add_x;
        pos.y        += add_y;
        redraw_box(grow(pos));
    }

    position part_box;
    if(include_outline && outline_extent > 0_px && outline_border_box(part_box))
    {
        scroll_box(part_box);
        part_box.x += add_x;
        part_box.y += add_y;
        redraw_box(grow(part_box));
    }
}

void litehtml::render_item::dump(litehtml::dumper& cout)
{
    cout.begin_node(src_el()->dump_get_name() + "{" + std::string(typeid(*this).name()) + "}");

    auto attrs = src_el()->dump_get_attrs();
    if(!attrs.empty())
    {
        cout.begin_attrs_group("attributes");
        for(const auto& attr : attrs)
        {
            cout.add_attr(std::get<0>(attr), std::get<1>(attr));
        }
        cout.end_attrs_group();
    }

    if(!m_children.empty())
    {
        cout.begin_attrs_group("children");
        for(const auto& el : m_children)
        {
            el->dump(cout);
        }
        cout.end_attrs_group();
    }

    cout.end_node();
}

litehtml::position litehtml::render_item::get_placement() const
{
    litehtml::position pos = m_pos;
    if(is_viewport_fixed())
    {
        position view_port;
        src_el()->get_document()->container()->get_viewport(view_port);
        pos.x += view_port.left();
        pos.y += view_port.top();
        return pos;
    }
    auto cur_el = parent();
    while(cur_el)
    {
        auto p  = cur_el->calc_placement();
        pos.x  += p.x;
        pos.y  += p.y;

        if(cur_el->is_viewport_fixed())
        {
            position view_port;
            src_el()->get_document()->container()->get_viewport(view_port);
            pos.x += view_port.left();
            pos.y += view_port.top();
            return pos;
        }

        cur_el = cur_el->parent();
    }
    return pos;
}

std::shared_ptr<litehtml::render_item> litehtml::render_item::init()
{
    src_el()->add_render(shared_from_this());

    for(auto& el : children())
    {
        el = el->init();
    }

    return shared_from_this();
}

void litehtml::render_item::calc_cb_length(const css_length& len, pixel_t percent_base,
                                           containing_block_context::typed_pixel& out_value) const
{
    if(!len.is_predefined())
    {
        if(len.has_percentage())
        {
            out_value.value = len.calc_percent(percent_base);
            out_value.type  = litehtml::containing_block_context::cbc_value_type_percentage;
        } else
        {
            out_value.value = src_el()->get_document()->to_pixels(len, css().get_font_metrics(), 0_px);
            out_value.type  = containing_block_context::cbc_value_type_absolute;
        }
    }
}

void litehtml::render_item::calc_cb_width(const css_length& len, pixel_t percent_base,
                                          containing_block_context::typed_pixel& out_value) const
{
    if(len.is_intrinsic_sizing())
    {
        auto available = percent_base;
        if(len.predef() == sizing_fit_content &&
           is_one_of(css().get_position(), element_position_absolute, element_position_fixed))
        {
            const auto& offsets = css().get_offsets();
            if(!offsets.left.is_predefined())
            {
                available -= offsets.left.calc_percent(percent_base);
            }
            if(!offsets.right.is_predefined())
            {
                available -= offsets.right.calc_percent(percent_base);
            }
        }
        out_value.value = resolve_intrinsic_width(len, available);
        out_value.type  = containing_block_context::cbc_value_type_absolute;
    } else
    {
        calc_cb_length(len, percent_base, out_value);
    }
}

litehtml::containing_block_context litehtml::render_item::content_box_for_children(
    const containing_block_context& containing_block_size) const
{
    containing_block_context ret = containing_block_size;
    if(ret.width.type != containing_block_context::cbc_value_type_auto)
    {
        // A border-box used width includes this box's padding and border; descendants resolve
        // percentages against its content box.
        ret.width.value = std::max(0_px, ret.width.value - box_sizing_width());
    }
    if(ret.height.type != containing_block_context::cbc_value_type_auto)
    {
        // A border-box used height includes this box's padding and border; descendants resolve
        // percentages against its content box.
        ret.height.value = std::max(0_px, ret.height.value - box_sizing_height());
        if(src_el()->get_document()->mode() == quirks_mode)
        {
            ret.quirks_height =
                ret.height_indefinite
                    ? containing_block_context::typed_pixel(0_px, containing_block_context::cbc_value_type_auto)
                    : ret.height;
        }
    } else if(src_el()->css().get_display() == display_table_cell)
    {
        // A cell's height is applied as a row minimum by the table algorithm rather than replacing
        // its content height, but an explicit height is the percentage base for its children.
        const auto& height = css().get_height();
        if(!height.is_predefined() && !height.has_percentage())
        {
            const pixel_t content_height =
                std::max(0_px, src_el()->get_document()->to_pixels(height, css().get_font_metrics(), 0_px) -
                                   box_sizing_height());
            ret.height = {content_height, containing_block_context::cbc_value_type_absolute};
        }
    }
    return ret;
}

std::optional<litehtml::pixel_t> litehtml::render_item::transferred_content_width(pixel_t content_height) const
{
    const auto& aspect = css().get_aspect_ratio();
    if(!aspect.has_ratio() || src_el()->is_replaced())
    {
        return std::nullopt;
    }
    const auto display = css().get_display();
    if(!is_one_of(display, display_block, display_list_item, display_inline_block, display_flex, display_inline_flex,
                  display_grid, display_inline_grid))
    {
        return std::nullopt;
    }
    const float   ratio      = aspect.value();
    const pixel_t box_width  = box_sizing_width();
    const pixel_t box_height = box_sizing_height();
    if(css().get_box_sizing() == box_sizing_border_box)
    {
        return std::max(0_px, (content_height + box_height) * ratio - box_width);
    }
    return std::max(0_px, content_height * ratio);
}

litehtml::containing_block_context litehtml::render_item::calculate_containing_block_context(
    const containing_block_context& cb_context) const
{
    containing_block_context ret;
    const auto               doc_mode = src_el()->get_document()->mode();
    ret.context_idx                   = cb_context.context_idx + 1;
    ret.quirks_height                 = cb_context.quirks_height;
    if(cb_context.height_indefinite)
    {
        ret.quirks_height = {0_px, containing_block_context::cbc_value_type_auto};
    }
    ret.width.value = ret.max_width.value = cb_context.width.value;
    if(!is_one_of(src_el()->css().get_position(), element_position_absolute, element_position_fixed))
    {
        ret.height.value = cb_context.height.value - content_offset_height();
        if(ret.height.value < 0_px)
        {
            ret.height.value = 0_px;
        }
    }
    bool abs_fills_width =
        is_one_of(src_el()->css().get_position(), element_position_absolute, element_position_fixed) &&
        !src_el()->css().get_offsets().left.is_predefined() && !src_el()->css().get_offsets().right.is_predefined();
    if(!abs_fills_width &&
       (src_el()->is_float() || src_el()->is_inline_box() || src_el()->tag() == _button_ ||
        is_one_of(src_el()->css().get_position(), element_position_absolute, element_position_fixed)))
    {
        auto minimum = get_intrinsic_min_size().width;
        auto maximum = get_intrinsic_max_size().width;
        if(cb_context.outline_percentage_width && !src_el()->is_replaced())
        {
            // Intrinsic outlines were measured with percentage padding and margins set to zero.
            minimum = m_intrinsic_content_min_width + content_offset_width();
            maximum = m_intrinsic_content_max_width + content_offset_width();
        }
        ret.width.value = std::min(cb_context.width.value, maximum);
        ret.width.value = std::max(ret.width.value, minimum);
    }
    ret.max_width.value -= content_offset_width();
    ret.width.value     -= content_offset_width();
    if(ret.max_width.value < 0_px)
    {
        ret.max_width.value = 0_px;
    }
    if(ret.width.value < 0_px)
    {
        ret.width.value = 0_px;
    }

    // Calculate width if css property is not auto
    // We have to use aut value for display_table_cell also.
    if(src_el()->css().get_display() != display_table_cell)
    {
        auto par = parent();
        if((cb_context.size_mode & containing_block_context::size_mode_exact_width) != 0)
        {
            ret.width.value = cb_context.width;
            ret.width.type  = containing_block_context::cbc_value_type_absolute;
        } else
        {
            calc_cb_width(css().get_width(), cb_context.width, ret.width);
        }
        if((cb_context.size_mode & containing_block_context::size_mode_exact_height) != 0)
        {
            ret.height.value = cb_context.height;
            ret.height.type  = containing_block_context::cbc_value_type_absolute;
            ret.height_indefinite =
                (cb_context.size_mode & containing_block_context::size_mode_indefinite_height) != 0;
        } else if((cb_context.size_mode & containing_block_context::size_mode_ignore_css_height) == 0)
        {
            const auto& height     = css().get_height();
            const bool out_of_flow = is_one_of(css().get_position(), element_position_absolute, element_position_fixed);
            const auto& percentage_base = out_of_flow ? cb_context.height : cb_context.height_for_percentages(doc_mode);
            const bool  unresolved_percentage = !height.is_predefined() && height.has_percentage() &&
                                                percentage_base.type == containing_block_context::cbc_value_type_auto &&
                                                !out_of_flow;
            if(!unresolved_percentage)
            {
                calc_cb_length(height, percentage_base.value, ret.height);
            }
        } else
        {
            ret.height.type = containing_block_context::cbc_value_type_auto;
        }
        if(ret.width.type != containing_block_context::cbc_value_type_auto && src_el()->is_root())
        {
            ret.width.value -= content_offset_width();
        }
        if(ret.height.type != containing_block_context::cbc_value_type_auto && src_el()->is_root())
        {
            ret.height.value -= content_offset_height();
        }
    }
    ret.render_width = ret.width;

    if(src_el()->css().get_display() != display_table_cell || !css().get_min_width().is_intrinsic_sizing())
    {
        calc_cb_width(css().get_min_width(), cb_context.width, ret.min_width);
    }
    if(src_el()->css().get_display() != display_table_cell || !css().get_max_width().is_intrinsic_sizing())
    {
        calc_cb_width(css().get_max_width(), cb_context.width, ret.max_width);
    }

    // In standards mode, an available height is not a definite percentage base.
    const bool unresolved_height_base =
        (cb_context.height_indefinite ||
         (doc_mode != quirks_mode && cb_context.height.type == containing_block_context::cbc_value_type_auto)) &&
        !is_one_of(css().get_position(), element_position_absolute, element_position_fixed);
    if(!unresolved_height_base || !css().get_min_height().has_percentage())
    {
        calc_cb_length(css().get_min_height(), cb_context.height, ret.min_height);
    }
    if(!unresolved_height_base || !css().get_max_height().has_percentage())
    {
        calc_cb_length(css().get_max_height(), cb_context.height, ret.max_height);
    }

    // Issue #459: a flex item is rendered to its resolved main size via
    // size_mode_exact_width. For a row-direction flex container the flex algorithm
    // has already clamped the item's main size by its min/max-width, resolved
    // against the flex container's width (see
    // flex_item_row_direction::direction_specific_init). Re-applying a *percentage*
    // min/max-width here would resolve it against the item's own exact size
    // (cb_context.width == the assigned main size) instead of the container, and
    // because the item is rendered more than once (flex_line::init, then
    // align_stretch) the error compounds and the item collapses towards its content
    // width. So skip the width clamp on that exact-width pass.
    if((cb_context.size_mode & containing_block_context::size_mode_exact_width) != 0)
    {
        auto par = parent();
        if(par && is_one_of(par->css().get_display(), display_flex, display_inline_flex) &&
           is_one_of(par->css().get_flex_direction(), flex_direction_row, flex_direction_row_reverse))
        {
            ret.min_width.type = containing_block_context::cbc_value_type_none;
            ret.max_width.type = containing_block_context::cbc_value_type_none;
        }
    }

    ret.unclamped_render_width = ret.render_width.value;

    // An auto width is already a content width, so border-box limits must exclude padding and borders.
    const pixel_t auto_width_sizing =
        ret.width.type == containing_block_context::cbc_value_type_auto ? box_sizing_width() : 0_px;
    const auto apply_min_width = [&]() {
        if(is_one_of(ret.min_width.type, containing_block_context::cbc_value_type_percentage,
                     containing_block_context::cbc_value_type_absolute))
        {
            ret.width.value = ret.render_width.value =
                std::max(ret.render_width.value, ret.min_width.value - auto_width_sizing);
        }
    };
    const auto apply_max_width = [&]() {
        if(is_one_of(ret.max_width.type, containing_block_context::cbc_value_type_percentage,
                     containing_block_context::cbc_value_type_absolute))
        {
            ret.width.value = ret.render_width.value =
                std::min(ret.render_width.value, ret.max_width.value - auto_width_sizing);
        }
    };
    apply_max_width();
    apply_min_width();

    // Fix box sizing
    if(ret.width.type != containing_block_context::cbc_value_type_auto)
    {
        ret.render_width            = ret.width.value - box_sizing_width();
        ret.unclamped_render_width -= box_sizing_width();
    }
    if(ret.min_width.type != containing_block_context::cbc_value_type_none)
    {
        ret.min_width.value -= box_sizing_width();
    }
    if(ret.max_width.type != containing_block_context::cbc_value_type_none)
    {
        ret.max_width.value -= box_sizing_width();
    }
    if(ret.min_height.type != containing_block_context::cbc_value_type_none)
    {
        ret.min_height.value -= box_sizing_height();
    }
    if(ret.max_height.type != containing_block_context::cbc_value_type_none)
    {
        ret.max_height.value -= box_sizing_height();
    }

    if(doc_mode == quirks_mode)
    {
        if(ret.height.type != containing_block_context::cbc_value_type_auto)
        {
            ret.quirks_height = ret.height;
        } else
        {
            const bool out_of_flow = is_one_of(css().get_position(), element_position_absolute, element_position_fixed);
            const bool auto_height = css().get_height().is_auto_or_none();
            // Auto-height html and body boxes can fill the viewport in quirks mode.
            if(auto_height && !out_of_flow && css().get_float() == float_none &&
               (src_el()->is_root() || src_el()->is_body()))
            {
                ret.quirks_height = {ret.height.value, containing_block_context::cbc_value_type_absolute};
            } else if(!auto_height || out_of_flow ||
                      !is_one_of(css().get_display(), display_block, display_inline_block, display_list_item,
                                 display_table_caption))
            {
                ret.quirks_height.type = containing_block_context::cbc_value_type_auto;
            }
        }
        if(ret.height_indefinite)
        {
            ret.quirks_height = {0_px, containing_block_context::cbc_value_type_auto};
        }
    }

    return ret;
}

std::tuple<litehtml::pixel_t, litehtml::pixel_t> litehtml::render_item::element_static_offset(
    const std::shared_ptr<litehtml::render_item>& el)
{
    pixel_t offset_x = 0_px;
    pixel_t offset_y = 0_px;
    auto    cur_el   = el->parent();
    auto    this_el  = !el->is_viewport_fixed() ? shared_from_this() : src_el()->get_document()->root_render();
    while(cur_el && cur_el != this_el)
    {
        offset_x += cur_el->m_pos.x;
        offset_y += cur_el->m_pos.y;
        cur_el    = cur_el->parent();
    }

    if(el->is_viewport_fixed() || (is_root() && !src_el()->is_positioned() && !has_transform()))
    {
        offset_x += this_el->m_pos.x;
        offset_y += this_el->m_pos.y;
    } else
    {
        offset_x += m_padding.left;
        offset_y += m_padding.top;
    }

    return {offset_x, offset_y};
}

void litehtml::render_item::y_shift(pixel_t delta)
{
    m_pos.y += delta;
}

void litehtml::render_item::fragment_atoms(pixel_t /*x*/, pixel_t y, std::vector<fragment_atom>& atoms) const
{
    push_self_fragment_atom(y, atoms);
}

void litehtml::render_item::push_self_fragment_atom(pixel_t y, std::vector<fragment_atom>& atoms) const
{
    // A box that doesn't know how to break is a single unbreakable atom. Its occupied space is the
    // border box; the margins are the gap between consecutive atoms.
    fragment_atom atom;
    atom.top    = y - m_borders.top - m_padding.top;
    atom.bottom = atom.top + m_pos.height + m_padding.height() + m_borders.height();
    atom.owner  = const_cast<render_item*>(this);
    atom.index  = 0;
    atoms.push_back(atom);
}

bool litehtml::render_item::first_fragment_shift(const fragment_shifts& shifts, fragment_shift& shift) const
{
    const auto iter = shifts.find(this);
    if(iter == shifts.end() || iter->second.empty())
    {
        return false;
    }
    shift = iter->second.front();
    return true;
}

bool litehtml::render_item::last_fragment_shift(const fragment_shifts& shifts, fragment_shift& shift) const
{
    const auto iter = shifts.find(this);
    if(iter == shifts.end() || iter->second.empty())
    {
        return false;
    }
    shift = iter->second.back();
    return true;
}

void litehtml::render_item::apply_fragment_shifts(const fragment_shifts& shifts, const fragment_shift& parent_shift)
{
    fragment_shift shift = parent_shift;
    first_fragment_shift(shifts, shift);
    m_pos.x += shift.dx - parent_shift.dx;
    m_pos.y += shift.dy - parent_shift.dy;
}

void litehtml::render_item::clip_to_first_column(const fragment_shifts& shifts, pixel_t /*x*/, pixel_t y,
                                                 pixel_t column_bottom)
{
    fragment_shift first;
    fragment_shift last;
    if(!first_fragment_shift(shifts, first) || !last_fragment_shift(shifts, last) || first.dx == last.dx)
    {
        return; // no content of its own, or the whole content is in one column
    }
    // The box is cut at the column it starts in; the rest of it is painted as further fragments.
    if(css().get_box_decoration_break() == box_decoration_break_clone && !m_fragment_boxes.empty())
    {
        m_pos.height = std::max(0_px, m_fragment_boxes.front().bottom() - m_padding.bottom - m_borders.bottom);
    } else
    {
        m_pos.height = std::max(0_px, column_bottom - y);
    }
}
