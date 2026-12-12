#ifndef LITEHTML_FONT_DESCRIPTION_H
#define LITEHTML_FONT_DESCRIPTION_H

#include "css_length.h"
#include "web_color.h"
#include <cstring>
#include <string>

namespace litehtml
{
    struct font_description
    {
        std::string family;                    // Font Family
        pixel_t     size;                      // Font size in pixels, not rounded (14pt is 18.67px)
        font_style  style = font_style_normal; // Font stype, see the enum font_style
        int         weight;                    // Font weight.
        int         decoration_line =
            text_decoration_line_none; // Decoration line. A bitset of flags of the enum text_decoration_line
        css_length            decoration_thickness; // Decoration line thickness in pixels. See predefined values in
                                                    // enumtext_decoration_thickness
        text_decoration_style decoration_style =
            text_decoration_style_solid; // Decoration line style. See enum text_decoration_style
        web_color   decoration_color = web_color::current_color;     // Decoration line color
        std::string emphasis_style;                                  // Text emphasis style
        web_color   emphasis_color    = web_color::current_color;    // Text emphasis color
        int         emphasis_position = text_emphasis_position_over; // Text emphasis position

        // Conservative equality used to reuse a parent's font: values that need further resolution
        // (expressions, intrinsic sizing) compare unequal so they keep going through the font cache.
        bool operator==(const font_description& other) const
        {
            if(family != other.family || size != other.size || style != other.style || weight != other.weight ||
               decoration_line != other.decoration_line || decoration_style != other.decoration_style ||
               decoration_color != other.decoration_color || emphasis_style != other.emphasis_style ||
               emphasis_color != other.emphasis_color || emphasis_position != other.emphasis_position)
            {
                return false;
            }
            if(decoration_line == text_decoration_line_none)
            {
                return true;
            }
            if(decoration_thickness.is_expression() || other.decoration_thickness.is_expression() ||
               decoration_thickness.is_intrinsic_sizing() || other.decoration_thickness.is_intrinsic_sizing() ||
               decoration_thickness.is_predefined() != other.decoration_thickness.is_predefined())
            {
                return false;
            }
            if(decoration_thickness.is_predefined())
            {
                return decoration_thickness.predef() == other.decoration_thickness.predef();
            }
            const float thickness       = decoration_thickness.val();
            const float other_thickness = other.decoration_thickness.val();
            return decoration_thickness.units() == other.decoration_thickness.units() &&
                   std::memcmp(&thickness, &other_thickness, sizeof(float)) == 0;
        }

        std::string hash() const
        {
            std::string out;
            out += family;
            out += ":sz=" + std::to_string(size.value());
            out += ":st=" + std::to_string(static_cast<int>(style));
            out += ":w=" + std::to_string(weight);
            out += ":dl=" + std::to_string(decoration_line);
            out += ":dt=" + decoration_thickness.to_string();
            out += ":ds=" + std::to_string(static_cast<int>(decoration_style));
            out += ":dc=" + decoration_color.to_string();
            out += ":ephs=" + emphasis_style;
            out += ":ephc=" + emphasis_color.to_string();
            out += ":ephp=" + std::to_string(emphasis_position);

            return out;
        }
    };
} // namespace litehtml

#endif // LITEHTML_FONT_DESCRIPTION_H
