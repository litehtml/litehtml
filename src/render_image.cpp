#include "render_image.h"
#include "document.h"
#include "types.h"
#include <algorithm>
#include <optional>

namespace
{
    struct image_aspect_ratio
    {
        float ratio     = 0.0f;
        bool  preferred = false; // CSS aspect-ratio, applied to the box specified by box-sizing
    };

    image_aspect_ratio effective_image_ratio(const litehtml::css_properties& css, const litehtml::size& sz,
                                             bool keep_natural)
    {
        const auto& ar      = css.get_aspect_ratio();
        const bool  natural = keep_natural && sz.width.value() > 0.0f && sz.height.value() > 0.0f;
        if(ar.auto_ratio && natural)
        {
            return {sz.width.value() / sz.height.value(), false};
        }
        if(ar.has_ratio())
        {
            return {ar.value(), true};
        }
        if(natural)
        {
            return {sz.width.value() / sz.height.value(), false};
        }
        return {};
    }
} // namespace

std::optional<litehtml::pixel_t> litehtml::render_item_image::transferred_content_width(pixel_t content_height) const
{
    litehtml::size sz;
    src_el()->get_content_size(sz, 0_px);
    const bool keep_ratio = src_el()->get_control_type() == control_type::none && src_el()->has_intrinsic_ratio();
    const auto ratio      = effective_image_ratio(css(), sz, keep_ratio);
    if(ratio.ratio <= 0.0f)
    {
        return std::nullopt;
    }
    const bool    border_box   = css().get_box_sizing() == box_sizing_border_box;
    const pixel_t extra_width  = m_padding.width() + m_borders.width();
    const pixel_t extra_height = m_padding.height() + m_borders.height();
    if(ratio.preferred)
    {
        if(border_box)
        {
            return std::max(0_px, (content_height + extra_height) * ratio.ratio - extra_width);
        }
        return std::max(0_px, content_height * ratio.ratio);
    }
    return sz.height != 0_px ? std::max(0_px, content_height * sz.width / sz.height) : sz.width;
}

