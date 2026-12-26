// Intrinsic widths of shrink-to-fit multi-column containers.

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

    litehtml::pixel_t width_of(litehtml::document& doc, const char* selector)
    {
        const auto el = doc.root()->select_one(selector);
        return el ? el->get_placement().width : litehtml::pixel_t(-1);
    }
} // namespace

int main()
{
    using namespace litehtml;
    bool ok = true;

    // Absolute shrink-to-fit containers repeat the widest column contribution for every used
    // column and add the gaps between them. Padding and border are added once around the columns.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}"
            "#two{position:absolute;left:10px;top:0;column-count:2;column-gap:20px;padding:10px;"
            "border:1px solid #000}"
            "#three{position:absolute;left:300px;top:0;column-count:3;column-gap:10px;padding:8px;"
            "border:1px solid #000}"
            "#normal-gap{position:absolute;left:10px;top:100px;column-count:2;column-gap:normal;"
            "font-size:16px}"
            ".item{height:10px;min-width:100px}"
            "#three .item{min-width:50px}"
            "</style>"
            "<div id=two><div class=item></div><div class=item></div><div class=item></div>"
            "<div class=item></div><div class=item></div></div>"
            "<div id=three><div class=item></div><div class=item></div><div class=item></div>"
            "<div class=item></div><div class=item></div><div class=item></div></div>"
            "<div id=normal-gap><div class=item></div><div class=item></div></div>",
            &container);
        doc->render(800);

        ok &= check(width_of(*doc, "#two") == 220_px,
                    "column-count:2 + gap + padding/border must size from two columns");
        ok &= check(width_of(*doc, "#three") == 170_px,
                    "column-count:3 + gap + padding/border must size from three columns");
        ok &= check(width_of(*doc, "#normal-gap") == 216_px,
                    "column-gap:normal must use the font size for intrinsic column gaps");
    }

    // column-width floors each column's max-content contribution when column-count is definite.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}"
            "#width-count{position:absolute;left:0;top:0;column-count:2;column-width:120px;"
            "column-gap:10px;padding:6px;border:1px solid #000}"
            ".item{height:10px;min-width:50px}"
            "</style>"
            "<div id=width-count><div class=item></div><div class=item></div>"
            "<div class=item></div><div class=item></div></div>",
            &container);
        doc->render(800);

        ok &= check(width_of(*doc, "#width-count") == 250_px,
                    "column-width must floor each column of a definite column-count container");
    }

    // Shrink-to-fit inline-block and float containers use the same intrinsic width.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}"
            "#wrap{width:700px}"
            ".inline{display:inline-block;column-count:2;column-gap:12px;padding:6px;border:1px solid #000}"
            ".float{float:left;column-count:2;column-gap:0;padding:4px;border:1px solid #000}"
            ".item{height:10px}"
            ".inline .item{min-width:80px}"
            ".float .item{min-width:60px}"
            "</style>"
            "<div id=wrap><div id=inline class=inline><div class=item></div><div class=item></div>"
            "<div class=item></div><div class=item></div></div>"
            "<div id=float class=float><div class=item></div><div class=item></div>"
            "<div class=item></div><div class=item></div></div></div>",
            &container);
        doc->render(800);

        ok &= check(width_of(*doc, "#inline") == 172_px,
                    "inline-block multicol must size from both columns");
        ok &= check(width_of(*doc, "#float") == 120_px, "float multicol must size from both columns");
    }

    // column-span:all children cross the full container; they are not multiplied by the count.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}"
            ".span{position:absolute;top:0;column-count:2;column-gap:0;padding:4px;border:1px solid #000}"
            ".span .item{height:10px;min-width:80px}"
            ".wide{column-span:all;height:10px;min-width:200px}"
            ".narrow{column-span:all;height:10px;min-width:100px}"
            "</style>"
            "<div id=wide class=span><div class=item></div><div class=item></div>"
            "<div class=wide></div></div>"
            "<div id=narrow class=span style='left:300px'><div class=item></div><div class=item></div>"
            "<div class=narrow></div></div>",
            &container);
        doc->render(800);

        ok &= check(width_of(*doc, "#wide") == 200_px,
                    "a wider column-span:all child must extend the multicol intrinsic width");
        ok &= check(width_of(*doc, "#narrow") == 160_px,
                    "a narrow column-span:all child must not change the column-derived width");
    }

    // Min-content repeats the widest column min-content contribution; max-content repeats the
    // widest max-content contribution.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0;font-size:16px}"
            "#min{position:absolute;left:0;top:0;column-count:2;column-gap:0;width:min-content}"
            "#max{position:absolute;left:0;top:100px;column-count:2;column-gap:0;width:max-content}"
            "</style>"
            "<div id=min><div>abcd efgh</div><div>xy</div></div>"
            "<div id=max><div>abcd efgh</div><div>xy</div></div>",
            &container);
        doc->render(800);

        ok &= check(width_of(*doc, "#min") == 64_px,
                    "min-content width must repeat the widest column's min-content contribution");
        ok &= check(width_of(*doc, "#max") == 144_px,
                    "max-content width must repeat the widest column's max-content contribution");
    }

    // Controls: a single column is not multiplied, and column-count:auto keeps its prior fallback.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}"
            "#single{position:absolute;left:0;top:0;column-count:1;padding:10px;border:1px solid #000}"
            "#auto{position:absolute;left:300px;top:0;column-width:100px;padding:0;border:0}"
            ".item{height:10px;min-width:100px}"
            "#auto .item{min-width:164px}"
            "</style>"
            "<div id=single><div class=item></div><div class=item></div></div>"
            "<div id=auto><div class=item></div><div class=item></div></div>",
            &container);
        doc->render(800);

        ok &= check(width_of(*doc, "#single") == 100_px, "column-count:1 must keep the single-column width");
        ok &= check(width_of(*doc, "#auto") == 164_px,
                    "column-count:auto must keep the existing single-column intrinsic fallback");
    }

    if(ok)
    {
        std::cout << "All multicol layout tests passed\n";
    }
    return ok ? 0 : 1;
}
