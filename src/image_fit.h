#ifndef LITEHTML_IMAGE_FIT_H
#define LITEHTML_IMAGE_FIT_H

#include "litehtml/css_length.h"
#include "litehtml/css_values.h"
#include "litehtml/pixel_type.h"
#include "litehtml/types.h"
#include <algorithm>

namespace litehtml
{
    // Computes the replaced-content rectangle inside the content box for CSS object-fit/object-position.
    inline position calc_object_fit_box(const position& content_box, const size& intrinsic_size, object_fit fit,
                                        const length_vector& object_position)
    {
        if(fit == object_fit_fill || content_box.width <= 0_px || content_box.height <= 0_px ||
           intrinsic_size.width <= 0_px || intrinsic_size.height <= 0_px)
        {
            return content_box;
        }

        pixel_t width  = content_box.width;
        pixel_t height = content_box.height;

        switch(fit)
        {
        case object_fit_contain:
            {
                const pixel_t scale =
                    std::min(content_box.width / intrinsic_size.width, content_box.height / intrinsic_size.height);
                width  = intrinsic_size.width * scale;
                height = intrinsic_size.height * scale;
            }
            break;
        case object_fit_cover:
            {
                const pixel_t scale =
                    std::max(content_box.width / intrinsic_size.width, content_box.height / intrinsic_size.height);
                width  = intrinsic_size.width * scale;
                height = intrinsic_size.height * scale;
            }
            break;
        case object_fit_none:
            width  = intrinsic_size.width;
            height = intrinsic_size.height;
            break;
        case object_fit_scale_down:
            {
                const pixel_t scale =
                    std::min(content_box.width / intrinsic_size.width, content_box.height / intrinsic_size.height);
                if(scale < 1_px)
                {
                    width  = intrinsic_size.width * scale;
                    height = intrinsic_size.height * scale;
                } else
                {
                    width  = intrinsic_size.width;
                    height = intrinsic_size.height;
                }
            }
            break;
        default:
            break;
        }

        const css_length  default_position(50, css_units_percentage);
        const css_length& pos_x = object_position.empty() ? default_position : object_position[0];
        const css_length& pos_y = object_position.size() > 1 ? object_position[1] : default_position;
        return position(content_box.x + pos_x.calc_percent(content_box.width - width),
                        content_box.y + pos_y.calc_percent(content_box.height - height), width, height);
    }
} // namespace litehtml

#endif // LITEHTML_IMAGE_FIT_H