litehtml::pixel_t litehtml::render_item_image::_render(pixel_t x, pixel_t y,
                                                       const containing_block_context& containing_block_size,
                                                       formatting_context* /*fmt_ctx*/, bool /*second_pass*/)
{
    pixel_t                  parent_width = containing_block_size.width;
    containing_block_context self_size    = calculate_containing_block_context(containing_block_size);

    calc_outlines(containing_block_size.outline_width());

    m_pos.move_to(x, y);

    document::ptr doc = src_el()->get_document();

    litehtml::size sz;
    src_el()->get_content_size(sz, containing_block_size.width);

    m_pos.width  = sz.width;
    m_pos.height = sz.height;

    src_el()->css().line_height().computed_value = height();

    const bool    keep_ratio   = src_el()->get_control_type() == control_type::none && src_el()->has_intrinsic_ratio();
    const auto    ratio        = effective_image_ratio(css(), sz, keep_ratio);
    const bool    border_box   = css().get_box_sizing() == box_sizing_border_box;
    const pixel_t extra_width  = m_padding.width() + m_borders.width();
    const pixel_t extra_height = m_padding.height() + m_borders.height();
    const auto    height_from_width = [&](pixel_t value) -> pixel_t {
        if(ratio.preferred)
        {
            if(border_box)
            {
                return std::max(0_px, (value + extra_width) / ratio.ratio - extra_height);
            }
            return std::max(0_px, value / ratio.ratio);
        }
        return sz.width != 0_px ? value * sz.height / sz.width : sz.height;
    };
    const auto width_from_height = [&](pixel_t value) -> pixel_t {
        if(ratio.preferred)
        {
            if(border_box)
            {
                return std::max(0_px, (value + extra_height) * ratio.ratio - extra_width);
            }
            return std::max(0_px, value * ratio.ratio);
        }
        return sz.height != 0_px ? value * sz.width / sz.height : sz.width;
    };

    const auto& width                  = css().get_width();
    const auto& height                 = css().get_height();
    const auto& min_width              = css().get_min_width();
    const auto& max_width              = css().get_max_width();
    const auto& min_height             = css().get_min_height();
    const auto& max_height             = css().get_max_height();
    const bool  intrinsic_width_limit  = min_width.is_intrinsic_sizing() || max_width.is_intrinsic_sizing();
    const bool  intrinsic_height_limit = min_height.is_intrinsic_sizing() || max_height.is_intrinsic_sizing();
    if(width.is_intrinsic_sizing() || height.is_intrinsic_sizing() || intrinsic_width_limit || intrinsic_height_limit)
    {
        const bool exact_width =
            (containing_block_size.size_mode & containing_block_context::size_mode_exact_width) != 0;
        const bool exact_height =
            (containing_block_size.size_mode & containing_block_context::size_mode_exact_height) != 0;
        const bool definite_width = exact_width || !width.is_predefined();
        const bool definite_height =
            exact_height ||
            (!height.is_predefined() && self_size.height.type != containing_block_context::cbc_value_type_auto);
        const pixel_t preferred_width =
            std::max(0_px, (exact_width ? containing_block_size.width.value : width.calc_percent(parent_width)) -
                               box_sizing_width());
        const pixel_t preferred_height = std::max(0_px, self_size.height.value - box_sizing_height());
        const auto&   height_base      = containing_block_size.height_for_percentages(doc->mode());
        const bool    height_base_definite =
            height_base.type != containing_block_context::cbc_value_type_auto ||
            is_one_of(css().get_position(), element_position_absolute, element_position_fixed);
        const auto numeric_bound = [&](const css_length& value, pixel_t base, pixel_t box,
                                       bool definite) -> std::optional<pixel_t> {
            if(value.is_predefined() || (value.has_percentage() && !definite))
            {
                return std::nullopt;
            }
            return std::max(0_px, doc->to_pixels(value, css().get_font_metrics(), base) - box);
        };
        const auto numeric_min_width = numeric_bound(min_width, parent_width, box_sizing_width(), true);
        const auto numeric_max_width = numeric_bound(max_width, parent_width, box_sizing_width(), true);
        const auto numeric_min_height =
            numeric_bound(min_height, height_base.value, box_sizing_height(), height_base_definite);
        const auto numeric_max_height =
            numeric_bound(max_height, height_base.value, box_sizing_height(), height_base_definite);
        const auto clamp = [](pixel_t value, const std::optional<pixel_t>& minimum,
                              const std::optional<pixel_t>& maximum) {
            if(maximum)
            {
                value = std::min(value, *maximum);
            }
            if(minimum)
            {
                value = std::max(value, *minimum);
            }
            return value;
        };
        const pixel_t reference_width =
            clamp(definite_width ? preferred_width : sz.width,
                  min_width.is_intrinsic_sizing() ? std::optional<pixel_t>(sz.width) : numeric_min_width,
                  max_width.is_intrinsic_sizing() ? std::optional<pixel_t>(sz.width) : numeric_max_width);
        const pixel_t reference_height =
            clamp(definite_height ? preferred_height : sz.height,
                  min_height.is_intrinsic_sizing() ? std::optional<pixel_t>(sz.height) : numeric_min_height,
                  max_height.is_intrinsic_sizing() ? std::optional<pixel_t>(sz.height) : numeric_max_height);
        const auto intrinsic_width  = width_from_height(reference_height);
        const auto intrinsic_height = height_from_width(reference_width);
        m_intrinsic_content_height  = intrinsic_height;
        const std::optional<pixel_t> used_min_width =
            min_width.is_intrinsic_sizing() ? std::optional<pixel_t>(intrinsic_width) : numeric_min_width;
        const std::optional<pixel_t> used_max_width =
            max_width.is_intrinsic_sizing() ? std::optional<pixel_t>(intrinsic_width) : numeric_max_width;
        const std::optional<pixel_t> used_min_height =
            min_height.is_intrinsic_sizing() ? std::optional<pixel_t>(intrinsic_height) : numeric_min_height;
        const std::optional<pixel_t> used_max_height =
            max_height.is_intrinsic_sizing() ? std::optional<pixel_t>(intrinsic_height) : numeric_max_height;

        if(definite_width && definite_height)
        {
            m_pos.width  = clamp(preferred_width, used_min_width, used_max_width);
            m_pos.height = clamp(preferred_height, used_min_height, used_max_height);
        } else if(definite_width)
        {
            m_pos.width  = clamp(preferred_width, used_min_width, used_max_width);
            m_pos.height = clamp(height_from_width(m_pos.width), used_min_height, used_max_height);
        } else if(definite_height)
        {
            m_pos.height = clamp(preferred_height, used_min_height, used_max_height);
            m_pos.width  = clamp(width_from_height(m_pos.height), used_min_width, used_max_width);
        } else
        {
            m_pos.width  = clamp(sz.width, used_min_width, used_max_width);
            m_pos.height = height_from_width(m_pos.width);
            if(ratio.preferred)
            {
                m_pos.height = clamp(m_pos.height, used_min_height, used_max_height);
                m_pos.width  = clamp(width_from_height(m_pos.height), used_min_width, used_max_width);
            } else
            {
                if(m_pos.width == sz.width)
                {
                    m_pos.height = clamp(sz.height, used_min_height, used_max_height);
                    m_pos.width  = width_from_height(m_pos.height);
                }
                m_pos.width  = clamp(m_pos.width, used_min_width, used_max_width);
                m_pos.height = clamp(m_pos.height, used_min_height, used_max_height);
            }
        }

        m_pos.x += content_offset_left();
        m_pos.y += content_offset_top();
        return m_pos.width + content_offset_width();
    }

    const bool height_is_auto = src_el()->css().get_height().is_predefined() ||
                                self_size.height.type == containing_block_context::cbc_value_type_auto;
    // The CSS sizes are box sizes: for a border-box element the paddings and the borders have to be
    // removed from them to get the content size stored in m_pos.
    const pixel_t bs_width  = box_sizing_width();
    const pixel_t bs_height = box_sizing_height();
    // Browsers stretch form controls as flex items; replaced images stretch only when the parent
    // explicitly requests box-alignment stretch. The default stylesheet must not stop an auto-sized
    // control from filling the flex line when the layout passes an exact size for the stretched item.
    const bool stretchable_control = !is_one_of(src_el()->get_control_type(), control_type::none, control_type::image);
    // Explicit box-alignment stretch (grid/flex) is the only request that should reach the image
    // path for a replaced element with an intrinsic ratio; other layouts also use exact-size modes.
    const bool alignment_stretch =
        (containing_block_size.size_mode & containing_block_context::size_mode_alignment_stretch) != 0;
    const bool stretchable_image = alignment_stretch && keep_ratio;
    const bool stretchable       = stretchable_control || stretchable_image;
    const bool stretch_width =
        stretchable && src_el()->css().get_width().is_auto_or_none() &&
        (containing_block_size.size_mode & containing_block_context::size_mode_exact_width) != 0;
    const bool stretch_height =
        stretchable && height_is_auto &&
        (containing_block_size.size_mode & containing_block_context::size_mode_exact_height) != 0;
    const auto& height_base = containing_block_size.height_for_percentages(doc->mode());
    const bool  height_base_definite =
        height_base.type != containing_block_context::cbc_value_type_auto ||
        is_one_of(css().get_position(), element_position_absolute, element_position_fixed);
    const auto px_length = [&](const css_length& len, pixel_t base) {
        return doc->to_pixels(len, css().get_font_metrics(), base);
    };
    const auto clamp_width = [&](pixel_t value) {
        if(!max_width.is_predefined())
        {
            value = std::min(value, std::max(0_px, px_length(max_width, parent_width) - bs_width));
        }
        if(!min_width.is_predefined())
        {
            value = std::max(value, std::max(0_px, px_length(min_width, parent_width) - bs_width));
        }
        return value;
    };
    const auto clamp_height = [&](pixel_t value) {
        if(!max_height.is_predefined() && (!max_height.has_percentage() || height_base_definite))
        {
            value =
                std::min(value, std::max(0_px, calc_max_height(sz.height, containing_block_size.height) - bs_height));
        }
        if(!min_height.is_predefined() && (!min_height.has_percentage() || height_base_definite))
        {
            value = std::max(value, std::max(0_px, px_length(min_height, height_base.value) - bs_height));
        }
        return value;
    };

    const bool exact_width =
        (containing_block_size.size_mode & containing_block_context::size_mode_exact_width) != 0;
    const pixel_t specified_width =
        exact_width ? containing_block_size.width.value - bs_width
                    : src_el()->css().get_width().calc_percent(parent_width) - bs_width;

    if(height_is_auto && src_el()->css().get_width().is_predefined())
    {
        if(ratio.preferred)
        {
            m_pos.width  = clamp_width(sz.width);
            m_pos.height = clamp_height(height_from_width(m_pos.width));
            m_pos.width  = clamp_width(width_from_height(m_pos.height));
        } else
        {
            m_pos.height = clamp_height(sz.height);
            m_pos.width  = clamp_width(sz.width);

            if(keep_ratio)
            {
                if(m_pos.width != sz.width && sz.width != 0_px)
                {
                    m_pos.height = clamp_height(m_pos.width * sz.height / sz.width);
                }
                if(m_pos.height != sz.height && sz.height != 0_px)
                {
                    m_pos.width = clamp_width(m_pos.height * sz.width / sz.height);
                }
            }
        }
    } else if(!height_is_auto && src_el()->css().get_width().is_predefined())
    {
        m_pos.height = clamp_height(self_size.height.value - bs_height);

        if(ratio.preferred)
        {
            m_pos.width = clamp_width(width_from_height(m_pos.height));
        } else if(keep_ratio && sz.height != 0_px)
        {
            m_pos.width = clamp_width(m_pos.height * sz.width / sz.height);
        } else
        {
            m_pos.width = clamp_width(sz.width);
        }
    } else if(height_is_auto && !src_el()->css().get_width().is_predefined())
    {
        m_pos.width = clamp_width(specified_width);

        if(ratio.preferred)
        {
            m_pos.height = clamp_height(height_from_width(m_pos.width));
        } else if(keep_ratio && sz.width != 0_px)
        {
            m_pos.height = clamp_height(m_pos.width * sz.height / sz.width);
        } else
        {
            m_pos.height = clamp_height(sz.height);
        }
    } else
    {
        m_pos.width  = clamp_width(specified_width);
        m_pos.height = clamp_height(self_size.height.value - bs_height);
    }

    if(stretch_width && stretch_height)
    {
        m_pos.width  = clamp_width(containing_block_size.width.value - bs_width);
        m_pos.height = clamp_height(containing_block_size.height.value - bs_height);
    } else if(stretch_width)
    {
        m_pos.width = clamp_width(containing_block_size.width.value - bs_width);
        if(stretchable_image && height_is_auto)
        {
            m_pos.height = clamp_height(height_from_width(m_pos.width));
        }
    } else if(stretch_height)
    {
        m_pos.height = clamp_height(containing_block_size.height.value - bs_height);
        if(stretchable_image && src_el()->css().get_width().is_auto_or_none())
        {
            m_pos.width = clamp_width(width_from_height(m_pos.height));
        }
    }

    m_pos.x += content_offset_left();
    m_pos.y += content_offset_top();

    return m_pos.width + content_offset_width();
}

