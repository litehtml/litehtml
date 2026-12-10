#ifndef LITEHTML_SVG_PAINT_H
#define LITEHTML_SVG_PAINT_H

#include <string>
#include <utility>

#include "web_color.h"

namespace litehtml
{
    // Computed value of an SVG paint property (fill, stroke).
    // https://www.w3.org/TR/SVG2/painting.html#SpecifyingPaint
    struct svg_paint
    {
        enum paint_type
        {
            paint_color,
            paint_none,
            paint_url
        };

        static svg_paint none()
        {
            svg_paint paint;
            paint.type = paint_none;
            return paint;
        }

        static svg_paint from_url(std::string url)
        {
            svg_paint paint;
            paint.type = paint_url;
            paint.url  = std::move(url);
            return paint;
        }

        svg_paint() = default;

        svg_paint(web_color color) :
            color(color)
        {
        }

        bool operator==(const svg_paint& other) const
        {
            if(type != other.type)
            {
                return false;
            }
            switch(type)
            {
            case paint_none:
                return true;
            case paint_url:
                return url == other.url;
            case paint_color:
                // web_color::operator== ignores is_current_color
                return color == other.color && color.is_current_color == other.color.is_current_color;
            }
            return false;
        }

        bool operator!=(const svg_paint& other) const
        {
            return !(*this == other);
        }

        std::string to_string() const;

        paint_type type = paint_color;
        // paint_color: the color, web_color::current_color when the value is currentColor
        web_color color = web_color::black;
        // paint_url: the url() argument, e.g. "#gradient"
        std::string url;
    };
} // namespace litehtml

#endif // LITEHTML_SVG_PAINT_H
