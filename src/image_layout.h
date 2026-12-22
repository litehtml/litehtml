#ifndef LITEHTML_IMAGE_LAYOUT_H
#define LITEHTML_IMAGE_LAYOUT_H

#include "litehtml/css_properties.h"

namespace litehtml
{
    // An image can be redrawn without a new layout only when neither of its axes can depend on the
    // decoded image dimensions. A percentage height can still resolve to auto against an indefinite
    // containing block, intrinsic min/max sizes use the intrinsic aspect ratio, and a percentage
    // max-height falls back to the decoded image height when the containing block has no height.
    inline bool image_can_redraw_on_ready(const css_properties& css)
    {
        const auto definite = [](const css_length& value) { return !value.is_predefined() && !value.has_percentage(); };
        const auto intrinsic_limit = [](const css_length& value) { return value.is_intrinsic_sizing(); };

        return definite(css.get_width()) && definite(css.get_height()) && !intrinsic_limit(css.get_min_width()) &&
               !intrinsic_limit(css.get_max_width()) && !intrinsic_limit(css.get_min_height()) &&
               !intrinsic_limit(css.get_max_height()) && !css.get_max_height().has_percentage();
    }
} // namespace litehtml

#endif // LITEHTML_IMAGE_LAYOUT_H
