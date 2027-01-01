#include "litehtml/document.h"
#include "litehtml/render_item.h"
#include "grid_test_container.h"
#include <algorithm>
#include <iostream>
#include <string>
#include <tuple>
#include <vector>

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

    struct border_draw
    {
        litehtml::borders  borders;
        litehtml::position pos;
    };

    class outline_test_container : public grid_test_container
    {
      public:
        std::vector<border_draw> draws;

        void draw_borders(litehtml::uint_ptr, const litehtml::borders& borders, const litehtml::position& draw_pos,
                          bool, const litehtml::clipping*) override
        {
            draws.push_back({borders, draw_pos});
        }
    };

    std::shared_ptr<litehtml::render_item> find_render_item(const std::shared_ptr<litehtml::render_item>& item,
                                                            const litehtml::element::ptr&                element)
    {
        if(!item)
        {
            return nullptr;
        }
        if(item->src_el() == element)
        {
            return item;
        }
        for(const auto& child : item->children())
        {
            if(auto found = find_render_item(child, element))
            {
                return found;
            }
        }
        return nullptr;
    }

    const char* page_style = "<style>body{margin:0;font-size:16px}"
                             ".t{display:table;width:auto}"
                             ".c{display:table-cell;vertical-align:middle}"
                             ".btn{display:inline-block;padding:5px 8px;border:1px solid #000}"
                             ".spec{width:200px;height:32px}"
                             ".fixed{display:table;table-layout:fixed}"
                             "table.fixed{border-spacing:0;box-sizing:content-box}"
                             "table.fixed td{padding:0;border:0}"
                             "</style>";
} // namespace

