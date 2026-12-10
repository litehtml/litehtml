#include "svg_paint.h"

namespace litehtml
{
    std::string svg_paint::to_string() const
    {
        switch(type)
        {
        case paint_none:
            return "none";
        case paint_url:
            return "url(" + url + ")";
        case paint_color:
            return color.is_current_color ? "currentColor" : "#" + color.to_string();
        }
        return {};
    }
} // namespace litehtml
