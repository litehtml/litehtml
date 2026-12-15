#ifndef LITEHTML_CSS_SCROLLBAR_H
#define LITEHTML_CSS_SCROLLBAR_H

#include "web_color.h"

namespace litehtml
{
    // Computed value of the scrollbar-color property.
    // https://drafts.csswg.org/css-scrollbars-1/#scrollbar-color
    struct scrollbar_colors
    {
        web_color thumb;                  // thumb color; meaningful only when auto_colors is false
        web_color track;                  // track color; meaningful only when auto_colors is false
        bool      auto_colors = true;     // auto: the container default colors are used

        bool operator==(const scrollbar_colors& other) const
        {
            if(auto_colors || other.auto_colors)
            {
                return auto_colors == other.auto_colors;
            }
            return thumb == other.thumb && track == other.track;
        }
        bool operator!=(const scrollbar_colors& other) const
        {
            return !(*this == other);
        }
    };
} // namespace litehtml

#endif // LITEHTML_CSS_SCROLLBAR_H
