#ifndef LITEHTML_MASK_H
#define LITEHTML_MASK_H

#include "css_position.h"
#include "css_values.h"
#include "gradient.h"
#include "types.h"
#include <memory>
#include <string>
#include <vector>

namespace litehtml
{
    class element;
    class render_item;

    // One resolved mask layer, see https://drafts.csswg.org/css-masking-1/#mask-layer.
    class mask_layer
    {
      public:
        // Border box of the masked element. The mask is painted for this box only.
        position border_box;
        // Mask positioning area (mask-origin) after mask-size and mask-position are applied.
        position origin_box;
        // Mask painting area (mask-clip). Ignored when no_clip is true.
        position          clip_box;
        bool              no_clip = false;
        background_repeat repeat  = background_repeat_repeat;
        image             source;
        std::string       base_url;
        mask_mode         mode      = mask_mode_match_source;
        mask_composite    composite = mask_composite_add;
    };

    // Computed value of mask-image and the affiliated mask-* properties.
    class mask
    {
      public:
        std::vector<image> m_image;
        std::string        m_baseurl;
        length_vector      m_position_x;
        length_vector      m_position_y;
        size_vector        m_size;
        int_vector         m_repeat;
        int_vector         m_origin;
        int_vector         m_clip;
        int_vector         m_mode;
        int_vector         m_composite;

        // True when no mask layer can mask anything, i.e. mask-image is none (or empty).
        bool is_empty() const;

        int get_layers_number() const
        {
            return static_cast<int>(m_image.size());
        }

        bool get_layer(int idx, position pos, const element* el, const std::shared_ptr<render_item>& ri,
                       mask_layer& layer) const;

        void get_layers(position pos, const element* el, const std::shared_ptr<render_item>& ri,
                        std::vector<mask_layer>& layers) const;
    };
} // namespace litehtml

#endif // LITEHTML_MASK_H