int main()
{
    using namespace litehtml;
    bool ok = true;

    // A table with an automatic width and no percentage column widths shrinks to its content.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            std::string(page_style) +
                "<div style='width:700px'><div class=t id=t1><div class=c id=a1><div class=spec></div></div>"
                "<div class=c id=b1><span class=btn>Search</span></div></div></div>",
            &container);
        doc->render(800);

        const auto t1  = doc->root()->select_one("#t1");
        const auto a1  = doc->root()->select_one("#a1");
        const auto b1  = doc->root()->select_one("#b1");
        ok            &= check(t1 && a1 && b1, "the shrink-to-fit table should exist");
        // 200px content column + 48px label with 8px paddings and a 1px border per side.
        ok &= check(t1->get_placement().width == 266_px, "an auto-width table without percentages must shrink to fit");
        ok &= check(a1->get_placement().width == 200_px, "the content column should keep its content width");
        ok &= check(b1->get_placement().width == 66_px, "the button column should keep its content width");
    }

    // A table with an automatic width that has a percentage column width fills its containing block,
    // like browsers do, so percentage widths resolve against the available width.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            std::string(page_style) +
                "<div style='width:700px'><div class=t id=t2><div class=c id=a2><div class=spec></div></div>"
                "<div class=c id=b2 style='width:1%'><span class=btn>Search</span></div></div></div>",
            &container);
        doc->render(800);

        const auto t2  = doc->root()->select_one("#t2");
        const auto a2  = doc->root()->select_one("#a2");
        const auto b2  = doc->root()->select_one("#b2");
        ok            &= check(t2 && a2 && b2, "the percentage table should exist");
        ok            &= check(t2->get_placement().width == 700_px,
                               "an auto-width table with a percentage column must fill its block");
        ok &= check(b2->get_placement().width == 66_px, "the percentage column must not shrink below its content");
        ok &= check(a2->get_placement().width == 634_px, "the auto column must take the remaining width");
    }

    // Automatic layout: a <col> or <colgroup> width competes with the cell width; the larger wins.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            std::string(page_style) +
                "<style>table.auto{border-spacing:0}table.auto td{padding:0}</style>"
                "<table class=auto id=t1><col style='width:96px'>"
                "<tr><td id=c1 style='width:48px'></td></tr></table>"
                "<table class=auto id=t2><colgroup style='width:96px'><col></colgroup>"
                "<tr><td id=c2 style='width:48px'></td></tr></table>"
                "<table class=auto id=t3><col style='width:48px'>"
                "<tr><td id=c3 style='width:96px'></td></tr></table>",
            &container);
        doc->render(800);

        const auto t1  = doc->root()->select_one("#t1");
        const auto c1  = doc->root()->select_one("#c1");
        const auto t2  = doc->root()->select_one("#t2");
        const auto c2  = doc->root()->select_one("#c2");
        const auto t3  = doc->root()->select_one("#t3");
        const auto c3  = doc->root()->select_one("#c3");
        ok            &= check(t1 && c1 && t2 && c2 && t3 && c3, "the automatic column-width tables should exist");
        if(t1 && c1)
        {
            ok &= check(t1->get_placement().width == 96_px && c1->get_placement().width == 96_px,
                        "a <col> width wider than the cell width sets the column");
        }
        if(t2 && c2)
        {
            ok &= check(t2->get_placement().width == 96_px && c2->get_placement().width == 96_px,
                        "a <colgroup> width wider than the cell width sets its auto-width child column");
        }
        if(t3 && c3)
        {
            ok &= check(t3->get_placement().width == 96_px && c3->get_placement().width == 96_px,
                        "a cell width wider than the <col> width sets the column");
        }
    }

    // Fixed layout: a specified table width is divided between the first-row cells;
    // the remaining columns share the rest equally.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            std::string(page_style) +
                "<div class='fixed' style='width:300px' id=t1>"
                "<div class=c style='width:100px' id=a1></div>"
                "<div class=c style='width:50px' id=b1></div>"
                "<div class=c id=c1></div></div>",
            &container);
        doc->render(800);

        const auto t1  = doc->root()->select_one("#t1");
        const auto a1  = doc->root()->select_one("#a1");
        const auto b1  = doc->root()->select_one("#b1");
        const auto c1  = doc->root()->select_one("#c1");
        ok            &= check(t1 && a1 && b1 && c1, "the fixed table should exist");
        ok &= check(t1->get_placement().width == 300_px, "a fixed table keeps its specified width");
        ok &= check(a1->get_placement().width == 100_px, "the first cell keeps its fixed width");
        ok &= check(b1->get_placement().width == 50_px, "the second cell keeps its fixed width");
        ok &= check(c1->get_placement().width == 150_px, "the auto column takes the remaining width");
    }

    // Fixed layout: a <col> width wins over a first-row cell width.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            std::string(page_style) +
                "<table class=fixed style='width:200px' id=t2><col style='width:50px'><col>"
                "<tr><td style='width:175px' id=a2></td><td id=b2></td></tr></table>",
            &container);
        doc->render(800);

        const auto t2  = doc->root()->select_one("#t2");
        const auto a2  = doc->root()->select_one("#a2");
        const auto b2  = doc->root()->select_one("#b2");
        ok            &= check(t2 && a2 && b2, "the column test table should exist");
        ok &= check(t2->get_placement().width == 200_px, "the fixed column table width is 200px");
        ok &= check(a2->get_placement().width == 50_px, "the <col> width overrides the cell width");
        ok &= check(b2->get_placement().width == 150_px, "the second column takes the remaining width");
    }

    // Fixed layout: a <colgroup> width is ignored when the group has child <col> elements.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            std::string(page_style) +
                "<table class=fixed style='width:200px' id=t4>"
                "<colgroup style='width:96px'><col></colgroup><col>"
                "<tr><td id=c4 style='width:48px'></td><td id=d4></td></tr></table>",
            &container);
        doc->render(800);

        const auto t4  = doc->root()->select_one("#t4");
        const auto c4  = doc->root()->select_one("#c4");
        const auto d4  = doc->root()->select_one("#d4");
        ok            &= check(t4 && c4 && d4, "the fixed column-group table should exist");
        if(t4 && c4 && d4)
        {
            ok &= check(t4->get_placement().width == 200_px, "the fixed column-group table keeps its width");
            ok &= check(c4->get_placement().width == 48_px,
                        "fixed layout ignores a <colgroup> width when the group has child columns");
            ok &= check(d4->get_placement().width == 152_px, "the remaining fixed column takes the rest");
        }
    }

    // Fixed layout: cells after the first row do not change the column widths.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            std::string(page_style) +
                "<table class=fixed style='width:200px' id=t3>"
                "<tr><td style='width:50px' id=a3></td><td style='width:50px' id=b3></td></tr>"
                "<tr><td style='width:200px' id=c3></td><td style='width:200px' id=d3></td></tr></table>",
            &container);
        doc->render(800);

        const auto a3 = doc->root()->select_one("#a3");
        const auto b3 = doc->root()->select_one("#b3");
        const auto c3 = doc->root()->select_one("#c3");
        const auto d3 = doc->root()->select_one("#d3");
        ok           &= check(a3 && b3 && c3 && d3, "the two-row test table should exist");
        ok &= check(a3->get_placement().width == 100_px, "the first row width controls the column");
        ok &= check(b3->get_placement().width == 100_px, "the auto remainder is shared by the columns");
        ok &= check(c3->get_placement().width == 100_px, "later rows keep the first-row column width");
        ok &= check(d3->get_placement().width == 100_px, "later rows keep the first-row column width");
    }

    // Fixed layout: the table grows when the sum of pixel column widths exceeds the
    // specified width.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            std::string(page_style) +
                "<table class=fixed style='width:75px' id=t4>"
                "<tr><td style='width:25px' id=a4></td><td style='width:25px' id=b4></td>"
                "<td style='width:25px' id=c4></td><td style='width:25px' id=d4></td></tr></table>",
            &container);
        doc->render(800);

        const auto t4 = doc->root()->select_one("#t4");
        const auto a4 = doc->root()->select_one("#a4");
        const auto d4 = doc->root()->select_one("#d4");
        ok           &= check(t4 && a4 && d4, "the growing test table should exist");
        ok &= check(t4->get_placement().width == 100_px, "the table width is the sum of its columns");
        ok &= check(a4->get_placement().width == 25_px, "the pixel columns keep their widths");
        ok &= check(d4->get_placement().width == 25_px, "the last pixel column keeps its width");
    }

    // Fixed layout: a colspan cell in the first row has its width divided over the
    // columns it spans.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            std::string(page_style) +
                "<table class=fixed style='width:100px' id=t5>"
                "<tr><td colspan=2 style='width:98px' id=a5></td></tr>"
                "<tr><td id=b5></td><td id=c5></td></tr></table>",
            &container);
        doc->render(800);

        const auto a5 = doc->root()->select_one("#a5");
        const auto b5 = doc->root()->select_one("#b5");
        const auto c5 = doc->root()->select_one("#c5");
        ok           &= check(a5 && b5 && c5, "the colspan test table should exist");
        ok &= check(a5->get_placement().width == 100_px, "the spanning cell fills the table");
        ok &= check(b5->get_placement().width == 50_px, "the spanning width is divided evenly");
        ok &= check(c5->get_placement().width == 50_px, "the spanning width is divided evenly");
    }

    // Fixed layout with an auto table width falls back to automatic sizing.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            std::string(page_style) +
                "<div class=fixed id=t6><div class=c id=a6>abcd</div></div>",
            &container);
        doc->render(800);

        const auto t6 = doc->root()->select_one("#t6");
        const auto a6 = doc->root()->select_one("#a6");
        ok           &= check(t6 && a6, "the auto-width fixed table should exist");
        ok &= check(t6->get_placement().width == 32_px, "an auto-width fixed table shrinks to its content");
        ok &= check(a6->get_placement().width == 32_px, "the auto column keeps the content width");
    }

    // An auto-width fixed-layout table still uses the automatic algorithm when its numeric
    // cell width exceeds the constrained available width; the table and cell shrink to leave
    // the table's right margin.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            std::string(page_style) +
                "<div style='width:200px'>"
                "<div class=fixed style='margin-right:50px' id=tma>"
                "<div class=c id=cma style='width:200px;height:20px'></div></div></div>",
            &container);
        doc->render(800);

        const auto tma = doc->root()->select_one("#tma");
        const auto cma = doc->root()->select_one("#cma");
        ok             &= check(tma && cma, "the constrained auto-width fixed table should exist");
        ok &= check(tma->get_placement().width == 150_px,
                    "an auto-width fixed table must shrink to leave its right margin");
        ok &= check(cma->get_placement().width == 150_px, "the cell must share the constrained table width");
    }

    // CSS 2.1 17.5 / 17.6.2: internal table boxes do not take margins; the constrained
    // auto-width fixed table still shrinks to the available width, counting the collapsed border.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            std::string(page_style) +
                "<div style='width:200px'>"
                "<div class=fixed style='border-collapse:collapse' id=tmi>"
                "<div style='display:table-row-group;margin-right:50px'>"
                "<div style='display:table-row;margin-right:50px'>"
                "<div class=c id=cmi style='width:200px;height:10px;border-right:10px solid #000;"
                "margin-right:50px'></div></div></div></div></div>",
            &container);
        doc->render(800);

        const auto tmi = doc->root()->select_one("#tmi");
        const auto cmi = doc->root()->select_one("#cmi");
        ok             &= check(tmi && cmi, "the internal table margin table should exist");
        ok &= check(tmi->get_placement().width == 195_px,
                    "internal table margins must not apply and the table must fit the wrapper");
        ok &= check(cmi->get_placement().width == 190_px,
                    "the cell must take the constrained width after the collapsed border");
    }

    // Automatic layout for an auto-width fixed-layout table considers a width specified on a
    // later row; first-row-only column hints are only for fixed layout with a specified width.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            std::string(page_style) +
                "<div style='width:300px'><div class=fixed style='border-spacing:0' id=tmr>"
                "<div style='display:table-row'><div class=c style='height:10px'>"
                "<div style='width:20px;height:10px'></div></div></div>"
                "<div style='display:table-row'><div class=c id=cmr style='width:200px;height:10px'>"
                "</div></div></div></div>",
            &container);
        doc->render(800);

        const auto tmr = doc->root()->select_one("#tmr");
        const auto cmr = doc->root()->select_one("#cmr");
        ok             &= check(tmr && cmr, "the later-row fixed table should exist");
        ok &= check(tmr->get_placement().width == 200_px,
                    "a later-row cell width must contribute when auto-width fixed layout uses automatic sizing");
        ok &= check(cmr->get_placement().width == 200_px, "the later-row cell keeps its specified width");
    }

    // A height on a table cell is a minimum row height: an empty cell still
    // occupies that height.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            std::string(page_style) +
                "<table class=fixed style='width:100px' id=t7>"
                "<tr><td style='height:40px' id=a7></td></tr></table>",
            &container);
        doc->render(800);

        const auto t7 = doc->root()->select_one("#t7");
        const auto a7 = doc->root()->select_one("#a7");
        ok           &= check(t7 && a7, "the empty-cell height table should exist");
        ok &= check(t7->get_placement().height == 40_px, "an empty cell keeps its specified height");
        ok &= check(a7->get_placement().height == 40_px, "the empty cell fills the row height");
    }

    // Content taller than the specified cell height wins.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            std::string(page_style) +
                "<table class=fixed style='width:100px' id=t8>"
                "<tr><td style='height:10px' id=a8><div style='height:50px' id=b8></div></td></tr></table>",
            &container);
        doc->render(800);

        const auto t8 = doc->root()->select_one("#t8");
        const auto a8 = doc->root()->select_one("#a8");
        const auto b8 = doc->root()->select_one("#b8");
        ok           &= check(t8 && a8 && b8, "the overflowing-cell table should exist");
        ok &= check(t8->get_placement().height == 50_px, "taller content determines the row height");
        ok &= check(a8->get_placement().height == 50_px, "the cell grows to its content");
        ok &= check(b8->get_placement().height == 50_px, "the content keeps its height");
    }

    // Content shorter than the specified cell height grows the row.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            std::string(page_style) +
                "<table class=fixed style='width:100px' id=t9>"
                "<tr><td style='height:60px' id=a9><div style='height:20px' id=b9></div></td></tr></table>",
            &container);
        doc->render(800);

        const auto t9 = doc->root()->select_one("#t9");
        const auto a9 = doc->root()->select_one("#a9");
        const auto b9 = doc->root()->select_one("#b9");
        ok           &= check(t9 && a9 && b9, "the short-content table should exist");
        ok &= check(t9->get_placement().height == 60_px, "the specified cell height determines the row height");
        ok &= check(a9->get_placement().height == 60_px, "the cell fills the specified height");
        ok &= check(b9->get_placement().height == 20_px, "the content keeps its own height");
    }

    // A collapsed border is centered on the grid line (CSS 2.1 17.6.2): a wider border takes only
    // half of its extra width from the cell content, and the other half from its neighbour's.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}"
            "table{border-collapse:collapse;table-layout:fixed;width:202px}"
            "td{padding:0;border:2px solid #000;height:10px}"
            "#w10{border-left:12px solid #000}</style>"
            "<table><tr><td id=a10></td><td id=w10></td></tr></table>"
            "<table><tr><td id=a11></td><td id=w11></td></tr></table>",
            &container);
        doc->render(800);

        const auto a10 = doc->root()->select_one("#a10");
        const auto w10 = doc->root()->select_one("#w10");
        const auto a11 = doc->root()->select_one("#a11");
        const auto w11 = doc->root()->select_one("#w11");
        ok &= check(a10 && w10 && a11 && w11, "the collapsed-border tables should exist");
        if(a10 && w10 && a11 && w11)
        {
            ok &= check(w10->get_placement().width == w11->get_placement().width - 5_px,
                        "a wider collapsed border takes only half of its extra width from the cell content");
            ok &= check(a10->get_placement().width == a11->get_placement().width - 5_px,
                        "a wider collapsed border takes the other half from the neighbouring cell content");
        }
    }

    // CSS 2.1 17.2: the first header group is placed before all other rows and the first footer
    // group after them, whatever their document order is.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}"
            ".t{display:table;border-spacing:0}"
            ".rg{display:table-row-group}"
            ".hg{display:table-header-group}"
            ".fg{display:table-footer-group}"
            ".r{display:table-row}"
            ".c{display:table-cell;width:10px;height:10px}</style>"
            "<div class=t id=t12>"
            "<div class=fg><div class=r><div class=c id=f12></div></div></div>"
            "<div class=rg><div class=r><div class=c id=b12a></div></div></div>"
            "<div class=hg><div class=r><div class=c id=h12></div></div></div>"
            "<div class=rg><div class=r><div class=c id=b12b></div></div></div>"
            "</div>",
            &container);
        doc->render(800);

        const auto t12  = doc->root()->select_one("#t12");
        const auto h12  = doc->root()->select_one("#h12");
        const auto b12a = doc->root()->select_one("#b12a");
        const auto b12b = doc->root()->select_one("#b12b");
        const auto f12  = doc->root()->select_one("#f12");
        ok &= check(t12 && h12 && b12a && b12b && f12, "the header/footer group table should exist");
        if(h12 && b12a && b12b && f12)
        {
            ok &= check(h12->get_placement().y < b12a->get_placement().y, "the header group is placed first");
            ok &= check(b12a->get_placement().y < b12b->get_placement().y, "the row groups keep their order");
            ok &= check(b12b->get_placement().y < f12->get_placement().y, "the footer group is placed last");
            ok &= check(t12->get_placement().height == 40_px, "every row of the groups keeps its height");
        }
    }

    // Only the first header and the first footer group are used that way; further ones behave as
    // ordinary row groups and stay where they are (CSS 2.1 17.2.1).
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}"
            ".t{display:table}"
            ".rg{display:table-row-group}"
            ".hg{display:table-header-group}"
            ".fg{display:table-footer-group}"
            ".r{display:table-row}"
            ".c{display:table-cell;width:10px;height:10px}</style>"
            "<div class=t>"
            "<div class=rg><div class=r><div class=c id=b13></div></div></div>"
            "<div class=fg><div class=r><div class=c id=f13a></div></div></div>"
            "<div class=fg><div class=r><div class=c id=f13b></div></div></div>"
            "<div class=hg><div class=r><div class=c id=h13a></div></div></div>"
            "<div class=hg><div class=r><div class=c id=h13b></div></div></div>"
            "</div>",
            &container);
        doc->render(800);

        const auto b13  = doc->root()->select_one("#b13");
        const auto f13a = doc->root()->select_one("#f13a");
        const auto f13b = doc->root()->select_one("#f13b");
        const auto h13a = doc->root()->select_one("#h13a");
        const auto h13b = doc->root()->select_one("#h13b");
        ok &= check(b13 && f13a && f13b && h13a && h13b, "the multiple group table should exist");
        if(b13 && f13a && f13b && h13a && h13b)
        {
            ok &= check(h13a->get_placement().y < b13->get_placement().y, "the first header group is placed first");
            ok &= check(b13->get_placement().y < f13b->get_placement().y, "a second footer group stays in place");
            ok &= check(f13b->get_placement().y < h13b->get_placement().y, "a second header group stays in place");
            ok &= check(h13b->get_placement().y < f13a->get_placement().y, "the first footer group is placed last");
        }
    }

    // CSS 2.1 17.5.3: cells aligned at the baseline have their first baseline put on the baseline of
    // the row, which is the largest distance from the cell top to the baseline.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}"
            ".t{display:table;border-spacing:0}"
            ".r{display:table-row}"
            ".c{display:table-cell;vertical-align:baseline;padding:0}"
            "</style>"
            "<div class=t><div class=r>"
            "<div class=c id=small14><div style='font-size:10px' id=small14in>x</div></div>"
            "<div class=c id=big14><div style='font-size:30px' id=big14in>x</div></div>"
            "</div></div>",
            &container);
        doc->render(800);

        const auto small = doc->root()->select_one("#small14in");
        const auto big   = doc->root()->select_one("#big14in");
        ok &= check(small && big, "the baseline cells should exist");
        if(small && big)
        {
            ok &= check(small->get_placement().y == 20_px,
                        "a baseline cell is moved down to the baseline of the row");
            ok &= check(big->get_placement().y == 0_px, "the tallest baseline cell sets the row baseline");
        }
    }

    // CSS 2.1 17.5.3: sub, super, text-top, text-bottom and <length>/<percentage> do not apply to
    // cells; the cell is aligned at the baseline instead.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}"
            ".t{display:table;border-spacing:0}"
            ".r{display:table-row}"
            ".c{display:table-cell;padding:0}"
            ".sub{vertical-align:sub}"
            ".len{vertical-align:20px}"
            "</style>"
            "<div class=t><div class=r>"
            "<div class='c sub' id=sub15><div style='font-size:10px' id=sub15in>x</div></div>"
            "<div class='c len' id=len15><div style='font-size:10px' id=len15in>x</div></div>"
            "<div class=c id=base15><div style='font-size:30px' id=base15in>x</div></div>"
            "</div></div>",
            &container);
        doc->render(800);

        const auto sub  = doc->root()->select_one("#sub15in");
        const auto len  = doc->root()->select_one("#len15in");
        const auto base = doc->root()->select_one("#base15in");
        ok &= check(sub && len && base, "the fallback vertical-align cells should exist");
        if(sub && len && base)
        {
            ok &= check(sub->get_placement().y == 20_px, "'vertical-align: sub' on a cell aligns it at the baseline");
            ok &= check(len->get_placement().y == 20_px, "a length on a cell aligns it at the baseline");
            ok &= check(base->get_placement().y == 0_px, "the tallest baseline cell sets the row baseline");
        }
    }

    // CSS 2.1 17.5.3, 10.8.1: the baseline of a cell is the baseline of the first in-flow table row
    // in it, and the baseline of a table is the baseline of its first row.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}"
            ".t{display:table;border-spacing:0}"
            ".r{display:table-row}"
            ".c{display:table-cell;vertical-align:baseline;padding:0}"
            "</style>"
            "<div class=t><div class=r>"
            "<div class=c id=nested16>"
            "<div class=t><div class=r><div class=c><span style='font-size:30px' id=inner16>x</span></div></div></div>"
            "</div>"
            "<div class=c><span style='font-size:30px' id=ref16>x</span></div>"
            "</div></div>",
            &container);
        doc->render(800);

        const auto inner = doc->root()->select_one("#inner16");
        const auto ref   = doc->root()->select_one("#ref16");
        ok &= check(inner && ref, "the nested table cells should exist");
        if(inner && ref)
        {
            ok &= check(inner->get_placement().y == ref->get_placement().y,
                        "a table inside a cell provides the cell baseline from its first row");
        }
    }

    // CSS 2.1 6.2: the font properties are inherited into tables.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}.t{display:table}.r{display:table-row}.c{display:table-cell}</style>"
            "<div style='font-size:20px'><div class=t><div class=r><div class=c id=cell17>x</div></div></div></div>",
            &container);
        doc->render(800);

        const auto cell = doc->root()->select_one("#cell17");
        ok &= check(cell != nullptr, "the inherited font table should exist");
        if(cell)
        {
            ok &= check(cell->css().get_font_size() == 20_px, "a table cell inherits the font size of its ancestors");
        }
    }

    // A whitespace-only anonymous context before a nested table has no baseline of its own.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0;font:20px/20px sans-serif}"
            "table,.inner,.lines{border-spacing:0}"
            "td,.inner>div{display:table-cell;vertical-align:baseline;padding:0}"
            ".inner,.lines{display:table}.lines>span{display:table-row}</style>"
            "<table><tr><td><div class=inner>"
            "<div> <a><span class=lines><span><span id=label18>array</span></span></span></a> </div>"
            "<div><span class=lines><span><span id=marker18>tag</span></span></span></div>"
            "</div></td></tr><tr><td><div id=next18>vector</div></td></tr></table>",
            &container);
        doc->render(800);

        const auto label  = doc->root()->select_one("#label18");
        const auto marker = doc->root()->select_one("#marker18");
        const auto next   = doc->root()->select_one("#next18");
        ok &= check(label && marker && next, "the nested baseline table should exist");
        if(label && marker && next)
        {
            ok &= check(label->get_placement().y == marker->get_placement().y,
                        "empty anonymous contexts must not replace the nested table baseline");
            ok &= check(next->get_placement().y >= label->get_placement().y + label->get_placement().height,
                        "the next row must not overlap the nested table label");
        }
    }

    // Empty and out-of-flow descendants do not provide a cell's first in-flow baseline.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}table{border-spacing:0}td{padding:0;vertical-align:baseline}"
            ".text{font-size:20px;line-height:20px}</style>"
            "<table><tr><td><div></div><div style='position:absolute;font-size:40px'>a</div>"
            "<div style='float:left;font-size:40px'>b</div><div class=text><span id=flow19>x</span></div></td>"
            "<td><div class=text><span id=ref19>x</span></div></td></tr></table>",
            &container);
        doc->render(800);

        const auto flow = doc->root()->select_one("#flow19");
        const auto ref  = doc->root()->select_one("#ref19");
        ok &= check(flow && ref, "the in-flow baseline cells should exist");
        if(flow && ref)
        {
            ok &= check(flow->get_placement().y == ref->get_placement().y,
                        "empty, positioned and floating boxes must not supply a cell baseline");
        }
    }

    // A line box inside a zero-height block is still a valid first baseline.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}table{border-spacing:0}td{padding:0;vertical-align:baseline}</style>"
            "<table><tr><td><div style='height:0;overflow:hidden;font-size:30px;line-height:30px'>x</div>"
            "<div style='font-size:10px;line-height:10px'>later</div></td>"
            "<td><div id=ref20 style='font-size:20px;line-height:20px'>x</div></td></tr></table>",
            &container);
        doc->render(800);

        const auto ref = doc->root()->select_one("#ref20");
        ok &= check(ref != nullptr, "the zero-height baseline reference should exist");
        if(ref)
        {
            ok &= check(ref->get_placement().y == 10_px, "a zero-height block's first line still sets the baseline");
        }
    }

    // A shifted non-spanning cell can determine the row's minimum height.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0;font:20px/20px sans-serif}table{border-spacing:0}"
            "td{padding:0;vertical-align:baseline}</style>"
            "<table id=table21><tr><td><div id=tall21>a<br>b</div></td>"
            "<td style='padding-top:40px'><div id=anchor21>x</div></td></tr>"
            "<tr><td><div id=next21>next</div></td></tr></table>",
            &container);
        doc->render(800);

        const auto table  = doc->root()->select_one("#table21");
        const auto tall   = doc->root()->select_one("#tall21");
        const auto anchor = doc->root()->select_one("#anchor21");
        const auto next   = doc->root()->select_one("#next21");
        ok &= check(table && tall && anchor && next, "the shifted row height table should exist");
        if(table && tall && anchor && next)
        {
            ok &= check(tall->get_placement().y == anchor->get_placement().y, "the first line baselines must align");
            ok &= check(next->get_placement().y >= tall->get_placement().y + tall->get_placement().height,
                        "a row must include the full shifted height of its baseline cells");
            ok &= check(table->get_placement().height == 100_px, "the table includes the expanded row and next row");
        }
    }

    // A specified cell height is a minimum, not extra space to move with the content.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}table{border-spacing:0}"
            "td{padding:0;vertical-align:baseline}"
            ".small{font-size:10px;line-height:10px}"
            ".large{font-size:30px;line-height:30px}</style>"
            "<table id=single22><tr><td style='height:100px'><div class=small id=small22>x</div></td>"
            "<td><div class=large id=large22>x</div></td></tr></table>"
            "<table id=span22><tr><td rowspan=2 style='height:100px'><div class=small id=spantext22>x</div></td>"
            "<td><div class=large id=spanref22>x</div></td></tr>"
            "<tr><td><div class=small>x</div></td></tr></table>",
            &container);
        doc->render(800);

        const auto single   = doc->root()->select_one("#single22");
        const auto span     = doc->root()->select_one("#span22");
        const auto small    = doc->root()->select_one("#small22");
        const auto large    = doc->root()->select_one("#large22");
        const auto spantext = doc->root()->select_one("#spantext22");
        const auto spanref  = doc->root()->select_one("#spanref22");
        ok &= check(single && span && small && large && spantext && spanref, "the minimum height tables should exist");
        if(single && span && small && large && spantext && spanref)
        {
            ok &= check(single->get_placement().height == 100_px,
                        "a baseline shift must not increase a fitting cell minimum");
            ok &= check(span->get_placement().height == 100_px,
                        "a baseline shift must not increase a fitting rowspan minimum");
            ok &= check(small->get_placement().y == large->get_placement().y + 20_px,
                        "the single-row cell content remains baseline-aligned");
            ok &= check(spantext->get_placement().y == spanref->get_placement().y + 20_px,
                        "the spanning cell content remains baseline-aligned");
        }
    }

    // CSS 2.1 17.5 and 8.3.1: internal table elements have no margins and a table cell's content
    // cannot collapse its margins through the cell, so the cell box still covers the row. An
    // inline-block does not collapse its child's margins either.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0;font:20px/20px sans-serif}table{border-spacing:0}"
            "td{padding:0;vertical-align:baseline}.ib{display:inline-block}</style>"
            "<table id=mt><tr><td id=mcell style='height:100px'>"
            "<div id=mchild style='height:30px;margin-top:35px'></div></td>"
            "<td id=mcell2><div style='height:30px'></div></td></tr></table>"
            "<div><span class=ib id=mib><div id=mibchild style='height:20px;margin-top:30px'></div></span></div>",
            &container);
        doc->render(800);

        const auto table   = doc->root()->select_one("#mt");
        const auto cell    = doc->root()->select_one("#mcell");
        const auto cell2   = doc->root()->select_one("#mcell2");
        const auto child   = doc->root()->select_one("#mchild");
        const auto ib      = doc->root()->select_one("#mib");
        const auto ibchild = doc->root()->select_one("#mibchild");
        ok &= check(table && cell && cell2 && child && ib && ibchild, "the child margin boxes should exist");
        if(table && cell && cell2 && child && ib && ibchild)
        {
            ok &= check(table->get_placement().height == 100_px,
                        "a child's top margin must not grow the table through the cell");
            ok &= check(cell->get_placement().y == table->get_placement().y,
                        "a cell box starts at the top of the row, above its content");
            ok &= check(cell->get_placement().height == 100_px, "a child's top margin must not shrink the cell box");
            ok &= check(child->get_placement().y == cell->get_placement().y + 35_px,
                        "the cell content keeps its own top margin");
            ok &= check(ib->get_placement().height == 50_px, "an inline-block includes its child's margin");
            ok &= check(ibchild->get_placement().y == ib->get_placement().y + 30_px,
                        "an inline-block's child keeps its own top margin");
        }
    }

    // CSS 2.1 8.3.1: adjoining negative margins collapse to the most negative margin, and a
    // negative margin is deducted from an adjoining positive margin.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}</style>"
            "<div id=nn1 style='height:20px;margin-bottom:-10px'></div>"
            "<div id=nn2 style='height:20px;margin-top:-10px'></div>"
            "<div id=np1 style='height:20px;margin-bottom:-10px'></div>"
            "<div id=np2 style='height:20px;margin-top:15px'></div>"
            "<div id=pn1 style='height:20px;margin-bottom:15px'></div>"
            "<div id=pn2 style='height:20px;margin-top:-10px'></div>",
            &container);
        doc->render(800);

        const auto nn1 = doc->root()->select_one("#nn1");
        const auto nn2 = doc->root()->select_one("#nn2");
        const auto np1 = doc->root()->select_one("#np1");
        const auto np2 = doc->root()->select_one("#np2");
        const auto pn1 = doc->root()->select_one("#pn1");
        const auto pn2 = doc->root()->select_one("#pn2");
        ok &= check(nn1 && nn2 && np1 && np2 && pn1 && pn2, "the margin collapse boxes should exist");
        if(nn1 && nn2 && np1 && np2 && pn1 && pn2)
        {
            ok &= check(nn2->get_placement().y == nn1->get_placement().y + 10_px,
                        "two adjoining negative margins collapse to the most negative margin");
            ok &= check(np2->get_placement().y == np1->get_placement().y + 25_px,
                        "a negative margin is deducted from a following positive margin");
            ok &= check(pn2->get_placement().y == pn1->get_placement().y + 25_px,
                        "a negative margin is deducted from a preceding positive margin");
        }
    }

    // CSS 2.1 8.3.1: a first child's negative top margin collapses with its borderless parent's
    // top margin, moving the parent box and the child together.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}</style>"
            "<div id=spacer style='height:50px'></div>"
            "<div id=parent><div id=first style='height:20px;margin-top:-10px'></div></div>"
            "<div id=after style='height:10px'></div>",
            &container);
        doc->render(800);

        const auto spacer = doc->root()->select_one("#spacer");
        const auto parent = doc->root()->select_one("#parent");
        const auto first  = doc->root()->select_one("#first");
        const auto after  = doc->root()->select_one("#after");
        ok &= check(spacer && parent && first && after, "the first child margin boxes should exist");
        if(spacer && parent && first && after)
        {
            ok &= check(parent->get_placement().y == spacer->get_placement().y + 40_px,
                        "a first child's negative top margin moves the parent box up");
            ok &= check(first->get_placement().y == parent->get_placement().y,
                        "the collapsed first child starts at the parent content top");
            ok &= check(after->get_placement().y == parent->get_placement().y + 20_px,
                        "the parent height excludes the collapsed first child margin");
        }
    }

    // CSS 2.1 8.3.1: a last child's negative bottom margin collapses with the parent's bottom
    // margin and stays outside the parent's height.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}</style>"
            "<div id=parent><div id=last style='height:20px;margin-bottom:-10px'></div></div>"
            "<div id=after style='height:10px'></div>",
            &container);
        doc->render(800);

        const auto parent = doc->root()->select_one("#parent");
        const auto last   = doc->root()->select_one("#last");
        const auto after  = doc->root()->select_one("#after");
        ok &= check(parent && last && after, "the last child margin boxes should exist");
        if(parent && last && after)
        {
            ok &= check(parent->get_placement().height == 20_px,
                        "the parent height excludes the collapsed last child margin");
            ok &= check(after->get_placement().y == parent->get_placement().y + 10_px,
                        "the collapsed negative bottom margin moves the following box up");
        }
    }

    // CSS 2.1 8.3.1: a parent's own negative top and bottom margins collapse with its children.
    {
        grid_test_container top_container;
        const auto          top_doc = document::createFromString(
            "<style>body{margin:0}</style>"
            "<div id=spacer style='height:50px'></div>"
            "<div id=ptop style='margin-top:-10px'><div id=ctop style='height:20px;margin-top:20px'></div></div>",
            &top_container);
        top_doc->render(800);

        const auto spacer = top_doc->root()->select_one("#spacer");
        const auto ptop   = top_doc->root()->select_one("#ptop");
        const auto ctop   = top_doc->root()->select_one("#ctop");
        ok &= check(spacer && ptop && ctop, "the negative parent top margin boxes should exist");
        if(spacer && ptop && ctop)
        {
            ok &= check(ptop->get_placement().y == spacer->get_placement().y + 60_px,
                        "a negative parent top margin collapses with a positive first child margin");
            ok &= check(ctop->get_placement().y == ptop->get_placement().y,
                        "the collapsed first child starts at the parent content top");
            ok &= check(ptop->get_placement().height == 20_px,
                        "the parent height excludes the collapsed first child margin");
        }

        grid_test_container bottom_container;
        const auto          bottom_doc = document::createFromString(
            "<style>body{margin:0}</style>"
            "<div id=pbottom style='margin-bottom:-10px'>"
            "<div id=cbottom style='height:20px;margin-bottom:20px'></div></div>"
            "<div id=after style='height:10px'></div>",
            &bottom_container);
        bottom_doc->render(800);

        const auto pbottom = bottom_doc->root()->select_one("#pbottom");
        const auto cbottom = bottom_doc->root()->select_one("#cbottom");
        const auto after   = bottom_doc->root()->select_one("#after");
        ok &= check(pbottom && cbottom && after, "the negative parent bottom margin boxes should exist");
        if(pbottom && cbottom && after)
        {
            ok &= check(pbottom->get_placement().height == 20_px,
                        "a negative parent bottom margin collapses with a positive last child margin");
            ok &= check(after->get_placement().y == pbottom->get_placement().y + 30_px,
                        "the collapsed positive bottom margin positions the following box");
        }
    }

    // CSS 2.1 8.3.1: a child's top margin that collapses with its first child's margin is used
    // when collapsing with the preceding sibling's bottom margin.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}</style>"
            "<div id=spacer style='height:50px'></div>"
            "<div id=first><div style='height:20px;margin:20px 0'></div></div>"
            "<div id=second><div style='height:20px;margin:20px 0'></div></div>",
            &container);
        doc->render(800);

        const auto spacer = doc->root()->select_one("#spacer");
        const auto first  = doc->root()->select_one("#first");
        const auto second = doc->root()->select_one("#second");
        ok &= check(spacer && first && second, "the margin collapse boxes should exist");
        if(spacer && first && second)
        {
            ok &= check(first->get_placement().y == spacer->get_placement().y + 70_px,
                        "the first child's collapsed top margin offsets the following block");
            ok &= check(second->get_placement().y == first->get_placement().y + first->get_placement().height + 20_px,
                        "the following block collapses its top margin with the preceding block's bottom margin");
        }
    }

    // CSS 2.1 8.3.1: a nested first-child top margin collapses through borderless parents and
    // contributes to their own top margin when adjoining a preceding sibling.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}</style>"
            "<div id=spacer style='height:50px;margin-bottom:16px'></div>"
            "<div id=outer style='margin-top:5px'><div id=middle>"
            "<div id=inner style='height:20px;margin-top:30px'></div></div></div>"
            "<div id=after style='height:10px'></div>",
            &container);
        doc->render(800);

        const auto spacer = doc->root()->select_one("#spacer");
        const auto outer  = doc->root()->select_one("#outer");
        const auto middle = doc->root()->select_one("#middle");
        const auto inner  = doc->root()->select_one("#inner");
        const auto after  = doc->root()->select_one("#after");
        ok &= check(spacer && outer && middle && inner && after, "the nested margin boxes should exist");
        if(spacer && outer && middle && inner && after)
        {
            ok &= check(outer->get_placement().y == spacer->get_placement().y + 80_px,
                        "the nested collapsed top margin replaces the parent's own top margin");
            ok &= check(middle->get_placement().y == outer->get_placement().y &&
                            inner->get_placement().y == outer->get_placement().y,
                        "the collapsed margins through borderless parents align their boxes");
            ok &= check(after->get_placement().y == outer->get_placement().y + outer->get_placement().height,
                        "the following block starts below the parent's collapsed content height");
        }
    }

    // CSS 2.1 8.3.1: an ordinary empty block (no clear) collapses its top and bottom margins
    // through to its following sibling, and the collapsed-through box keeps its border edge.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}</style>"
            "<div id=a style='height:20px;margin-bottom:20px'></div>"
            "<div id=empty style='margin-top:20px;margin-bottom:30px'></div>"
            "<div id=after style='height:20px;margin-top:10px'></div>",
            &container);
        doc->render(800);

        const auto empty = doc->root()->select_one("#empty");
        const auto after = doc->root()->select_one("#after");
        ok &= check(empty && after, "the collapsed-through empty boxes should exist");
        if(empty && after)
        {
            ok &= check(empty->get_placement().y == 40_px,
                        "an empty block's top border edge uses its own top margin");
            ok &= check(empty->get_placement().height == 0_px, "an empty collapsed-through block has no height");
            ok &= check(after->get_placement().y == 50_px,
                        "the largest adjoining margin positions the following block");
        }
    }

    // CSS 2.1 8.3.1: a leading collapsed-through child collapses its margins with the parent's
    // top margin; the following sibling stays at the parent's content top.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}</style>"
            "<div id=spacer style='height:10px'></div>"
            "<div id=parent><div id=empty style='margin:40px 0'></div>"
            "<div id=after style='height:20px;margin-top:40px'></div></div>",
            &container);
        doc->render(800);

        const auto parent = doc->root()->select_one("#parent");
        const auto empty  = doc->root()->select_one("#empty");
        const auto after  = doc->root()->select_one("#after");
        ok &= check(parent && empty && after, "the leading collapsed-through boxes should exist");
        if(parent && empty && after)
        {
            ok &= check(parent->get_placement().y == 50_px,
                        "the leading child's margins move the borderless parent down");
            ok &= check(empty->get_placement().y == parent->get_placement().y,
                        "a leading collapsed-through child shares the parent's border edge");
            ok &= check(after->get_placement().y == parent->get_placement().y,
                        "the following sibling also shares the parent's border edge");
            ok &= check(parent->get_placement().height == 20_px,
                        "the parent's height is the following sibling's height");
        }
    }

    // CSS 2.1 8.3.1: three or more mixed-sign margins collapse to the largest positive margin
    // plus the most negative one.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}</style>"
            "<div id=a style='height:20px;margin-bottom:-10px'></div>"
            "<div id=empty style='margin-top:20px;margin-bottom:20px'></div>"
            "<div id=b style='height:20px;margin-top:30px'></div>",
            &container);
        doc->render(800);

        const auto empty = doc->root()->select_one("#empty");
        const auto b     = doc->root()->select_one("#b");
        ok &= check(empty && b, "the mixed-sign margin boxes should exist");
        if(empty && b)
        {
            ok &= check(empty->get_placement().y == 30_px,
                        "a collapsed-through block keeps the collapsed top edge");
            ok &= check(b->get_placement().y == 40_px,
                        "the most-negative margin is deducted from the largest positive margin");
        }
    }

    // CSS 2.1 8.3.1: nested collapsed-through wrappers, floats and out-of-flow boxes do not
    // interrupt the parent top-margin chain.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}</style>"
            "<div id=c1 style='margin:2px'><div id=c2 style='margin:-4px 20px'>"
            "<div id=c3 style='margin:0 0 14px'></div></div></div>"
            "<div id=flt style='float:left;width:20px;height:10px'></div>"
            "<div id=c4 style='margin:50px'></div>"
            "<div id=after style='height:10px'></div>",
            &container);
        doc->render(800);

        const auto c1    = doc->root()->select_one("#c1");
        const auto c3    = doc->root()->select_one("#c3");
        const auto flt   = doc->root()->select_one("#flt");
        const auto c4    = doc->root()->select_one("#c4");
        const auto after = doc->root()->select_one("#after");
        ok &= check(c1 && c3 && flt && c4 && after, "the nested collapsed-through boxes should exist");
        if(c1 && c3 && flt && c4 && after)
        {
            ok &= check(c1->get_placement().y == 46_px && c3->get_placement().y == 46_px &&
                            flt->get_placement().y == 46_px && c4->get_placement().y == 46_px &&
                            after->get_placement().y == 46_px,
                        "the nested, float and empty margins collapse into the body top margin");
        }
    }

    // CSS 2.1 8.3.1: a zero-height in-flow BFC child prevents its parent's top and bottom
    // margins from collapsing through each other.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}</style>"
            "<div id=empty style='margin:20px 0'><div style='display:flex'></div></div>"
            "<div id=after style='height:10px'></div>",
            &container);
        doc->render(800);

        const auto empty = doc->root()->select_one("#empty");
        const auto after = doc->root()->select_one("#after");
        ok &= check(empty && after, "the BFC-parent collapse-through boxes should exist");
        if(empty && after)
        {
            ok &= check(empty->get_placement().y == 20_px && empty->get_placement().height == 0_px,
                        "a zero-height BFC child keeps the parent's box at its top margin");
            ok &= check(after->get_placement().y == 40_px,
                        "both parent margins count when the BFC child blocks collapse-through");
        }
    }

    // CSS 2.1 8.3.1: collapsed-through margins must not leave a phantom margin box in the
    // document bounds.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}</style>"
            "<div id=empty style='margin-top:100px'></div>"
            "<div id=ref style='height:50px;margin-top:200px'></div>",
            &container);
        doc->render(800);

        const auto empty = doc->root()->select_one("#empty");
        const auto ref   = doc->root()->select_one("#ref");
        ok &= check(empty && ref, "the collapsed-through bounds boxes should exist");
        if(empty && ref)
        {
            ok &= check(empty->get_placement().y == 200_px && ref->get_placement().y == 200_px,
                        "the empty and reference boxes share the collapsed margin position");
            ok &= check(doc->height() == 250_px,
                        "the collapsed-through margin does not add a phantom margin box to the document");
        }
    }

    // CSS 2.1 8.3.1: a relative collapsed-through box positions absolute descendants and the
    // following static sibling relative to its collapsed border edge.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}</style>"
            "<div id=rel style='position:relative;margin-bottom:80px'>"
            "<div id=abs style='position:absolute;top:0;left:0;width:10px;height:10px'></div></div>"
            "<div id=static style='height:16px'></div>",
            &container);
        doc->render(800);

        const auto rel    = doc->root()->select_one("#rel");
        const auto abs    = doc->root()->select_one("#abs");
        const auto static_el = doc->root()->select_one("#static");
        ok &= check(rel && abs && static_el, "the relative collapsed-through boxes should exist");
        if(rel && abs && static_el)
        {
            ok &= check(rel->get_placement().y == 80_px && abs->get_placement().y == 80_px,
                        "the absolute descendant follows the collapsed relative box");
            ok &= check(static_el->get_placement().y == 80_px,
                        "the next static sibling follows the collapsed relative box");
        }
    }

    // CSS 2.1 8.3.1: nested collapsed-through blocks place their box edges and floats as if the
    // inner block had a non-zero bottom border.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}</style>"
            "<div id=outer style='border-top:3px solid white'><div id=top style='height:16px'></div>"
            "<div id=b1 style='margin-bottom:16px'><div id=b2 style='margin-bottom:16px'>"
            "<div id=fl style='float:left;width:100px;height:16px'></div></div></div></div>",
            &container);
        doc->render(800);

        const auto b1 = doc->root()->select_one("#b1");
        const auto b2 = doc->root()->select_one("#b2");
        const auto fl = doc->root()->select_one("#fl");
        ok &= check(b1 && b2 && fl, "the nested float collapse-through boxes should exist");
        if(b1 && b2 && fl)
        {
            ok &= check(b1->get_placement().y == 35_px && b2->get_placement().y == 35_px &&
                            fl->get_placement().y == 35_px,
                        "the collapsed-through borders and float share the collapsed margin edge");
        }
    }

    // Spanning cells use the rows' post-alignment heights and include inter-row border spacing.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}table{border-spacing:0 4px}td{padding:0;vertical-align:baseline}"
            ".small{font:10px/10px sans-serif}.large{font:30px/30px sans-serif}"
            "#collapsed23{border-collapse:collapse}</style>"
            "<table id=baseline23><tr><td><div class=small>x</div></td>"
            "<td rowspan=2><div class=large>x</div></td></tr><tr><td></td></tr></table>"
            "<table id=top23><tr><td rowspan=2 style='height:30px;vertical-align:top'></td>"
            "<td style='height:10px;vertical-align:top'></td></tr>"
            "<tr><td style='height:10px;vertical-align:top'></td></tr></table>"
            "<table id=collapsed23><tr><td><div class=small>x</div></td>"
            "<td rowspan=2><div class=large>x</div></td></tr><tr><td></td></tr></table>",
            &container);
        doc->render(800);

        const auto baseline  = doc->root()->select_one("#baseline23");
        const auto top       = doc->root()->select_one("#top23");
        const auto collapsed = doc->root()->select_one("#collapsed23");
        ok &= check(baseline && top && collapsed, "the spanning-row tables should exist");
        if(baseline && top && collapsed)
        {
            ok &= check(baseline->get_placement().height == 42_px,
                        "baseline growth in the first row must not be added again to the last row");
            ok &= check(top->get_placement().height == 38_px,
                        "inter-row spacing counts toward a top-aligned cell's spanning height");
            ok &= check(collapsed->get_placement().height == 30_px,
                        "collapsed rows must fit the spanning cell without separate-border spacing");
        }
    }

    // CSS 2.1 17.2.1: consecutive row groups share one anonymous table, so their columns line up.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0;font-size:16px}"
            ".rg{display:table-row-group}.r{display:table-row}.c{display:table-cell}</style>"
            "<div><div class=rg><div class=r><div class=c id=ga>abcdef</div></div></div>"
            "<div class=rg><div class=r><div class=c id=gb>a</div></div></div></div>",
            &container);
        doc->render(800);

        const auto ga = doc->root()->select_one("#ga");
        const auto gb = doc->root()->select_one("#gb");
        ok           &= check(ga && gb, "the row group cells should exist");
        if(ga && gb)
        {
            ok &= check(ga->get_placement().width == 48_px && gb->get_placement().width == 48_px,
                        "row groups of one block must share the anonymous table columns");
            ok &= check(ga->get_placement().y < gb->get_placement().y, "the second row group is below the first");
        }
    }

    // CSS 2.1 17.2.1: a table nested between two cells becomes a cell of the same row.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0;font-size:16px}"
            ".t{display:table}.r{display:table-row}.c{display:table-cell}</style>"
            "<div class=t><div class=c id=na>aa</div>"
            "<div class=t id=nested><div class=r><div class=c>bb</div></div></div>"
            "<div class=c id=nc>cc</div></div>",
            &container);
        doc->render(800);

        const auto na     = doc->root()->select_one("#na");
        const auto nested = doc->root()->select_one("#nested");
        const auto nc     = doc->root()->select_one("#nc");
        ok               &= check(na && nested && nc, "the nested table should exist");
        if(na && nested && nc)
        {
            ok &= check(na->get_placement().y == nc->get_placement().y,
                        "a nested table between two cells must not break the row");
            ok &= check(na->get_placement().x < nested->get_placement().x &&
                            nested->get_placement().x < nc->get_placement().x,
                        "the nested table sits between the two cells");
        }
    }

    // CSS 2.1 17.2.1: cells inside an inline box generate an inline-table, so the text around
    // them stays on the same line.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0;font-size:16px}.c{display:table-cell}</style>"
            "<div id=line>a<span><span class=c id=ia>b</span><span class=c id=ic>c</span></span>d</div>",
            &container);
        doc->render(800);

        const auto line = doc->root()->select_one("#line");
        const auto ia   = doc->root()->select_one("#ia");
        const auto ic   = doc->root()->select_one("#ic");
        ok             &= check(line && ia && ic, "the inline table cells should exist");
        if(line && ia && ic)
        {
            ok &= check(line->get_placement().height == 16_px,
                        "cells inside an inline box must not turn the content into blocks");
            ok &= check(ia->get_placement().y == ic->get_placement().y, "the cells share one row");
            ok &= check(ia->get_placement().x < ic->get_placement().x, "the cells are laid out in order");
        }
    }

    // The cellpadding attribute maps to the padding of the cells, overriding the 1px default.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0;font-size:16px}</style>"
            "<table cellpadding=0 id=pad0><tr><td id=p0>ab</td></tr></table>"
            "<table id=pad1><tr><td id=p1>ab</td></tr></table>",
            &container);
        doc->render(800);

        const auto pad0 = doc->root()->select_one("#pad0");
        const auto pad1 = doc->root()->select_one("#pad1");
        ok             &= check(pad0 && pad1, "the cellpadding tables should exist");
        if(pad0 && pad1)
        {
            ok &= check(pad0->get_placement().width == 20_px,
                        "cellpadding=0 removes the default cell padding (2px spacing + 16px text)");
            ok &= check(pad1->get_placement().width == 22_px,
                        "without cellpadding the cells keep the 1px default padding");
        }
    }

    // White space of a `white-space: pre` row is content and gets a cell of its own; collapsible
    // white space between cells is dropped.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0;font-size:16px}"
            ".t{display:table}.r{display:table-row}.c{display:table-cell}</style>"
            "<div class=t id=pre><div class='r' style='white-space:pre'>"
            "<div class=c>a</div> b <div class=c>c</div></div></div>"
            "<div class=t id=normal><div class='r'>"
            "<div class=c>a</div> b <div class=c>c</div></div></div>",
            &container);
        doc->render(800);

        const auto pre    = doc->root()->select_one("#pre");
        const auto normal = doc->root()->select_one("#normal");
        ok               &= check(pre && normal, "the white space tables should exist");
        if(pre && normal)
        {
            ok &= check(normal->get_placement().width == 24_px,
                        "collapsible white space between cells is dropped (three 8px cells)");
            ok &= check(pre->get_placement().width == 40_px,
                        "white-space: pre keeps the spaces around the anonymous cell (8px + 24px + 8px)");
        }
    }

    // CSS 2.1 17.6.2: in the collapsing border model a table does not have padding, so the table box
    // is the same with and without it (the separated model keeps the padding).
    {
        const auto table_box = [](const char* collapse, const char* padding) {
            grid_test_container container;
            std::string         html = "<style>body{margin:0;font-size:16px}table{border-collapse:";
            html += collapse;
            html += ";border:2px solid #000;";
            html += padding;
            html += "}td{width:60px;height:10px;padding:0;border:0}</style>"
                    "<table id=t><tr><td id=c></td></tr></table>";
            const auto doc = document::createFromString(html, &container);
            doc->render(800);
            const auto t = doc->root()->select_one("#t");
            const auto c = doc->root()->select_one("#c");
            return t && c ? std::make_tuple(t->get_placement(), c->get_placement())
                          : std::make_tuple(position(), position());
        };

        const auto plain     = table_box("collapse", "");
        const auto padded    = table_box("collapse", "padding:20px");
        const auto separate  = table_box("separate", "padding:20px");
        const auto sep_plain = table_box("separate", "");

        ok &= check(std::get<0>(plain).x == 1_px && std::get<0>(plain).width == 62_px,
                    "the collapsing table's content box starts after half of its outer collapsed border");
        ok &= check(std::get<1>(plain).width == 60_px,
                    "a specified cell width is the content width in the collapsing border model");
        ok &= check(std::get<0>(padded) == std::get<0>(plain),
                    "the collapsing border model ignores the table's padding");
        ok &= check(std::get<1>(padded) == std::get<1>(plain),
                    "padding on a collapsing table does not move or resize its cells");
        ok &= check(std::get<0>(separate).x == std::get<0>(sep_plain).x + 20_px,
                    "the separated border model keeps the table's padding");
        ok &= check(std::get<0>(separate).width == std::get<0>(sep_plain).width,
                    "padding on a separated table sits outside its content box");
    }

    // CSS 2.1 17.6.2: a cell box holds the inner half of the collapsed borders of its slot, so the
    // cell's content box is inset from the table's content box by that half and the cells tile.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0;font-size:16px}"
            "table{border-collapse:collapse;border:0}"
            "td{width:60px;height:10px;padding:0;border:4px solid #000}"
            "</style>"
            "<table id=t><tr><td id=c1></td><td id=c2></td></tr></table>",
            &container);
        doc->render(800);

        const auto t  = doc->root()->select_one("#t");
        const auto c1 = doc->root()->select_one("#c1");
        const auto c2 = doc->root()->select_one("#c2");
        ok &= check(t && c1 && c2, "the collapsing table with bordered cells should exist");
        if(t && c1 && c2)
        {
            const pixel_t half = 2_px; // half of the 4px collapsed border on each edge
            ok &= check(c1->get_placement().x == t->get_placement().x + half,
                        "a cell starts half a collapsed border inside the table's content box");
            ok &= check(c2->get_placement().x - c1->get_placement().x ==
                            c1->get_placement().width + half * 2,
                        "collapsing cells tile: the cells' pitch is their content plus the border halves");
        }
    }

    // CSS 2.1 17.6.2: a column group's border surrounds the group, so it only separates the group
    // from its neighbours; the edges between the group's own columns stay borderless.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0;font-size:16px}"
            "table{border-collapse:collapse}"
            "colgroup{border:10px solid #000}"
            "td{width:20px;height:10px;padding:0;border:0}"
            "</style>"
            "<table id=t><colgroup><col><col></colgroup><colgroup><col><col></colgroup>"
            "<tr><td id=c1></td><td id=c2></td><td id=c3></td><td id=c4></td></tr></table>",
            &container);
        doc->render(800);

        const auto t  = doc->root()->select_one("#t");
        const auto c1 = doc->root()->select_one("#c1");
        const auto c2 = doc->root()->select_one("#c2");
        const auto c3 = doc->root()->select_one("#c3");
        const auto c4 = doc->root()->select_one("#c4");
        ok &= check(t && c1 && c2 && c3 && c4, "the column-group table should exist");
        if(t && c1 && c2 && c3 && c4)
        {
            ok &= check(c2->get_placement().x - c1->get_placement().x == c1->get_placement().width,
                        "a column group's border is not painted between its own columns");
            ok &= check(c4->get_placement().x - c3->get_placement().x == c3->get_placement().width,
                        "a column group's border is not painted between its own columns");
            ok &= check(c3->get_placement().x - c2->get_placement().x ==
                            c2->get_placement().width + 10_px,
                        "a column group's border separates it from the neighbouring group");
        }
    }

    // CSS 2.1 17.6.2: a cell's width and height are content sizes and the grid adds the cell's
    // padding and half of the collapsed borders, so equal values give a square.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0;font-size:16px}"
            "table{border-collapse:collapse}"
            "td{width:30px;height:30px;padding:2px;border:3px solid #000}"
            "</style>"
            "<table id=t><tr><td id=c1></td><td id=c2></td></tr>"
            "<tr><td id=c3></td><td id=c4></td></tr></table>",
            &container);
        doc->render(800);

        const auto c1 = doc->root()->select_one("#c1");
        const auto c2 = doc->root()->select_one("#c2");
        const auto c3 = doc->root()->select_one("#c3");
        ok &= check(c1 && c2 && c3, "the collapsing square-cell table should exist");
        if(c1 && c2 && c3)
        {
            // content 30 + padding 2 + 2 + collapsed border halves 1.5 + 1.5
            const pixel_t pitch = 37_px;
            ok &= check(c1->get_placement().width == 30_px && c1->get_placement().height == 30_px,
                        "a collapsing cell's width and height are both content sizes");
            ok &= check(c2->get_placement().x - c1->get_placement().x == pitch,
                        "a collapsing cell's horizontal pitch adds its padding and the border halves");
            ok &= check(c3->get_placement().y - c1->get_placement().y == pitch,
                        "a collapsing cell's vertical pitch adds its padding and the border halves");
        }
    }

    {
        grid_test_container container;
        const auto doc = document::createFromString("<style>body{margin:0}table{direction:rtl;border-collapse:collapse}"
                                                    "td{width:30px;height:20px;padding:0;border:4px solid}"
                                                    "#first{border-color:red}#second{border-color:blue}</style>"
                                                    "<table><tr><td id=first></td><td id=second></td></tr></table>",
                                                    &container);
        doc->render(800);
        const auto first   = doc->root()->select_one("#first");
        const auto second  = doc->root()->select_one("#second");
        ok                &= check(first && second && first->get_placement().x > second->get_placement().x,
                                   "RTL table columns run from right to left");
        if(first && second)
        {
            const auto first_render   = first->get_render_item();
            const auto second_render  = second->get_render_item();
            ok                       &= check(first_render && second_render && first_render->paint_borders() &&
                                                  second_render->paint_borders() &&
                                                  first_render->paint_borders()->left.color == web_color(255, 0, 0) &&
                                                  second_render->paint_borders()->right.color == web_color(255, 0, 0),
                                              "the rightmost cell wins an equal collapsed-border conflict in RTL");
        }
    }
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>table{direction:rtl;border-collapse:collapse}td{width:20px;height:10px;padding:0}"
            "colgroup{border-left:6px solid red;border-right:10px solid blue}</style>"
            "<table><colgroup><col><col></colgroup><tr><td id=first></td><td id=last></td></tr></table>",
            &container);
        doc->render(800);
        const auto first = doc->root()->select_one("#first");
        const auto last  = doc->root()->select_one("#last");
        ok &= check(first && last && first->get_render_item() && last->get_render_item() &&
                                              first->get_render_item()->paint_borders() && last->get_render_item()->paint_borders() &&
                                              first->get_render_item()->paint_borders()->right.width == 10_px &&
                                              first->get_render_item()->paint_borders()->left.width == 0_px &&
                                              last->get_render_item()->paint_borders()->left.width == 6_px &&
                                              last->get_render_item()->paint_borders()->right.width == 0_px,
                    "RTL column-group borders surround the physical outer edges only");
    }

    // An inline table with an empty sized cell takes the baseline from the cell's bottom, so the
    // table stays at the top of the line (CSS 2.1 17.5.3).
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:16px}</style>"
            "<div><div id=table style='display:inline-table;border-spacing:0'>"
            "<div style='display:table-row'><div style='display:table-cell;height:50px;width:50px'></div></div>"
            "</div></div><div id=after style='height:10px'></div>",
            &container);
        doc->render(800);
        const auto table = doc->root()->select_one("#table");
        const auto after = doc->root()->select_one("#after");
        ok &= check(table && after && table->get_placement().y == 0_px && table->get_placement().height == 50_px &&
                        after->get_placement().y == 50_px,
                    "an inline table takes the baseline from its cell bottom");
    }

    // Cells spanning several columns are distributed narrowest span first: a wide span then only adds
    // what its columns still lack once the narrower spans inside it are counted. A colspan=4 cell of
    // 400px over a colspan=2 cell of 300px makes a 400px table (it was 500px: the wide span was spread
    // over all four columns first, then the narrow one added to two of them again).
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}table{border-spacing:0}td{padding:0}div{height:10px}</style>"
            "<table id=spans><tr><td colspan=4><div style='width:400px'></div></td></tr>"
            "<tr><td colspan=2><div style='width:300px'></div></td><td></td><td></td></tr></table>",
            &container);
        doc->render(800);
        const auto spans  = doc->root()->select_one("#spans");
        ok               &= check(spans && spans->get_placement().width == 400_px,
                                  "a wide column span must not be added again after a narrower span inside it");
    }

    // HTML align containers center/right-align direct child tables (case-insensitively), and
    // tables reset inherited text-align to initial so inner cells are not centered unless styled.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0}table{border-spacing:0}td{padding:0}</style>"
            "<table width='100%'><tr><td align='CENTER'>"
            "<table id=card width='300'><tr><td id=cell>hello</td></tr></table>"
            "<table id=styled width='200' style='text-align:right'><tr><td id=rcell>hi</td></tr></table>"
            "</td></tr></table>"
            "<table width='100%'><tr><td align='right'>"
            "<table id=right_tbl width='100'><tr><td>r</td></tr></table>"
            "<table id=explicit_center align='center' width='100'><tr><td>c</td></tr></table>"
            "</td></tr></table>"
            "<center><table id=center_tbl width='200'><tr><td id=center_cell>c</td></tr></table></center>",
            &container);
        doc->render(600);
        const auto card            = doc->root()->select_one("#card");
        const auto cell            = doc->root()->select_one("#cell");
        const auto rcell           = doc->root()->select_one("#rcell");
        const auto right_tbl       = doc->root()->select_one("#right_tbl");
        const auto explicit_center = doc->root()->select_one("#explicit_center");
        const auto center_tbl      = doc->root()->select_one("#center_tbl");
        const auto center_cell     = doc->root()->select_one("#center_cell");
        ok &= check(card && card->get_placement().x == 150_px && card->get_placement().width == 300_px,
                    "td[align=CENTER] must center a direct child table");
        ok &= check(cell && cell->css().get_text_align() == text_align_start,
                    "table must reset inherited text-align to initial for inner cells");
        ok &= check(rcell && rcell->css().get_text_align() == text_align_right,
                    "author text-align on a table must override the UA reset");
        ok &= check(right_tbl && right_tbl->get_placement().x == 500_px && right_tbl->get_placement().width == 100_px,
                    "td[align=right] must right-align a direct child table");
        ok &= check(explicit_center && explicit_center->get_placement().x == 250_px,
                    "table[align=center] must take precedence over an enclosing td[align=right]");
        ok &= check(center_tbl && center_tbl->get_placement().x == 200_px && center_cell &&
                        center_cell->css().get_text_align() == text_align_start,
                    "<center> must center a child table while resetting its inner text-align");
    }

    // Cleared floats stack vertically, so they contribute only the widest float to a cell's
    // min-content width. A nested table after them must not widen a fixed-width outer table and
    // must slide down beside the floats where it fits.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0}table{border-spacing:0}td{padding:0}</style>"
            "<table width=300 id=outer><tr><td>"
            "<div style='float:left;clear:left;width:120px;height:1px'></div>"
            "<div style='float:left;clear:left;width:100px;height:1px'></div>"
            "<div style='float:left;clear:left;width:80px;height:1px'></div>"
            "<div style='float:left;clear:left;width:60px;height:1px'></div>"
            "<div style='float:left;clear:left;width:40px;height:1px'></div>"
            "<div style='float:left;clear:left;width:20px;height:1px'></div>"
            "<table id=inner><tr><td><div style='width:230px;height:30px'></div></td></tr></table>"
            "</td></tr></table>",
            &container);
        doc->render(800);
        const auto outer = doc->root()->select_one("#outer");
        const auto inner = doc->root()->select_one("#inner");
        ok &= check(outer && outer->get_placement().width == 300_px,
                    "cleared floats must not widen a fixed-width table past its specified width");
        ok &= check(inner && inner->get_placement().x == 60_px && inner->get_placement().y == 3_px,
                    "a table after cleared floats must slide beside the first float row where it fits");
    }

    // An absolutely positioned auto-sized box inside a table cell gets its initial layout.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0}table{border-spacing:0}td{padding:0}"
            "#abs{position:absolute;top:0;left:0}#inner{width:50px;height:30px}</style>"
            "<table><tr><td><div id=abs><div id=inner></div></div></td></tr></table>",
            &container);
        doc->render(800);
        const auto abs   = doc->root()->select_one("#abs");
        const auto inner = doc->root()->select_one("#inner");
        ok &= check(abs && inner, "the positioned cell descendants should exist");
        if(abs && inner)
        {
            ok &= check(abs->get_placement().width == 50_px && abs->get_placement().height == 30_px,
                        "an auto-sized positioned child of a table cell must be laid out");
            ok &= check(inner->get_placement().width == 50_px && inner->get_placement().height == 30_px,
                        "the content of a positioned child of a table cell must be laid out");
        }
    }

    // CSS 2.1 9.7 / 17.2.1: an absolutely positioned table-internal display is blockified and
    // wrapped by the table fixup, but its nested table content must still be laid out.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0}#table{display:table;table-layout:fixed}"
            "#test{display:table-row-group;position:absolute;top:0}"
            "#row{display:table-row}#cell{display:table-cell;width:96px;height:96px}</style>"
            "<div id=table><div id=test><div id=row><div id=cell></div></div></div></div>",
            &container);
        doc->render(800);
        const auto cell = doc->root()->select_one("#cell");
        ok &= check(cell != nullptr, "the nested table cell should exist");
        if(cell)
        {
            ok &= check(cell->get_placement().width == 96_px && cell->get_placement().height == 96_px,
                        "a positioned table-row-group's nested cell must be laid out");
            ok &= check(cell->get_placement().y == 0_px,
                        "the positioned table-row-group must stay at the top of the page");
        }
    }

    // CSS 2.1 17.5.5: a visibility:collapse column takes no width; the table layout is otherwise
    // computed as if the column were present and the column's width is then removed from the table.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}"
            ".t{display:table;border-spacing:0}"
            ".fixed{display:table;table-layout:fixed;width:300px;border-spacing:0}"
            ".col{display:table-column;visibility:collapse;width:100px}"
            ".cg{display:table-column-group;visibility:collapse;width:100px}"
            ".r{display:table-row}"
            ".c{display:table-cell;width:50px;height:40px}</style>"
            "<div class=t id=t1><div class=col></div>"
            "<div class=r><div class=c id=a1></div><div class=c id=a2></div></div></div>"
            "<div class=t id=t2><div class=cg></div>"
            "<div class=r><div class=c id=b1></div></div></div>"
            "<div class=fixed id=t3><div class=col></div>"
            "<div class=r><div class=c style='width:100px' id=d1></div>"
            "<div class=c style='width:100px' id=d2></div></div></div>"
            "<div class=fixed id=t4><div class=col></div>"
            "<div class=r><div class=c id=e1></div></div></div>",
            &container);
        doc->render(800);

        const auto t1 = doc->root()->select_one("#t1");
        const auto a1 = doc->root()->select_one("#a1");
        const auto a2 = doc->root()->select_one("#a2");
        ok           &= check(t1 && a1 && a2, "the collapsed-column table should exist");
        if(t1 && a1 && a2)
        {
            ok &= check(t1->get_placement().width == 50_px && a1->get_placement().width == 0_px &&
                            a2->get_placement().width == 50_px,
                        "a collapsed table column must take no width in an auto-width table");
            ok &= check(a1->get_placement().height == 40_px && a2->get_placement().height == 40_px,
                        "a collapsed column keeps the row height from its cell");
        }

        const auto t2 = doc->root()->select_one("#t2");
        const auto b1 = doc->root()->select_one("#b1");
        ok           &= check(t2 && b1, "the collapsed-column-group table should exist");
        if(t2 && b1)
        {
            ok &= check(t2->get_placement().width == 0_px && b1->get_placement().width == 0_px &&
                            b1->get_placement().height == 40_px,
                        "a collapsed column group must remove the width of the column it generates");
        }

        const auto t3 = doc->root()->select_one("#t3");
        const auto d1 = doc->root()->select_one("#d1");
        const auto d2 = doc->root()->select_one("#d2");
        ok           &= check(t3 && d1 && d2, "the fixed collapsed-column table should exist");
        if(t3 && d1 && d2)
        {
            ok &= check(t3->get_placement().width == 150_px && d1->get_placement().width == 0_px &&
                            d2->get_placement().width == 150_px,
                        "a fixed table keeps each column's share and shrinks by the collapsed column's share");
        }

        const auto t4 = doc->root()->select_one("#t4");
        const auto e1 = doc->root()->select_one("#e1");
        ok           &= check(t4 && e1, "the all-collapsed fixed table should exist");
        if(t4 && e1)
        {
            ok &= check(t4->get_placement().width == 0_px && e1->get_placement().width == 0_px &&
                            e1->get_placement().height == 40_px,
                        "a fixed table with only collapsed columns takes no width");
        }
    }

    // CSS 2.1 17.5.5: cells in a collapsed column are laid out at the column's pre-collapse width,
    // so their content does not wrap at zero width and inflate the row height. A cell in a
    // collapsed column must contribute its natural height to the row, while its box stays zero wide.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}"
            ".t{display:table}"
            ".col{display:table-column}"
            ".cg{display:table-column-group}"
            ".collapse{visibility:collapse}"
            ".r{display:table-row}"
            ".c{display:table-cell}</style>"
            "<div class=t id=h1><div class=col></div><div class='col collapse'></div><div class=col></div>"
            "<div class=r><div class=c id=a1>Filler Text</div><div class=c id=a2>This test failed.</div>"
            "<div class=c id=a3>Filler Text</div></div>"
            "<div class=r><div class=c>Filler Text</div><div class=c>This test failed.</div>"
            "<div class=c>Filler Text</div></div></div>"
            "<div class=t id=h2><div class=cg><div class=col></div><div class=col></div></div>"
            "<div class='cg collapse'><div class=col></div><div class=col></div></div>"
            "<div class=r><div class=c id=b1>Filler Text</div><div class=c id=b2>Filler Text</div>"
            "<div class=c id=b3>This test</div><div class=c id=b4>failed.</div></div>"
            "<div class=r><div class=c>Filler Text</div><div class=c>Filler Text</div>"
            "<div class=c>This test</div><div class=c>failed.</div></div></div>"
            "<div class=t id=h3><div class='col collapse'></div>"
            "<div class=r><div class=c id=c1>one two three four five</div></div></div>"
            "<div class=t id=h4><div class='col collapse' style='width:24px'></div>"
            "<div class=r><div class=c id=d1>one two</div></div></div>"
            "<div style='display:inline-table' id=h5><div class='col collapse'></div>"
            "<div class=r><div class=c id=e1>one two three four five</div></div></div>",
            &container);
        doc->render(800);

        const auto h1 = doc->root()->select_one("#h1");
        const auto a1 = doc->root()->select_one("#a1");
        const auto a2 = doc->root()->select_one("#a2");
        const auto a3 = doc->root()->select_one("#a3");
        ok           &= check(h1 && a1 && a2 && a3, "the collapsed-column row-height table should exist");
        if(h1 && a1 && a2 && a3)
        {
            ok &= check(h1->get_placement().width == 176_px && h1->get_placement().height == 32_px,
                        "a collapsed column must not widen the table or inflate its height");
            ok &= check(a1->get_placement().width == 88_px && a1->get_placement().height == 16_px &&
                            a2->get_placement().width == 0_px && a2->get_placement().height == 16_px &&
                            a3->get_placement().width == 88_px && a3->get_placement().height == 16_px,
                        "the collapsed cell's content must be laid out at its column width, keeping one row line");
        }

        const auto h2 = doc->root()->select_one("#h2");
        const auto b1 = doc->root()->select_one("#b1");
        const auto b3 = doc->root()->select_one("#b3");
        ok           &= check(h2 && b1 && b3, "the collapsed-column-group row-height table should exist");
        if(h2 && b1 && b3)
        {
            ok &= check(h2->get_placement().width == 176_px && h2->get_placement().height == 32_px,
                        "a collapsed column group must not inflate the table height");
            ok &= check(b1->get_placement().width == 88_px && b1->get_placement().height == 16_px &&
                            b3->get_placement().width == 0_px && b3->get_placement().height == 16_px,
                        "cells in a collapsed column group must be laid out at their column width");
        }

        const auto h3 = doc->root()->select_one("#h3");
        const auto c1 = doc->root()->select_one("#c1");
        ok           &= check(h3 && c1, "the collapsed-only column table should exist");
        if(h3 && c1)
        {
            ok &= check(h3->get_placement().width == 0_px && h3->get_placement().height == 16_px &&
                            c1->get_placement().width == 0_px && c1->get_placement().height == 16_px,
                        "a collapsed-only auto column keeps one max-content line height");
        }

        const auto h4 = doc->root()->select_one("#h4");
        const auto d1 = doc->root()->select_one("#d1");
        ok           &= check(h4 && d1, "the narrow collapsed-column table should exist");
        if(h4 && d1)
        {
            ok &= check(h4->get_placement().width == 0_px && d1->get_placement().height == 32_px,
                        "a collapsed column with an explicit width wraps its content at that width");
        }

        const auto h5 = doc->root()->select_one("#h5");
        const auto e1 = doc->root()->select_one("#e1");
        ok           &= check(h5 && e1, "the inline-table collapsed-column table should exist");
        if(h5 && e1)
        {
            ok &= check(h5->get_placement().width == 0_px && h5->get_placement().height == 16_px &&
                            e1->get_placement().width == 0_px && e1->get_placement().height == 16_px,
                        "an inline-table with a collapsed column keeps one line height for its cell");
        }
    }

    // A definite table-cell height is the percentage-height base for its children, while the
    // cell still uses its content to grow the row beyond that minimum.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            std::string(page_style) +
                "<table class=fixed style='width:100px' id=t40>"
                "<tr><td style='height:60px' id=a40><div style='height:100%' id=b40></div></td></tr>"
                "</table>"
                "<table class=fixed style='width:100px' id=t41>"
                "<tr><td style='height:10px' id=a41><div style='height:100%' id=b41>"
                "<div style='height:50px'></div></div></td></tr></table>",
            &container);
        doc->render(800);

        const auto t40  = doc->root()->select_one("#t40");
        const auto a40  = doc->root()->select_one("#a40");
        const auto b40  = doc->root()->select_one("#b40");
        const auto a41  = doc->root()->select_one("#a41");
        const auto b41  = doc->root()->select_one("#b41");
        ok             &= check(t40 && a40 && b40 && a41 && b41, "the percentage-height cell tables should exist");
        if(t40 && a40 && b40 && a41 && b41)
        {
            ok &= check(a40->get_placement().height == 60_px && b40->get_placement().height == 60_px,
                        "a percentage-height child must fill an explicitly sized table cell");
            ok &= check(b41->get_placement().height == 10_px,
                        "percentage height resolves against the cell's specified height");
        }
    }

    // A cell with both colspan and rowspan occupies every slot of its rectangle: a later row
    // must not place a cell inside one of the spanned columns, and a row-group boundary must
    // also clip the copied rowspans on the placeholder slots.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            std::string(page_style) +
                "<style>table{border-spacing:0}td{padding:0}</style>"
                "<table id=spanrow>"
                "<tr><td colspan=2 rowspan=2 style='width:80px;height:40px' id=a></td>"
                "<td style='width:60px' id=b></td></tr>"
                "<tr><td id=c></td></tr>"
                "<tr><td colspan=2 id=d></td><td id=e></td></tr>"
                "</table>"
                "<table id=spangroups>"
                "<tbody><tr><td colspan=2 rowspan=5 style='width:40px;height:20px' id=g0></td>"
                "<td style='width:40px' id=g1></td></tr>"
                "<tr><td id=g2></td></tr></tbody>"
                "<tbody><tr><td id=g3></td><td id=g4></td><td id=g5></td></tr></tbody>"
                "</table>",
            &container);
        doc->render(800);

        const auto a  = doc->root()->select_one("#a");
        const auto b  = doc->root()->select_one("#b");
        const auto c  = doc->root()->select_one("#c");
        const auto d  = doc->root()->select_one("#d");
        const auto e  = doc->root()->select_one("#e");
        const auto g0 = doc->root()->select_one("#g0");
        const auto g1 = doc->root()->select_one("#g1");
        const auto g3 = doc->root()->select_one("#g3");
        const auto g5 = doc->root()->select_one("#g5");
        ok           &= check(a && b && c && d && e && g0 && g1 && g3 && g5,
                              "the combined-span tables should exist");
        if(a && b && c && d && e)
        {
            const auto bp = b->get_placement();
            const auto cp = c->get_placement();
            const auto ap = a->get_placement();
            const auto dp = d->get_placement();
            ok &= check(cp.x == bp.x && cp.width == bp.width,
                        "a row cell must not be placed in a colspan+rowspan cell's occupied slot");
            ok &= check(dp.x == ap.x && dp.width == ap.width,
                        "a later colspan row must span the same columns after a combined span");
        }
        if(g0 && g1 && g3 && g5)
        {
            ok &= check(g3->get_placement().x == g0->get_placement().x &&
                            g5->get_placement().x == g1->get_placement().x,
                        "a row-group boundary must clip the rowspan on colspan placeholder slots");
        }
    }

    // A percentage column width is a share of the table width for the whole column, including the
    // padding of its cells. Pixel widths still are content widths.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            std::string(page_style) +
                "<style>table{border-spacing:0}td{padding:0}</style>"
                "<table width=600><tr><td id=a1 width='50%'></td>"
                "<td id=b1 width='50%' style='padding-left:20px'></td></tr></table>"
                "<table width=600><tr><td id=a2 width='25%' style='padding:0 10px'></td>"
                "<td id=b2 style='padding:0 10px'></td></tr></table>"
                "<table width=600><tr><td id=a3 width=150 style='padding:0 10px'></td>"
                "<td id=b3 style='padding:0 10px'></td></tr></table>",
            &container);
        doc->render(800);

        const auto width_of = [&doc](const char* selector) {
            const auto el = doc->root()->select_one(selector);
            return el ? el->get_placement().width : -1_px;
        };
        ok &= check(width_of("#a1") == 300_px && width_of("#b1") == 280_px,
                    "50% columns must be equally wide when only one of them has padding");
        ok &= check(width_of("#a2") == 130_px && width_of("#b2") == 430_px,
                    "a 25% column must include the cell padding");
        ok &= check(width_of("#a3") == 150_px && width_of("#b3") == 410_px,
                    "a pixel column width must not include the cell padding");
    }

    // CSS 2.1 10.8: an image-only line in a table cell still includes the block strut, so text
    // cells and image cells (including a failed image with fixed dimensions) have equal heights
    // for both specified and normal line-height (inlines-009/010).
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0}table{border-spacing:0;border:3px solid;margin:0}"
            "td{padding:0;font-size:20px}img{width:60px;height:16px}"
            ".specified{line-height:26px}.normal{line-height:normal}</style>"
            "<table class=specified id=t1><tr><td>abc</td></tr></table>"
            "<table class=specified id=t2><tr><td><img src=ok width=60 height=16></td></tr></table>"
            "<table class=specified id=t3><tr><td><img src=missing alt=abc width=60 height=16></td></tr></table>"
            "<table class=normal id=t4><tr><td>abc</td></tr></table>"
            "<table class=normal id=t5><tr><td><img src=ok width=60 height=16></td></tr></table>"
            "<table class=normal id=t6><tr><td><img src=missing alt=abc width=60 height=16></td></tr></table>",
            &container);
        doc->render(800);

        const auto height_of = [&doc](const char* selector) {
            const auto el = doc->root()->select_one(selector);
            return el ? el->get_placement().height : -1_px;
        };
        const pixel_t specified_text   = height_of("#t1");
        const pixel_t specified_image  = height_of("#t2");
        const pixel_t specified_failed = height_of("#t3");
        const pixel_t normal_text      = height_of("#t4");
        const pixel_t normal_image     = height_of("#t5");
        const pixel_t normal_failed    = height_of("#t6");
        ok &= check(specified_text > 0_px && specified_text == specified_image &&
                        specified_text == specified_failed,
                    "specified line-height must give text and image-only table cells equal heights");
        ok &= check(normal_text > 0_px && normal_text == normal_image && normal_text == normal_failed,
                    "normal line-height must give text and image-only table cells equal heights");
    }

    // CSS Tables 3 §3.9.1: a table root's resolved min-width floors the used table width and is
    // distributed to the columns; this applies to table and inline-table.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}.t{display:table;table-layout:fixed;border-spacing:0}"
            ".it{display:inline-table;table-layout:fixed;border-spacing:0}"
            ".r{display:table-row}.c{display:table-cell;height:96px}</style>"
            "<div style='width:800px'><div class=t id=t1 style='min-width:96px'>"
            "<div class=r><div class=c id=c1></div></div></div></div>"
            "<div style='width:50px'><div class=t id=t2 style='min-width:96px'>"
            "<div class=r><div class=c id=c2></div></div></div></div>"
            "<div class=it id=t3 style='min-width:96px'><div class=r><div class=c id=c3></div></div></div>",
            &container);
        doc->render(800);

        const auto t1 = doc->root()->select_one("#t1");
        const auto c1 = doc->root()->select_one("#c1");
        const auto t2 = doc->root()->select_one("#t2");
        const auto c2 = doc->root()->select_one("#c2");
        const auto t3 = doc->root()->select_one("#t3");
        const auto c3 = doc->root()->select_one("#c3");
        ok           &= check(t1 && c1 && t2 && c2 && t3 && c3, "the min-width tables should exist");
        if(t1 && c1 && t2 && c2 && t3 && c3)
        {
            ok &= check(t1->get_placement().width == 96_px && c1->get_placement().width == 96_px,
                        "table min-width must floor the auto table width and widen its column");
            ok &= check(c1->get_placement().height == 96_px, "the min-width table cell keeps its height");
            ok &= check(t2->get_placement().width == 96_px,
                        "table min-width must win over a narrower containing block");
            ok &= check(t3->get_placement().width == 96_px && c3->get_placement().width == 96_px,
                        "inline-table min-width must floor its width and column");
        }
    }

    // CSS Tables 3 §3.10.1: max-height caps a table's specified height, but cannot shrink it below
    // its intrinsic row content height. Applies to table and inline-table.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}.t{display:table;table-layout:fixed;border-spacing:0}"
            ".it{display:inline-table;table-layout:fixed;border-spacing:0}"
            ".r{display:table-row}.c{display:table-cell}</style>"
            "<div class=t id=t1 style='width:96px;height:288px;max-height:96px'>"
            "<div class=r><div class=c id=c1></div></div></div>"
            "<div class=t id=t2 style='width:96px;max-height:96px'>"
            "<div class=r><div class=c id=c2 style='height:200px'></div></div></div>"
            "<div class=t id=t3 style='width:96px;height:288px;max-height:96px'>"
            "<div class=r><div class=c id=c3 style='height:200px'></div></div></div>"
            "<div class=it id=t4 style='width:96px;height:288px;max-height:96px'>"
            "<div class=r><div class=c id=c4></div></div></div>",
            &container);
        doc->render(800);

        const auto t1 = doc->root()->select_one("#t1");
        const auto c1 = doc->root()->select_one("#c1");
        const auto t2 = doc->root()->select_one("#t2");
        const auto c2 = doc->root()->select_one("#c2");
        const auto t3 = doc->root()->select_one("#t3");
        const auto c3 = doc->root()->select_one("#c3");
        const auto t4 = doc->root()->select_one("#t4");
        const auto c4 = doc->root()->select_one("#c4");
        ok           &= check(t1 && c1 && t2 && c2 && t3 && c3 && t4 && c4, "the max-height tables should exist");
        if(t1 && c1 && t2 && c2 && t3 && c3 && t4 && c4)
        {
            ok &= check(t1->get_placement().height == 96_px && c1->get_placement().height == 96_px,
                        "table max-height must cap the specified table height");
            ok &= check(t2->get_placement().height == 200_px && c2->get_placement().height == 200_px,
                        "max-height must not shrink a table below its cell content");
            ok &= check(t3->get_placement().height == 200_px && c3->get_placement().height == 200_px,
                        "a taller row must win over a smaller max-height");
            ok &= check(t4->get_placement().height == 96_px && c4->get_placement().height == 96_px,
                        "inline-table max-height must cap the specified table height");
        }
    }

    // A definite height on a row group is a minimum for its rows and is distributed like the
    // table height. Row-group max-height is ignored, matching Chrome.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}.t{display:table;table-layout:fixed;border-spacing:0}"
            ".rg{display:table-row-group}.r{display:table-row}.c{display:table-cell}</style>"
            "<div class=t id=t1 style='width:96px'><div class=rg style='height:288px;max-height:96px'>"
            "<div class=r><div class=c id=c1>&nbsp;</div></div></div></div>"
            "<div class=t id=t2 style='width:96px'><div class=rg style='height:288px'>"
            "<div class=r><div class=c id=c2a>&nbsp;</div></div>"
            "<div class=r><div class=c id=c2b>&nbsp;</div></div></div></div>"
            "<div class=t id=t3 style='width:96px'><div class=rg style='height:288px'>"
            "<div class=r><div class=c id=c3a>&nbsp;</div></div>"
            "<div class=r style='height:96px'><div class=c id=c3b>&nbsp;</div></div></div></div>",
            &container);
        doc->render(800);

        const auto t1  = doc->root()->select_one("#t1");
        const auto c1  = doc->root()->select_one("#c1");
        const auto t2  = doc->root()->select_one("#t2");
        const auto c2a = doc->root()->select_one("#c2a");
        const auto c2b = doc->root()->select_one("#c2b");
        const auto t3  = doc->root()->select_one("#t3");
        const auto c3a = doc->root()->select_one("#c3a");
        const auto c3b = doc->root()->select_one("#c3b");
        ok &= check(t1 && c1 && t2 && c2a && c2b && t3 && c3a && c3b, "the row-group height tables should exist");
        if(t1 && c1 && t2 && c2a && c2b && t3 && c3a && c3b)
        {
            ok &= check(t1->get_placement().height == 288_px && c1->get_placement().height == 288_px,
                        "row-group height must size its row and ignore max-height");
            ok &= check(t2->get_placement().height == 288_px && c2a->get_placement().height == 144_px &&
                            c2b->get_placement().height == 144_px,
                        "row-group height must be shared by auto rows");
            ok &= check(t3->get_placement().height == 288_px && c3a->get_placement().height == 192_px &&
                            c3b->get_placement().height == 96_px,
                        "row-group height must preserve an explicit row height");
        }
    }

    // CSS Tables 3: cell max-width caps a specified cell width, min-width wins over max-width, and
    // an explicit wider table still stretches the column.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}.t{display:table;table-layout:fixed;border-spacing:0}"
            ".r{display:table-row}.c{display:table-cell;height:96px}</style>"
            "<div class=t id=t1><div class=r><div class=c id=c1 style='width:288px;max-width:96px'></div></div></div>"
            "<div class=t id=t2><div class=r><div class=c id=c2 "
            "style='width:288px;min-width:150px;max-width:96px'></div></div></div>"
            "<div class=t id=t3 style='width:200px;table-layout:auto'><div class=r>"
            "<div class=c id=c3 style='width:288px;max-width:96px'></div></div></div>",
            &container);
        doc->render(800);

        const auto t1 = doc->root()->select_one("#t1");
        const auto c1 = doc->root()->select_one("#c1");
        const auto t2 = doc->root()->select_one("#t2");
        const auto c2 = doc->root()->select_one("#c2");
        const auto t3 = doc->root()->select_one("#t3");
        const auto c3 = doc->root()->select_one("#c3");
        ok           &= check(t1 && c1 && t2 && c2 && t3 && c3, "the cell max-width tables should exist");
        if(t1 && c1 && t2 && c2 && t3 && c3)
        {
            ok &= check(t1->get_placement().width == 96_px && c1->get_placement().width == 96_px,
                        "cell max-width must cap a specified cell and column width");
            ok &= check(t2->get_placement().width == 150_px && c2->get_placement().width == 150_px,
                        "cell min-width must win over cell max-width");
            ok &= check(t3->get_placement().width == 200_px && c3->get_placement().width == 200_px,
                        "explicit table width may stretch a column beyond cell max-width");
        }
    }

    // CSS Tables 3: min-width on <col>/<colgroup> contributes to the column's min-content width;
    // max-width cannot reduce a column below its specified width.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}.t{display:table;table-layout:fixed;border-spacing:0}"
            ".col{display:table-column}.cg{display:table-column-group}"
            ".r{display:table-row}.c{display:table-cell;height:96px}</style>"
            "<div class=t id=t1><div class=col style='min-width:96px'></div>"
            "<div class=r><div class=c id=c1></div></div></div>"
            "<div class=t id=t2><div class=cg style='min-width:96px'></div>"
            "<div class=r><div class=c id=c2></div></div></div>"
            "<div class=t id=t3><div class=col style='min-width:96px'></div>"
            "<div class=col style='min-width:96px'></div>"
            "<div class=r><div class=c id=c3a></div><div class=c id=c3b></div></div></div>"
            "<div class=t id=t4><div class=col style='width:288px;max-width:96px'></div>"
            "<div class=r><div class=c id=c4></div></div></div>",
            &container);
        doc->render(800);

        const auto t1  = doc->root()->select_one("#t1");
        const auto c1  = doc->root()->select_one("#c1");
        const auto t2  = doc->root()->select_one("#t2");
        const auto c2  = doc->root()->select_one("#c2");
        const auto t3  = doc->root()->select_one("#t3");
        const auto c3a = doc->root()->select_one("#c3a");
        const auto c3b = doc->root()->select_one("#c3b");
        const auto t4  = doc->root()->select_one("#t4");
        const auto c4  = doc->root()->select_one("#c4");
        ok &= check(t1 && c1 && t2 && c2 && t3 && c3a && c3b && t4 && c4,
                    "the column min-width tables should exist");
        if(t1 && c1 && t2 && c2 && t3 && c3a && c3b && t4 && c4)
        {
            ok &= check(t1->get_placement().width == 96_px && c1->get_placement().width == 96_px,
                        "a <col> min-width must floor the column and table width");
            ok &= check(t2->get_placement().width == 96_px && c2->get_placement().width == 96_px,
                        "a childless <colgroup> min-width must floor its column and table width");
            ok &= check(t3->get_placement().width == 192_px && c3a->get_placement().width == 96_px &&
                            c3b->get_placement().width == 96_px,
                        "each <col> min-width must contribute to its own column");
            ok &= check(t4->get_placement().width == 288_px && c4->get_placement().width == 288_px,
                        "column max-width must not shrink a column below its specified width");
        }
    }

    // CSS 2.1 18.4 and 17.5.1: outlines apply to table rows and row groups, drawn around the
    // bounding box of their cells.
    {
        const char* displays[] = {"table-row-group", "table-header-group", "table-footer-group", "table-row"};
        for(const char* display : displays)
        {
            outline_test_container container;
            std::string            html =
                "<!doctype html><style>body{margin:0}.t{display:table;border-spacing:0}"
                ".r{display:table-row}.c{display:table-cell;width:96px;height:96px;padding:0;border:0}</style>"
                "<div class=t>";
            if(std::string(display) == "table-row")
            {
                html += "<div class=r style='outline:10px solid #0000ff'><div class=c></div></div>";
            } else
            {
                html += "<div style='display:" + std::string(display) +
                        ";outline:10px solid #0000ff'><div class=r><div class=c></div></div></div>";
            }
            html += "</div>";

            const auto doc = document::createFromString(html, &container);
            doc->render(800);
            doc->draw(0, 0, 0, nullptr);

            const std::string message =
                std::string("an outline on display:") + display + " must paint its cell-area box";
            ok &= check(container.draws.size() == 1, message);
            if(container.draws.size() == 1)
            {
                const auto& draw = container.draws.front();
                ok &= check(draw.pos.x == -10_px && draw.pos.y == -10_px && draw.pos.width == 116_px &&
                                draw.pos.height == 116_px,
                            message + " (outline draw position)");
                const auto solid_blue = [](const border& b) {
                    return b.style == border_style_solid && b.width == 10_px && b.color == web_color(0, 0, 255);
                };
                ok &= check(solid_blue(draw.borders.left) && solid_blue(draw.borders.right) &&
                                solid_blue(draw.borders.top) && solid_blue(draw.borders.bottom),
                            message + " (outline style)");
            }
        }
    }

    // Spacing and multi-cell geometry: rows and row groups outline the bounding box of their cells,
    // and outlines paint after cell outlines with row outlines below the row-group outline.
    {
        outline_test_container container;
        const auto            doc = document::createFromString(
            "<!doctype html><style>body{margin:0}"
            ".t{display:table;border-spacing:20px}"
            ".rg{display:table-row-group;outline:4px solid #0000ff}"
            ".r{display:table-row;outline:6px solid #ff0000}"
            ".c{display:table-cell;width:50px;height:40px;outline:12px solid #00ff00}</style>"
            "<div class=t><div class=rg><div class=r><div class=c></div><div class=c></div></div>"
            "<div class=r><div class=c></div><div class=c></div></div></div></div>",
            &container);
        doc->render(800);
        doc->draw(0, 0, 0, nullptr);

        ok &= check(container.draws.size() == 7,
                    "cell, row and row-group outlines must all paint with border spacing");
        if(container.draws.size() == 7)
        {
            const auto top_color = [](const border_draw& draw) { return draw.borders.top.color; };
            for(size_t i = 0; i < 4; ++i)
            {
                ok &= check(top_color(container.draws[i]) == web_color(0, 255, 0),
                            "cell outlines must paint before row and row-group outlines");
            }
            ok &= check(top_color(container.draws[4]) == web_color(255, 0, 0) &&
                            top_color(container.draws[5]) == web_color(255, 0, 0) &&
                            top_color(container.draws[6]) == web_color(0, 0, 255),
                        "row outlines must paint before the row-group outline");

            const auto row1  = container.draws[4].pos;
            const auto row2  = container.draws[5].pos;
            const auto group = container.draws[6].pos;
            ok &= check(row1.x == 14_px && row1.y == 14_px && row1.width == 132_px && row1.height == 52_px &&
                            row2.x == 14_px && row2.y == 74_px && row2.width == 132_px && row2.height == 52_px &&
                            group.x == 16_px && group.y == 16_px && group.width == 128_px &&
                            group.height == 108_px,
                        "row and row-group outlines must use the bounding box of their cells");
        }
    }

    // Table columns and column groups do not paint outlines (CSS 2.1 17.6.1; outlined box absent).
    {
        outline_test_container container;
        const auto            doc = document::createFromString(
            "<!doctype html><style>body{margin:0}.t{display:table;border-spacing:0}"
            ".r{display:table-row}.c{display:table-cell;width:50px;height:40px}</style>"
            "<div class=t><div style='display:table-column;outline:10px solid #ff0000'></div>"
            "<div style='display:table-column-group;outline:10px solid #ff0000'></div>"
            "<div class=r><div class=c></div></div></div>",
            &container);
        doc->render(800);
        doc->draw(0, 0, 0, nullptr);
        ok &= check(container.draws.empty(), "table columns and column groups must not paint outlines");
    }

    // Redraw invalidation for a row/row-group outline includes the full part box grown by the
    // outline extent, not just the per-cell paint boxes.
    {
        outline_test_container container;
        const auto            doc = document::createFromString(
            "<!doctype html><style>body{margin:0}.t{display:table;border-spacing:20px}"
            ".rg{display:table-row-group;outline:4px solid #0000ff}"
            ".r{display:table-row;outline:6px solid #ff0000}"
            ".c{display:table-cell;width:50px;height:40px}</style>"
            "<div class=t><div class=rg id=rg><div class=r id=r>"
            "<div class=c></div><div class=c></div></div>"
            "<div class=r><div class=c></div><div class=c></div></div></div></div>",
            &container);
        doc->render(800);
        const auto rg = doc->root()->select_one("#rg");
        const auto r  = doc->root()->select_one("#r");
        ok &= check(rg && r, "the outlined row-group and row should exist");
        if(rg && r)
        {
            const auto rg_item = find_render_item(doc->root_render(), rg);
            const auto r_item  = find_render_item(doc->root_render(), r);
            ok &= check(rg_item && r_item, "the outlined row-group and row render items should exist");
            if(rg_item && r_item)
            {
                const auto covers = [](const std::shared_ptr<render_item>& item, pixel_t x, pixel_t y, pixel_t width,
                                       pixel_t height) {
                    std::vector<position> boxes;
                    item->get_rendering_boxes([&](const position& box) { boxes.push_back(box); });
                    return std::any_of(boxes.begin(), boxes.end(), [&](const position& box) {
                        return box.x == x && box.y == y && box.width == width && box.height == height;
                    });
                };
                ok &= check(covers(rg_item, 16_px, 16_px, 128_px, 108_px),
                            "a row-group outline redraw must cover its cell-area box");
                ok &= check(covers(r_item, 14_px, 14_px, 132_px, 52_px),
                            "a row outline redraw must cover its cell-area box");
            }
        }
    }

    if(ok)
    {
        std::cout << "All table layout tests passed\n";
    }
    return ok ? 0 : 1;
}
