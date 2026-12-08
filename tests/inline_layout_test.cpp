// Regression tests for the layout of inline boxes in a line: vertical-align with a length or a
// percentage.

#include "grid_test_container.h"
#include "litehtml/document.h"
#include "litehtml/render_item.h"

#include <iostream>
#include <string>

namespace
{
    bool check(bool condition, const std::string& message)
    {
        if(!condition)
        {
            std::cerr << message << '\n';
        }
        return condition;
    }

    litehtml::pixel_t top_of(litehtml::document& doc, const char* selector)
    {
        const auto el = doc.root()->select_one(selector);
        return el ? el->get_placement().y : litehtml::pixel_t(-1000);
    }
} // namespace

int main()
{
    using namespace litehtml;
    bool ok = true;

    // vertical-align: <length> raises the box by the length (lowers it when negative), from the
    // baseline. Inline elements have no placement of their own: each holds an empty inline-block
    // marker, whose bottom sits on the baseline.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}div{font-size:20px;line-height:40px}"
            "i{display:inline-block;width:4px;height:20px}</style>"
            "<div>x<span><i id=base></i></span><span style='vertical-align:8px'><i id=up></i></span>"
            "<span style='vertical-align:-4px'><i id=down></i></span></div>",
            &container);
        doc->render(800);

        const pixel_t base  = top_of(*doc, "#base");
        ok                 &= check(top_of(*doc, "#up") == base - 8_px, "vertical-align: 8px raises the box by 8px");
        ok                 &= check(top_of(*doc, "#down") == base + 4_px, "vertical-align: -4px lowers the box by 4px");
    }

    // A percentage refers to the element's own line-height (CSS 2.1 10.8.1); em to its own font size.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}div{font-size:20px;line-height:40px}"
            "i{display:inline-block;width:4px;height:20px}</style>"
            "<div>x<span><i id=base></i></span><span style='vertical-align:25%'><i id=pct></i></span>"
            "<sup style='font-size:10px;vertical-align:0.4em'><i id=em></i></sup></div>",
            &container);
        doc->render(800);

        const pixel_t base = top_of(*doc, "#base");
        ok &= check(top_of(*doc, "#pct") == base - 10_px, "vertical-align: 25% raises by a quarter of the line-height");
        // The superscript's baseline is raised by 0.4em of its 10px font
        ok &= check(top_of(*doc, "#em") == base - 4_px,
                    "vertical-align: 0.4em on a sup raises it by 0.4 of its own font size");
    }

    // A raised box makes the line taller, like any box above the line's strut
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}div{font-size:20px;line-height:20px}</style>"
            "<div id=flat>x</div><div id=raised>x<span style='vertical-align:30px'>u</span></div>",
            &container);
        doc->render(800);

        const auto flat    = doc->root()->select_one("#flat")->get_placement();
        const auto raised  = doc->root()->select_one("#raised")->get_placement();
        ok                &= check(raised.height > flat.height, "a raised inline box makes its line taller");
    }

    if(ok)
    {
        std::cout << "inline layout tests passed\n";
    }
    return ok ? 0 : 1;
}