litehtml::pixel_t litehtml::render_item_image::calc_max_height(pixel_t image_height, pixel_t containing_block_height)
{
    document::ptr doc = src_el()->get_document();
    return doc->to_pixels(css().get_max_height(), css().get_font_metrics(),
                          containing_block_height == 0_px ? image_height : containing_block_height);
}

void litehtml::render_item_image::calc_intrinsic_size()
{
    litehtml::size sz;

    src_el()->get_content_size(sz, 0_px);

    const auto doc = src_el()->get_document();
    const auto fm  = css().get_font_metrics();

    const bool    keep_ratio   = src_el()->get_control_type() == control_type::none && src_el()->has_intrinsic_ratio();
    const auto    ratio        = effective_image_ratio(css(), sz, keep_ratio);
    const bool    border_box   = css().get_box_sizing() == box_sizing_border_box;
    const pixel_t extra_width  = m_padding.width() + m_borders.width();
    const pixel_t extra_height = m_padding.height() + m_borders.height();
    const auto    height_from_width = [&](pixel_t value) -> pixel_t {
        if(ratio.preferred)
        {
            if(border_box)
            {
                return std::max(0_px, (value + extra_width) / ratio.ratio - extra_height);
            }
            return std::max(0_px, value / ratio.ratio);
        }
        return sz.width != 0_px ? value * sz.height / sz.width : sz.height;
    };
    const auto width_from_height = [&](pixel_t value) -> pixel_t {
        if(ratio.preferred)
        {
            if(border_box)
            {
                return std::max(0_px, (value + extra_height) * ratio.ratio - extra_width);
            }
            return std::max(0_px, value * ratio.ratio);
        }
        return sz.height != 0_px ? value * sz.width / sz.height : sz.width;
    };

    const auto bound = [&](const css_length& value, pixel_t box) -> std::optional<pixel_t> {
        if(value.is_predefined() || value.has_percentage() || value.is_intrinsic_sizing())
        {
            return std::nullopt;
        }
        return std::max(0_px, doc->to_pixels(value, fm, 0_px) - box);
    };

    const auto& width  = css().get_width();
    const auto& height = css().get_height();
    pixel_t     intrinsic_width;
    pixel_t     intrinsic_height;
    if(ratio.preferred)
    {
        pixel_t content_width = sz.width;
        if(!width.is_predefined() && !width.has_percentage())
        {
            content_width = std::max(0_px, doc->to_pixels(width, fm, 0_px) - box_sizing_width());
        }
        if(const auto maximum = bound(css().get_max_width(), box_sizing_width()))
        {
            content_width = std::min(content_width, *maximum);
        }
        if(const auto minimum = bound(css().get_min_width(), box_sizing_width()))
        {
            content_width = std::max(content_width, *minimum);
        }

        if(!height.is_predefined() && !height.has_percentage())
        {
            pixel_t content_height = std::max(0_px, doc->to_pixels(height, fm, 0_px) - box_sizing_height());
            if(const auto maximum = bound(css().get_max_height(), box_sizing_height()))
            {
                content_height = std::min(content_height, *maximum);
            }
            if(const auto minimum = bound(css().get_min_height(), box_sizing_height()))
            {
                content_height = std::max(content_height, *minimum);
            }
            intrinsic_width  = width_from_height(content_height);
            intrinsic_height = content_height;
        } else
        {
            intrinsic_width  = content_width;
            intrinsic_height = height_from_width(content_width);
        }

        if(const auto maximum = bound(css().get_max_width(), box_sizing_width()))
        {
            intrinsic_width = std::min(intrinsic_width, *maximum);
        }
        if(const auto minimum = bound(css().get_min_width(), box_sizing_width()))
        {
            intrinsic_width = std::max(intrinsic_width, *minimum);
        }
        if(const auto maximum = bound(css().get_max_height(), box_sizing_height()))
        {
            intrinsic_height = std::min(intrinsic_height, *maximum);
        }
        if(const auto minimum = bound(css().get_min_height(), box_sizing_height()))
        {
            intrinsic_height = std::max(intrinsic_height, *minimum);
        }
    } else
    {
        const auto height_bound = [&](const css_length& value) -> std::optional<pixel_t> {
            if(value.is_intrinsic_sizing())
            {
                return sz.height;
            }
            if(value.is_predefined() || value.has_percentage())
            {
                return std::nullopt;
            }
            return std::max(0_px, doc->to_pixels(value, fm, 0_px) - box_sizing_height());
        };

        // The content height the aspect ratio converts from: a definite height, or the intrinsic
        // height when height is auto, clamped by the definite min/max-height.
        pixel_t content_height = sz.height;
        if(!height.is_predefined() && !height.has_percentage())
        {
            content_height = std::max(0_px, doc->to_pixels(height, fm, 0_px) - box_sizing_height());
        }
        if(const auto maximum = height_bound(css().get_max_height()))
        {
            content_height = std::min(content_height, *maximum);
        }
        if(const auto minimum = height_bound(css().get_min_height()))
        {
            content_height = std::max(content_height, *minimum);
        }
        // The aspect ratio couples the width with the cross-axis constraints even when a width is
        // specified; flex items use this as their transferred minimum size (CSS Flexbox 1 4.5).
        intrinsic_width = sz.height != 0_px ? content_height * sz.width / sz.height : sz.width;

        // The intrinsic size is a content size, while the min/max sizes are box sizes: for a border-box
        // element the paddings and the borders have to be removed from them. The generic clamp in
        // render_item::update_intrinsic_size() skips inline elements, so it is done here as well.
        if(const auto maximum = bound(css().get_max_width(), box_sizing_width()))
        {
            intrinsic_width = std::min(intrinsic_width, *maximum);
        }
        if(const auto minimum = bound(css().get_min_width(), box_sizing_width()))
        {
            intrinsic_width = std::max(intrinsic_width, *minimum);
        }
        if(const auto maximum = bound(css().get_max_height(), box_sizing_height()))
        {
            sz.height = std::min(sz.height, *maximum);
        }
        if(const auto minimum = bound(css().get_min_height(), box_sizing_height()))
        {
            sz.height = std::max(sz.height, *minimum);
        }
        intrinsic_height = sz.height;
    }

    // A render item's intrinsic size is an outer size (see render_item::update_intrinsic_size()),
    // while the intrinsic size of a replaced element is the size of its content box. The flex, grid
    // and inline layouts size a replaced element from its intrinsic size, so the paddings, the
    // borders and the margins have to be added; otherwise e.g. a padded submit button loses them.
    m_intrinsic_min_size.width = m_intrinsic_max_size.width = intrinsic_width + content_offset_width();
    // Cyclic percentage widths and max-widths make replaced content compressible, but its
    // minimum width and outer offsets still contribute to ancestor automatic minimum sizes.
    if((!width.is_predefined() && width.has_percentage()) ||
       (!css().get_max_width().is_predefined() && css().get_max_width().has_percentage()))
    {
        m_intrinsic_min_size.width =
            bound(css().get_min_width(), box_sizing_width()).value_or(0_px) + content_offset_width();
    }
    m_intrinsic_min_size.height = m_intrinsic_max_size.height = intrinsic_height + content_offset_height();
}
