#include "mask.h"
#include "document.h"
#include "document_container.h"
#include "render_item.h"
#include <utility>

namespace litehtml
{
    namespace
    {
        int list_value(const int_vector& values, int idx, int default_value)
        {
            if(values.empty())
            {
                return default_value;
            }
            return values[idx % static_cast<int>(values.size())];
        }

        position box_for(mask_box box, const position& content_box, const position& padding_box,
                         const position& border_box)
        {
            switch(box)
            {
            case mask_box_content:
            case mask_box_fill: // fill-box computes to content-box for elements with a CSS layout box.
                return content_box;
            case mask_box_padding:
                return padding_box;
            default:
                // border-box, and stroke-box/view-box for elements with a CSS layout box.
                return border_box;
            }
        }
    } // namespace

    bool mask::is_empty() const
    {
        // A layer with an image reference (even one that fails to load) still masks the element:
        // a missing image is treated as transparent black, so the element stays hidden.
        for(const auto& layer : m_image)
        {
            if(layer.type != image::type_none)
            {
                return false;
            }
        }
        return true;
    }

    bool mask::get_layer(int idx, position pos, const element* el, const std::shared_ptr<render_item>& ri,
                         mask_layer& layer) const
    {
        if(idx < 0 || idx >= get_layers_number())
        {
            return false;
        }

        position content_box  = pos;
        position padding_box  = content_box;
        padding_box          += ri->get_paddings();
        position border_box   = padding_box;
        border_box           += ri->get_borders();

        layer.border_box = border_box;
        layer.source     = m_image[idx];
        layer.base_url   = m_baseurl;
        layer.repeat     = static_cast<background_repeat>(list_value(m_repeat, idx, background_repeat_repeat));
        layer.mode       = static_cast<mask_mode>(list_value(m_mode, idx, mask_mode_match_source));
        layer.composite  = static_cast<mask_composite>(list_value(m_composite, idx, mask_composite_add));

        const auto origin = static_cast<mask_box>(list_value(m_origin, idx, mask_box_border));
        const auto clip   = static_cast<mask_box>(list_value(m_clip, idx, mask_box_border));

        layer.origin_box = box_for(origin, content_box, padding_box, border_box);
        layer.no_clip    = clip == mask_box_no_clip;
        layer.clip_box   = box_for(clip, content_box, padding_box, border_box);

        const css_size   auto_auto(css_length::predef_value(background_size_auto),
                                   css_length::predef_value(background_size_auto));
        const css_size   size       = m_size.empty() ? auto_auto : m_size[idx % static_cast<int>(m_size.size())];
        const css_length position_x = m_position_x.empty() ? css_length(0, css_units_percentage)
                                                           : m_position_x[idx % static_cast<int>(m_position_x.size())];
        const css_length position_y = m_position_y.empty() ? css_length(0, css_units_percentage)
                                                           : m_position_y[idx % static_cast<int>(m_position_y.size())];

        litehtml::size mask_size(layer.origin_box.width, layer.origin_box.height);

        if(layer.source.type == image::type_url)
        {
            litehtml::size image_size;
            el->get_document()->container()->get_image_size(layer.source.url.c_str(), layer.base_url.c_str(),
                                                            image_size);
            if(image_size.width != 0_px && image_size.height != 0_px)
            {
                litehtml::size image_size_scaled = image_size;
                const pixel_t  image_ar_width    = image_size.width / image_size.height;
                const pixel_t  image_ar_height   = image_size.height / image_size.width;

                if(size.width.is_predefined())
                {
                    switch(size.width.predef())
                    {
                    case background_size_contain:
                        if((layer.origin_box.width * image_ar_height) <= layer.origin_box.height)
                        {
                            image_size_scaled.width  = layer.origin_box.width;
                            image_size_scaled.height = layer.origin_box.width * image_ar_height;
                        } else
                        {
                            image_size_scaled.height = layer.origin_box.height;
                            image_size_scaled.width  = layer.origin_box.height * image_ar_width;
                        }
                        break;
                    case background_size_cover:
                        if((layer.origin_box.width * image_ar_height) >= layer.origin_box.height)
                        {
                            image_size_scaled.width  = layer.origin_box.width;
                            image_size_scaled.height = layer.origin_box.width * image_ar_height;
                        } else
                        {
                            image_size_scaled.height = layer.origin_box.height;
                            image_size_scaled.width  = layer.origin_box.height * image_ar_width;
                        }
                        break;
                    case background_size_auto:
                        if(!size.height.is_predefined())
                        {
                            image_size_scaled.height = size.height.calc_percent(layer.origin_box.height);
                            image_size_scaled.width  = image_size_scaled.height * image_ar_width;
                        }
                        break;
                    default:
                        break;
                    }
                } else
                {
                    image_size_scaled.width = size.width.calc_percent(layer.origin_box.width);
                    if(size.height.is_predefined())
                    {
                        image_size_scaled.height = image_size_scaled.width * image_ar_height;
                    } else
                    {
                        image_size_scaled.height = size.height.calc_percent(layer.origin_box.height);
                    }
                }
                mask_size = image_size_scaled;
            }
        } else
        {
            // Gradients fill the positioning area unless a definite mask-size is given.
            if(!size.width.is_predefined())
            {
                mask_size.width = size.width.calc_percent(layer.origin_box.width);
            }
            if(!size.height.is_predefined())
            {
                mask_size.height = size.height.calc_percent(layer.origin_box.height);
            }
        }

        position new_origin_box;
        new_origin_box.width  = mask_size.width;
        new_origin_box.height = mask_size.height;
        new_origin_box.x      = layer.origin_box.x + position_x.calc_percent(layer.origin_box.width - mask_size.width);
        new_origin_box.y = layer.origin_box.y + position_y.calc_percent(layer.origin_box.height - mask_size.height);
        layer.origin_box = new_origin_box;

        return true;
    }

    void mask::get_layers(position pos, const element* el, const std::shared_ptr<render_item>& ri,
                          std::vector<mask_layer>& layers) const
    {
        layers.clear();
        layers.reserve(static_cast<size_t>(get_layers_number()));
        for(int i = 0; i < get_layers_number(); i++)
        {
            mask_layer layer;
            if(!get_layer(i, pos, el, ri, layer))
            {
                continue;
            }
            layer.border_box.round();
            layer.clip_box.round();
            layer.origin_box.round();
            layers.push_back(std::move(layer));
        }
    }
} // namespace litehtml
