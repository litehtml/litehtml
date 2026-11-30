#ifndef LITEHTML_CONTROL_TEXT_LAYOUT_H
#define LITEHTML_CONTROL_TEXT_LAYOUT_H

#include "litehtml/css_properties.h"
#include "litehtml/pixel_type.h"
#include "litehtml/types.h"
#include <cstddef>
#include <string>
#include <vector>

namespace litehtml
{
    class document;

    // Shared UTF-8 text measurement and line breaking used by the form controls. Not part of the
    // public API.
    namespace control_text
    {
        struct line
        {
            size_t  start = 0;
            size_t  end   = 0;
            pixel_t width = 0_px;
        };

        struct caret
        {
            size_t  line = 0;
            pixel_t x    = 0_px;
        };

        size_t next_offset(const std::string& text, size_t pos);
        size_t prev_offset(const std::string& text, size_t pos);

        pixel_t measure(const document& doc, uint_ptr font, const std::string& text, size_t start, size_t end);

        // Splits text into lines on '\n' and greedily wraps at spaces to max_width. max_width <= 0
        // only splits on explicit newlines.
        std::vector<line> layout_lines(const document& doc, uint_ptr font, const std::string& text, pixel_t max_width);

        caret caret_position(const document& doc, uint_ptr font, const std::vector<line>& lines,
                             const std::string& text, size_t caret);

        // Replaces every UTF-8 codepoint with U+2022 (used by password inputs).
        std::string masked_text(const std::string& text);

        // Width text-indent adds to the intrinsic width of a control label. Percentages are
        // unresolved while intrinsic sizes are computed, so they contribute nothing.
        pixel_t label_indent_width(const css_properties& css);

        struct label_position
        {
            // Resolved text-indent of the label line box.
            pixel_t indent = 0_px;
            // Left edge of the centred label relative to the content box.
            pixel_t x = 0_px;
        };

        // Position of a centred single-line control label inside the content box. The first line
        // box starts at text-indent, so the label is centred in the line box left after the indent.
        label_position centred_label(const css_properties& css, pixel_t content_width, pixel_t text_width);
    } // namespace control_text
} // namespace litehtml

#endif // LITEHTML_CONTROL_TEXT_LAYOUT_H
