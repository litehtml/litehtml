#include "litehtml/document.h"
#include "litehtml/render_item.h"
#include "grid_test_container.h"
#include <iostream>
#include <string>
#include <utility>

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

    class reflow_container : public grid_test_container
    {
      public:
        // Real containers create a new handle for every font description, so style changes that
        // only affect painting (text decoration) still produce a new handle.
        litehtml::uint_ptr create_font(const litehtml::font_description& description, const litehtml::document*,
                                       litehtml::font_metrics*           metrics) override
        {
            grid_test_container::create_font(description, nullptr, metrics);
            return next_font++;
        }

        // Boxes reported through the redraw callback of the last mouse event.
        litehtml::position::vector redraws;

        const std::function<void(const litehtml::position&)> redraw = [this](const litehtml::position& box) {
            redraws.push_back(box);
        };

        void clear_redraws()
        {
            redraws.clear();
        }

      private:
        litehtml::uint_ptr next_font = 1;
    };

    // A line box needs a non-zero descent to show the block strut below an atomic box.
    class line_box_container : public grid_test_container
    {
      public:
        litehtml::uint_ptr create_font(const litehtml::font_description& description, const litehtml::document* doc,
                                       litehtml::font_metrics* metrics) override
        {
            grid_test_container::create_font(description, doc, metrics);
            metrics->descent = description.size / 4;
            metrics->height += metrics->descent;
            return 1;
        }
    };

    // Images report a fixed intrinsic size so aspect-ratio flex sizing can be exercised.
    class image_reflow_container : public reflow_container
    {
      public:
        litehtml::size image_size = {16, 16};

        void get_image_size(litehtml::uint_ptr, litehtml::size& size) override
        {
            size = image_size;
        }
    };

    // Every reported box must stay inside the given rectangle.
    bool redraws_within(const litehtml::position::vector& boxes, const litehtml::position& area)
    {
        for(const auto& box : boxes)
        {
            if(box.right() > area.right() || box.bottom() > area.bottom() || box.x < area.x || box.y < area.y)
            {
                return false;
            }
        }
        return true;
    }
} // namespace

int main()
{
    using namespace litehtml;
    bool ok = true;

    // A layout change that is contained in a block with definite sizes re-lays out only that block.
    {
        reflow_container container;
        const auto       doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}"
            "#wrapper{width:200px;height:100px}#box{width:100px;height:20px;background:#ddd}"
            "#box:hover{padding:10px;background:#333}#after{width:10px;height:10px}#outside{width:20px;height:20px}"
            "</style><div id=wrapper><div id=box></div><div id=after></div></div><div id=outside></div>",
            &container);
        doc->render(800);
        const auto box     = doc->root()->select_one("#box");
        const auto after   = doc->root()->select_one("#after");
        const auto outside = doc->root()->select_one("#outside");
        const auto wrapper = doc->root()->select_one("#wrapper");

        ok &= check(box && after && outside && wrapper && box->get_placement().height == 20_px,
                    "the hovered box should have its initial height");

        const bool hovered = doc->on_mouse_over(10, 10, 10, 10, container.redraw);
        ok &=
            check(hovered && !container.redraws.empty(), "hovering a layout-changing element should request a redraw");
        ok &= check(box->get_placement().y == 10_px, "hovering should apply the new padding");
        ok &= check(after->get_placement().y == 40_px, "the sibling inside the wrapper should move below the box");
        ok &= check(outside->get_placement().y == 100_px, "content outside the wrapper must not move");
        ok &= check(redraws_within(container.redraws, position(0_px, 0_px, 200_px, 100_px)),
                    "a contained layout change should only report boxes inside the definite-size block");

        container.clear_redraws();
        doc->on_mouse_leave(container.redraw);
        ok &= check(box->get_placement().height == 20_px && after->get_placement().y == 20_px,
                    "leaving the hover should restore the previous layout");
        ok &= check(redraws_within(container.redraws, position(0_px, 0_px, 200_px, 100_px)),
                    "leaving the hover should only report boxes inside the definite-size block");
    }

    // A paint only change reports the area but leaves the geometry alone.
    {
        reflow_container container;
        const auto       doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}"
            "#wrapper{width:200px;height:100px}#box{width:100px;height:20px}#box:hover{color:#f00;background:#333}"
            "#after{width:10px;height:10px}</style>"
            "<div id=wrapper><div id=box>text</div><div id=after></div></div>",
            &container);
        doc->render(800);
        const auto box   = doc->root()->select_one("#box");
        const auto after = doc->root()->select_one("#after");

        const bool hovered = doc->on_mouse_over(10, 10, 10, 10, container.redraw);
        ok &= check(hovered && !container.redraws.empty(), "a paint-only hover should request a redraw");
        ok &= check(box->get_placement().height == 20_px && after->get_placement().y == 20_px,
                    "a paint-only hover must not change the layout");
        ok &= check(redraws_within(container.redraws, position(0_px, 0_px, 200_px, 100_px)),
                    "a paint-only hover should only report the changed box");
    }

    // Opacity is paint-only: hovering it refreshes stacking ownership without laying out.
    {
        reflow_container container;
        const auto       doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}"
            "#wrapper{width:200px;height:100px}#box{width:100px;height:20px}#box:hover{opacity:.7}"
            "#after{width:10px;height:10px}</style>"
            "<div id=wrapper><div id=box></div><div id=after></div></div>",
            &container);
        doc->render(800);
        const auto box   = doc->root()->select_one("#box");
        const auto after = doc->root()->select_one("#after");

        const bool hovered  = doc->on_mouse_over(10, 10, 10, 10, container.redraw);
        ok                 &= check(hovered && !container.redraws.empty(), "an opacity hover should request a redraw");
        ok                 &= check(box->get_placement().height == 20_px && after->get_placement().y == 20_px,
                                    "an opacity hover must not change the layout");
        ok                 &= check(box->get_render_item() && box->get_render_item()->is_stacked_member(),
                                    "an opacity hover should refresh stacking membership");
        ok                 &= check(redraws_within(container.redraws, position(0_px, 0_px, 200_px, 100_px)),
                                    "an opacity hover should only report the changed box");
    }

    // An outline paints outside the border box, so a paint-only outline change reports that outer area.
    {
        reflow_container container;
        const auto       doc =
            document::createFromString("<style>body{margin:0;font-size:16px;line-height:20px}"
                                       "#wrapper{width:200px;height:100px}#box{width:100px;height:20px;margin:10px}"
                                       "#box:hover{outline:8px solid #f00}</style>"
                                       "<div id=wrapper><div id=box></div></div>",
                                       &container);
        doc->render(800);
        const auto box  = doc->root()->select_one("#box");
        ok             &= check(box && box->get_placement().width == 100_px && box->get_placement().height == 20_px,
                                "the hovered box should have its initial size");

        const auto covers_outline = [&container]() {
            for(const auto& redraw : container.redraws)
            {
                // The border box is at (10,10); the 8px outline reaches (2,2)-(118,38).
                if(redraw.x <= 2_px && redraw.y <= 2_px && redraw.right() >= 118_px && redraw.bottom() >= 38_px)
                {
                    return true;
                }
            }
            return false;
        };

        const bool hovered = doc->on_mouse_over(20, 20, 20, 20, container.redraw);
        ok &= check(hovered && !container.redraws.empty(), "an outline-only hover should request a redraw");
        ok &= check(box->get_placement().width == 100_px && box->get_placement().height == 20_px,
                    "an outline must not change the layout");
        ok &= check(covers_outline(), "an outline hover must report the area painted outside the border box");
        ok &= check(redraws_within(container.redraws, position(0_px, 0_px, 200_px, 100_px)),
                    "the outline hover area should stay inside the definite-size wrapper");

        container.clear_redraws();
        doc->on_mouse_leave(container.redraw);
        ok &= check(box->get_placement().width == 100_px, "leaving the hover should keep the geometry");
        ok &= check(covers_outline(), "leaving an outline hover must report the previous outline area");
    }

    // A paint-only change never lays the document out again, not even without a definite-size ancestor.
    {
        reflow_container container;
        const auto       doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}#box{width:100px;height:20px}"
            "#box:hover{background:#333}</style><div id=box></div>",
            &container);
        doc->render(800);

        const bool hovered = doc->on_mouse_over(10, 10, 10, 10, container.redraw);
        ok &= check(hovered && !container.redraws.empty(), "a paint-only hover should request a redraw");
        ok &= check(redraws_within(container.redraws, position(0_px, 0_px, 100_px, 20_px)),
                    "a paint-only hover must not lay out the whole document again");
    }

    // A paint-only change inside an inline box must not lay out the document again: the font handle
    // changes for text-decoration, but the layout does not.
    {
        reflow_container container;
        const auto doc = document::createFromString("<style>a{text-decoration:none}a:hover{text-decoration:underline}"
                                                    "p{margin:0;font-size:16px;line-height:20px}</style>"
                                                    "<p>text <a href='#'>link</a> tail</p>",
                                                    &container);
        doc->render(800);
        const auto text = doc->root()->select_one("p");

        const bool hovered = doc->on_mouse_over(48, 10, 48, 10, container.redraw);
        ok &= check(hovered && !container.redraws.empty(), "underlining a hovered link should request a redraw");
        ok &= check(redraws_within(container.redraws, position(0_px, 0_px, 400_px, 40_px)),
                    "a text-decoration hover must not lay out the whole document again");
        ok &=
            check(text && text->get_placement().height == 20_px, "a text-decoration hover must not change the layout");
    }

    // Without a definite-size ancestor the whole document is laid out again.
    {
        reflow_container container;
        const auto       doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}#box{width:100px;height:20px}"
            "#box:hover{padding:10px}#after{width:10px;height:10px}</style>"
            "<div id=box></div><div id=after></div>",
            &container);
        doc->render(800);
        const auto box   = doc->root()->select_one("#box");
        const auto after = doc->root()->select_one("#after");

        const bool hovered  = doc->on_mouse_over(10, 10, 10, 10, container.redraw);
        ok                 &= check(hovered && box->get_placement().y == 10_px,
                                    "a hover without a definite-size ancestor should still apply the new padding");
        ok                 &= check(after->get_placement().y == 40_px,
                                    "the following sibling should move when the document is laid out again");
    }

    // The relative shift of a re-laid-out block is preserved.
    {
        reflow_container container;
        const auto doc = document::createFromString("<style>body{margin:0;font-size:16px;line-height:20px}"
                                                    "#wrapper{position:relative;left:20px;width:200px;height:100px}"
                                                    "#child{width:50px;height:20px}#child:hover{padding:5px}</style>"
                                                    "<div id=wrapper><div id=child></div></div>",
                                                    &container);
        doc->render(800);
        const auto wrapper = doc->root()->select_one("#wrapper");
        const auto child   = doc->root()->select_one("#child");

        doc->on_mouse_over(25, 10, 25, 10, container.redraw);
        ok &= check(wrapper->get_placement().x == 20_px && child->get_placement().x == 25_px,
                    "a relatively positioned re-layout root should keep its shift");
        ok &= check(child->get_placement().y == 5_px, "the hovered padding should be applied");
    }

    // A hover on an ancestor selector changes a descendant.
    {
        reflow_container container;
        const auto       doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}#outer{width:300px;height:100px}"
            "#inner{width:100px;height:20px}#outer:hover #inner{width:150px}</style>"
            "<div id=outer><div id=inner></div></div>",
            &container);
        doc->render(800);
        const auto inner = doc->root()->select_one("#inner");

        doc->on_mouse_over(10, 10, 10, 10, container.redraw);
        ok &= check(inner->get_placement().width == 150_px,
                    "an ancestor hover should apply the new size of the descendant");
    }

    // A box with a definite height but an auto width still contains the change.
    {
        reflow_container container;
        const auto       doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}"
            "#wrapper{height:100px}#box{width:100px;height:20px}#box:hover{padding:10px}</style>"
            "<div id=wrapper><div id=box></div><div id=after>x</div></div>",
            &container);
        doc->render(800);
        const auto after = doc->root()->select_one("#after");

        doc->on_mouse_over(10, 10, 10, 10, container.redraw);
        ok &= check(after && after->get_placement().y == 40_px,
                    "a change inside an auto-width block should be laid out again");
    }

    // Content of an absolutely positioned box is laid out again as well.
    {
        reflow_container container;
        const auto       doc = document::createFromString(
            "<style>body{margin:0}#wrapper{position:relative;width:200px;height:100px}"
            "#box{position:absolute;left:10px;top:10px;width:100px;height:60px;font-size:16px;line-height:20px}"
            "#box:hover{font-size:32px;line-height:40px}</style>"
            "<div id=wrapper><div id=box>text<div id=inner></div></div></div>",
            &container);
        doc->render(800);
        const auto inner = doc->root()->select_one("#inner");

        doc->on_mouse_over(20, 20, 20, 20, container.redraw);
        ok &= check(inner && inner->get_placement().y == 50_px,
                    "a positioned box should lay out its content again after a style change");
    }

    // An auto-height absolutely positioned box whose width is resolved by opposing insets keeps
    // the content height from its final layout, not the height measured against its narrow
    // static-position parent. A bottom-anchored box must also reposition from that final height.
    {
        reflow_container container;
        const auto       doc = document::createFromString(
            "<!doctype html><style>body{margin:0}"
            ".host{position:relative;width:200px;height:120px;margin-bottom:10px}.tab{width:40px}"
            ".spacer{height:30px}"
            ".panel{position:absolute;left:0;right:0;font-size:16px;line-height:20px}"
            ".auto{top:auto;bottom:auto}.bottom{top:auto;bottom:10px}"
            ".top{top:10px;bottom:auto}.fill{top:10px;bottom:10px}.fixed{height:30px}"
            "</style>"
            "<div class=host><div class=tab><div id=auto class='panel auto'>aaa bbb ccc ddd eee</div></div></div>"
            "<div class=host><div class=spacer></div><div class=tab><div id=bottom class='panel bottom'>aaa bbb ccc ddd eee</div></div></div>"
            "<div class=host><div class=tab><div id=top class='panel top'>aaa bbb ccc ddd eee</div></div></div>"
            "<div class=host><div class=tab><div id=fill class='panel fill'>aaa bbb ccc ddd eee</div></div></div>"
            "<div class=host><div class=tab><div id=fixed class='panel fixed'>aaa bbb ccc ddd eee</div></div></div>",
            &container);
        doc->render(800);
        const auto auto_panel   = doc->root()->select_one("#auto");
        const auto bottom_panel = doc->root()->select_one("#bottom");
        const auto top_panel    = doc->root()->select_one("#top");
        const auto fill_panel   = doc->root()->select_one("#fill");
        const auto fixed_panel  = doc->root()->select_one("#fixed");
        ok &= check(auto_panel && bottom_panel && top_panel && fill_panel && fixed_panel,
                    "auto-height positioned test elements missing");
        if(auto_panel && bottom_panel && top_panel && fill_panel && fixed_panel)
        {
            const auto auto_pos   = auto_panel->get_placement();
            const auto bottom_pos = bottom_panel->get_placement();
            const auto top_pos    = top_panel->get_placement();
            const auto fill_pos   = fill_panel->get_placement();
            const auto fixed_pos  = fixed_panel->get_placement();
            ok &= check(auto_pos.y == 0_px && auto_pos.width == 200_px && auto_pos.height == 20_px,
                        "auto-height positioned box must use content height at its resolved width");
            ok &= check(bottom_pos.y == 220_px && bottom_pos.height == 20_px,
                        "bottom-anchored auto-height box must resolve its height and top from the final width");
            ok &= check(top_pos.y == 270_px && top_pos.height == 20_px,
                        "top-anchored auto-height box must resolve its height at the final width");
            ok &= check(fill_pos.y == 400_px && fill_pos.height == 100_px,
                        "auto height with both block insets definite must fill the remaining height");
            ok &= check(fixed_pos.y == 520_px && fixed_pos.height == 30_px,
                        "an explicit height positioned box must keep its specified height");
        }
    }

    // A table flex item is the table wrapper box (CSS 2.1 17.4): the caption is inside the item, so
    // a column flex container's grown main size covers the caption plus the table box.
    {
        reflow_container container;
        const auto       doc = document::createFromString(
            "<style>body{margin:0}.flex{display:flex;flex-direction:column;justify-content:space-around;"
            "width:100px;height:250px}.table{display:table;flex-grow:.5;height:10px;border-spacing:0}"
            ".caption{display:table-caption;height:40px}td{width:20px;height:20px;padding:0}</style>"
            "<div class=flex><table class=table id=table><caption class=caption></caption>"
            "<tbody><tr><td></td></tr></tbody></table></div>",
            &container);
        doc->render(800);
        const auto table   = doc->root()->select_one("#table");
        const auto caption = doc->root()->select_one("caption");
        ok &= check(table && table->get_placement().y == 50_px && table->get_placement().height == 150_px,
                    "a grown table item should be centered and include the caption height");
        ok &= check(caption && caption->get_placement().y == 50_px && caption->get_placement().height == 40_px,
                    "the caption should sit at the top of the table wrapper");
    }

    // A bottom caption is part of the same wrapper box.
    {
        reflow_container container;
        const auto       doc = document::createFromString(
            "<style>body{margin:0}.flex{display:flex;flex-direction:column;justify-content:space-around;"
            "width:100px;height:250px}.table{display:table;flex-grow:.5;height:30px;border-spacing:0}"
            ".caption{display:table-caption;caption-side:bottom;height:40px}"
            "td{width:20px;height:20px;padding:0}</style>"
            "<div class=flex><table class=table id=table><caption class=caption></caption>"
            "<tbody><tr><td></td></tr></tbody></table></div>",
            &container);
        doc->render(800);
        const auto table   = doc->root()->select_one("#table");
        const auto caption = doc->root()->select_one("caption");
        ok &= check(table && table->get_placement().y == 45_px && table->get_placement().height == 160_px,
                    "a bottom caption should be added below the grown table box");
        ok &= check(caption && caption->get_placement().y == 165_px && caption->get_placement().height == 40_px,
                    "the bottom caption should follow the table box");
    }

    // box-sizing decides whether the specified table height includes padding and borders.
    const std::pair<const char*, pixel_t> box_sizing_cases[] = {{"content-box", 130_px}, {"border-box", 125_px}};
    for(const auto& [box_sizing, expected_height] : box_sizing_cases)
    {
        reflow_container container;
        const auto       doc = document::createFromString(
            "<style>body{margin:0}.flex{display:flex;flex-direction:column;width:100px;height:250px}"
            ".table{display:table;flex-grow:.5;height:10px;border-spacing:0;padding:5px;"
            "border:5px solid transparent;box-sizing:" +
                std::string(box_sizing) +
                "}.caption{display:table-caption;height:20px}td{width:20px;height:20px;padding:0}</style>"
                "<div class=flex><table class=table id=table><caption class=caption></caption>"
                "<tbody><tr><td></td></tr></tbody></table></div>",
            &container);
        doc->render(800);
        const auto table   = doc->root()->select_one("#table");
        const auto caption = doc->root()->select_one("caption");
        ok &= check(table && table->get_placement().y == 10_px && table->get_placement().height == expected_height,
                    "a bordered table flex item should keep its box-sizing height");
        ok &= check(caption && caption->get_placement().y == 0_px && caption->get_placement().height == 20_px,
                    "a bordered table should place the caption above the table box");
    }

    // A stretched grid item that is a table uses the wrapper box for the row size as well.
    {
        reflow_container container;
        const auto       doc = document::createFromString(
            "<style>body{margin:0}.grid{display:grid;grid-template-columns:100px;grid-template-rows:100px;"
            "width:100px;height:100px}.table{display:table;border-spacing:0}"
            ".caption{display:table-caption;height:20px}td{width:20px;height:20px;padding:0}</style>"
            "<div class=grid><table class=table id=table><caption class=caption></caption>"
            "<tbody><tr><td></td></tr></tbody></table></div>",
            &container);
        doc->render(800);
        const auto table   = doc->root()->select_one("#table");
        const auto caption = doc->root()->select_one("caption");
        ok &= check(table && table->get_placement().y == 0_px && table->get_placement().height == 100_px,
                    "a stretched grid table item should fill the grid area");
        ok &= check(caption && caption->get_placement().y == 0_px && caption->get_placement().height == 20_px,
                    "the caption of a grid table item should stay inside the area");
    }

    {
        reflow_container container;
        const auto       doc = document::createFromString(
            "<style>body{margin:0}#wrapper{width:100px;height:20px}#wrapper:hover{direction:rtl}"
            "#flex{display:flex;width:100px}.item{flex:none;width:20px;height:10px;padding-inline-start:5px}</style>"
            "<div id=wrapper><div id=flex><div id=first class=item></div><div class=item></div></div></div>",
            &container);
        doc->render(800);
        const auto first  = doc->root()->select_one("#first");
        ok               &= check(first && first->get_placement().x == 5_px,
                                  "the initial LTR flex item uses left inline-start padding");
        doc->on_mouse_over(10, 5, 10, 5, container.redraw);
        ok &= check(first && first->get_render_item() && first->get_placement().x == 75_px &&
                        first->get_render_item()->get_paddings().right == 5_px &&
                        first->get_render_item()->get_paddings().left == 0_px,
                    "an inherited direction change re-lays out flex items and logical properties");
        doc->on_mouse_leave(container.redraw);
        ok &= check(first && first->get_render_item() && first->get_placement().x == 5_px &&
                        first->get_render_item()->get_paddings().left == 5_px,
                    "removing the direction change restores LTR layout");
    }
    {
        reflow_container container;
        const auto       doc = document::createFromString(
            "<style>body{margin:0}#scroll{display:flex;width:100px;height:20px;overflow:auto}"
            "#scroll:hover{direction:rtl}.item{flex:none;width:70px;height:20px}</style>"
            "<div id=scroll><div class=item></div><div class=item></div></div>",
            &container);
        doc->render(800);
        const auto scroll = doc->root()->select_one("#scroll");
        ok &= check(scroll && scroll->h_scroll(1000_px) == 40_px, "LTR scrolling reaches the right overflow");
        doc->on_mouse_over(5, 5, 5, 5, container.redraw);
        ok &= check(scroll && scroll->get_render_item() && scroll->get_render_item()->get_scroll_left() == 0_px &&
                        scroll->h_scroll(-1000_px) == -40_px,
                    "switching to RTL clamps the old scroll position and reaches left overflow");
        doc->on_mouse_leave(container.redraw);
        ok &= check(scroll && scroll->get_render_item() && scroll->get_render_item()->get_scroll_left() == 0_px &&
                        scroll->h_scroll(1000_px) == 40_px,
                    "switching back to LTR clamps the RTL scroll position");
    }

    // A line holding only an atomic inline-level box starts with the block's strut, so it includes
    // the font's descent below the box (CSS 2.1 10.8.1).
    {
        line_box_container container;
        const auto         doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:16px;line-height:20px}</style>"
            "<div id=line><span id=box style='display:inline-block;width:50px;height:50px'></span></div>",
            &container);
        doc->render(800);
        const auto line = doc->root()->select_one("#line");
        const auto box  = doc->root()->select_one("#box");
        ok &= check(line && box && line->get_placement().height == 54_px && box->get_placement().y == 0_px,
                    "an atomic-only line includes the block strut");
    }

    // An inline grid takes the line baseline from the first item of its first row, so items that
    // overflow a zero-height grid stay at the top of the line.
    {
        reflow_container container;
        const auto       doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:16px}</style>"
            "<div><div id=grid style='display:inline-grid;height:0'>"
            "<div style='width:60px;height:100px'></div></div></div>"
            "<div id=after style='height:10px'></div>",
            &container);
        doc->render(800);
        const auto grid  = doc->root()->select_one("#grid");
        const auto after = doc->root()->select_one("#after");
        ok &= check(grid && after && grid->get_placement().y == 0_px && after->get_placement().y == 100_px,
                    "an inline grid uses its first row item's baseline");
    }

    {
        reflow_container container;
        const auto       doc = document::createFromString(
            "<!doctype html><style>body{margin:0}.wrapper{display:inline-block;padding:10px;border:5px solid}"
            ".grid{display:grid;grid-template-rows:50px 50px}.item{height:20px}"
            "</style><div class=wrapper id=wrapper><div class=grid id=grid>"
            "<div class=item></div></div></div>"
            "<div class=wrapper id=scroll-wrapper><div class=grid><div class=item "
            "style='overflow:scroll;margin:10px 0;border:5px solid'></div></div></div>"
            "<div class=wrapper id=clipped style='overflow:hidden'><div class=grid>"
            "<div class=item></div></div></div>",
            &container);
        doc->render(800);
        const auto wrapper        = doc->root()->select_one("#wrapper");
        const auto grid           = doc->root()->select_one("#grid");
        const auto scroll_wrapper = doc->root()->select_one("#scroll-wrapper");
        const auto clipped        = doc->root()->select_one("#clipped");
        ok &= check(wrapper && grid && wrapper->get_render_item()->get_last_baseline() == 35_px &&
                        grid->get_render_item()->get_first_baseline() == 20_px,
                    "an inline-block propagates its nested grid item's baseline");
        ok &= check(scroll_wrapper && scroll_wrapper->get_render_item()->get_last_baseline() == 55_px,
                    "a nested grid synthesizes a scrollable item's baseline from its border edge");
        ok &= check(clipped && clipped->get_render_item()->get_last_baseline() == 130_px,
                    "an inline-block with clipped overflow keeps its bottom margin edge baseline");
    }

    {
        reflow_container container;
        const auto       doc = document::createFromString(
            "<!doctype html><style>body{margin:0}.grid{display:inline-grid;"
            "grid-template-columns:50px 50px;grid-template-rows:50px 50px}"
            "</style><div id=later class=grid><div style='grid-row:2;height:20px'></div></div>"
            "<div id=preferred class=grid><div style='height:20px'></div>"
            "<div style='height:40px;align-self:baseline'></div></div>"
            "<div id=sharing class=grid style='align-items:baseline'>"
            "<div id=small style='height:20px'></div><div id=large style='height:40px'></div></div>"
            "<div id=relative class=grid><div style='height:20px;position:relative;top:15px'></div></div>"
            "<div id=ordered class=grid><div style='grid-area:1/1;height:20px;order:1'></div>"
            "<div style='grid-area:1/1;height:40px;order:0'></div></div>"
            "<div id=last-group class=grid style='align-items:last baseline'>"
            "<div id=last-small style='height:20px'></div><div id=last-large style='height:40px'></div></div>"
            "<div id=empty class=grid style='margin:5px 0'></div>"
            "<div id=auto style='display:grid;grid-template-columns:50px 50px;align-items:baseline'>"
            "<div style='font:10px/10px serif;padding-bottom:20px'>X</div><div style='height:40px'></div></div>"
            "<div id=cyclic style='display:grid;height:100px;grid-template-columns:50px 50px;align-items:baseline'>"
            "<div id=percentage style='height:20%'></div><div style='height:50px'></div></div>",
            &container);
        doc->render(800);
        const auto later      = doc->root()->select_one("#later");
        const auto preferred  = doc->root()->select_one("#preferred");
        const auto sharing    = doc->root()->select_one("#sharing");
        const auto small      = doc->root()->select_one("#small");
        const auto large      = doc->root()->select_one("#large");
        const auto relative   = doc->root()->select_one("#relative");
        const auto ordered    = doc->root()->select_one("#ordered");
        const auto last_group = doc->root()->select_one("#last-group");
        const auto last_small = doc->root()->select_one("#last-small");
        const auto last_large = doc->root()->select_one("#last-large");
        const auto empty = doc->root()->select_one("#empty");
        const auto auto_row   = doc->root()->select_one("#auto");
        const auto cyclic     = doc->root()->select_one("#cyclic");
        const auto percentage = doc->root()->select_one("#percentage");
        ok                   &= check(later && later->get_render_item()->get_last_baseline() == 70_px,
                                      "a grid baseline comes from its first occupied row");
        ok                   &= check(preferred && preferred->get_render_item()->get_last_baseline() == 40_px,
                                      "a first-baseline aligned item supplies the grid baseline");
        ok &= check(sharing && small && large && small->get_placement().y - sharing->get_placement().y == 20_px &&
                        large->get_placement().y - sharing->get_placement().y == 0_px,
                    "grid items in a first-baseline sharing group align their baselines");
        ok &= check(relative && relative->get_render_item()->get_last_baseline() == 20_px,
                    "relative positioning does not move the grid container baseline");
        ok &= check(ordered && ordered->get_render_item()->get_last_baseline() == 40_px,
                    "overlapping grid baseline candidates use order-modified document order");
        ok &= check(last_group && last_small && last_large &&
                        last_small->get_placement().y - last_group->get_placement().y == 30_px &&
                        last_large->get_placement().y - last_group->get_placement().y == 10_px,
                    "last-baseline aligned items fall back to the row end and share a baseline");
        ok &= check(empty && empty->get_render_item()->get_last_baseline() == 110_px,
                    "an empty inline grid falls back to its bottom margin edge");
        ok &= check(auto_row && auto_row->get_placement().height == 60_px,
                    "an intrinsic row accommodates the full baseline sharing group");
        ok &= check(cyclic && percentage && percentage->get_placement().y == cyclic->get_placement().y,
                    "a cyclic percentage height falls back from baseline alignment to start");
    }

    {
        reflow_container container;
        const auto doc = document::createFromString(
            "<!doctype html><style>body{margin:0}.grid{display:grid;grid-template-columns:30px 100px;"
            "align-items:last baseline}.outer{height:20px}.flex{display:flex;border:5px solid;padding:10px}"
            ".flex>div:first-child{width:20px;height:10px}.flex>div:last-child{width:20px;height:30px}"
            "</style><div class=grid id=row><div class=outer id=row-item></div>"
            "<div class=flex><div></div><div></div></div></div>"
            "<div class=grid id=column><div class=outer id=column-item></div>"
            "<div class=flex style='flex-direction:column'><div></div><div></div></div></div>"
            "<div class=grid id=reverse><div class=outer id=reverse-item></div>"
            "<div class=flex style='flex-direction:row-reverse'><div></div><div></div></div></div>"
            "<div class=grid id=nested><div class=outer id=nested-item></div>"
            "<div style='display:grid;grid-template-rows:30px 50px'>"
            "<div style='height:20px'></div><div style='height:40px'></div></div></div>"
            "<div class=grid id=flex-nested><div class=outer id=flex-nested-item></div><div class=flex>"
            "<div style='display:grid;grid-template-rows:30px 50px;height:auto'>"
            "<div style='height:20px'></div><div style='height:40px'></div></div></div></div>",
            &container);
        doc->render(800);
        const auto row = doc->root()->select_one("#row");
        const auto row_item = doc->root()->select_one("#row-item");
        const auto column = doc->root()->select_one("#column");
        const auto column_item = doc->root()->select_one("#column-item");
        const auto reverse = doc->root()->select_one("#reverse");
        const auto reverse_item = doc->root()->select_one("#reverse-item");
        const auto nested = doc->root()->select_one("#nested");
        const auto nested_item = doc->root()->select_one("#nested-item");
        const auto flex_nested = doc->root()->select_one("#flex-nested");
        const auto flex_nested_item = doc->root()->select_one("#flex-nested-item");
        ok &= check(row && row_item && row_item->get_placement().y - row->get_placement().y == 25_px,
                    "a grid uses a flex row's last item for last-baseline alignment");
        ok &= check(column && column_item && column_item->get_placement().y - column->get_placement().y == 35_px,
                    "a grid uses a flex column's last item and position for last-baseline alignment");
        ok &= check(reverse && reverse_item && reverse_item->get_placement().y - reverse->get_placement().y == 5_px,
                    "a grid uses the visual last item of a reversed flex row");
        ok &= check(nested && nested_item && nested_item->get_placement().y - nested->get_placement().y == 50_px,
                    "a nested grid contributes its last-row baseline to last-baseline alignment");
        ok &= check(flex_nested && flex_nested_item &&
                        flex_nested_item->get_placement().y - flex_nested->get_placement().y == 65_px,
                    "a flex item propagates its nested grid's last baseline");
    }

    // CSS Flexbox 4.5: a replaced item's automatic minimum size follows its aspect ratio and
    // the definite cross-axis constraints even when width is specified.
    {
        image_reflow_container container;
        container.image_size  = {20, 40};
        const auto doc        = document::createFromString(
            "<!doctype html><style>body{margin:0}.box{display:flex;width:1px}"
            ".box img{border:2px solid #000}</style>"
            "<div class=box><img id=height src=x style='width:100px;height:60px'></div>"
            "<div class=box><img id=min-height src=x style='width:100px;min-height:60px'></div>"
            "<div class=box><img id=max-height src=x style='width:100px;height:120px;max-height:60px'></div>"
            "<div class=box><img id=natural src=x></div>"
            "<div class=box><img id=capped src=x style='width:10px;height:60px'></div>",
            &container);
        doc->render(800);
        const auto height     = doc->root()->select_one("#height");
        const auto min_height = doc->root()->select_one("#min-height");
        const auto max_height = doc->root()->select_one("#max-height");
        const auto natural    = doc->root()->select_one("#natural");
        const auto capped     = doc->root()->select_one("#capped");
        ok &= check(height && height->get_placement().width == 30_px && height->get_placement().height == 60_px,
                    "a definite height transfers through the aspect ratio to the automatic minimum width");
        ok &= check(min_height && min_height->get_placement().width == 30_px &&
                        min_height->get_placement().height == 60_px,
                    "a min-height transfers through the aspect ratio to the automatic minimum width");
        ok &= check(max_height && max_height->get_placement().width == 30_px &&
                        max_height->get_placement().height == 60_px,
                    "a max-height clamping a definite height transfers to the automatic minimum width");
        ok &= check(natural && natural->get_placement().width == 20_px && natural->get_placement().height == 40_px,
                    "an unconstrained image keeps its intrinsic size");
        ok &= check(capped && capped->get_placement().width == 10_px && capped->get_placement().height == 60_px,
                    "the specified width caps the automatic minimum size");
    }

    // CSS aspect-ratio on replaced elements: explicit ratios override the natural image ratio,
    // `auto` falls back to the natural ratio when the image has one, and box-sizing/constraints
    // are respected.
    {
        const auto image_placement = [](litehtml::size image_size, const std::string& style) {
            image_reflow_container container;
            container.image_size = image_size;
            const std::string html =
                "<!doctype html><style>body{margin:0}</style><img id=i src=x style='" + style + "'>";
            const auto doc = document::createFromString(html.c_str(), &container);
            doc->render(800);
            const auto el = doc->root()->select_one("#i");
            return el ? el->get_placement() : position();
        };

        const auto ratio_a = image_placement({60, 30}, "display:block;width:160px;height:auto;aspect-ratio:16/9");
        const auto ratio_b = image_placement({40, 40}, "display:block;width:160px;height:auto;aspect-ratio:16/9");
        ok &= check(ratio_a.width == 160_px && ratio_a.height == 90_px && ratio_b.width == 160_px &&
                        ratio_b.height == 90_px,
                    "an explicit aspect-ratio overrides differing natural image ratios");
        ok &= check(image_placement({40, 30}, "display:block;width:100px;height:auto;aspect-ratio:2").height == 50_px,
                    "an explicit aspect-ratio sets an auto height from the used width");
        ok &= check(image_placement({40, 30}, "display:block;height:30px;width:auto;aspect-ratio:2").width == 60_px,
                    "an explicit aspect-ratio sets an auto width from a definite height");
        ok &= check(image_placement({40, 30}, "display:block;width:100px;height:auto;aspect-ratio:auto 2").height ==
                        75_px,
                    "auto with a fallback ratio prefers the natural image ratio");
        ok &= check(image_placement({40, 30}, "display:block;width:100px;height:auto;aspect-ratio:2 auto").height ==
                        75_px,
                    "the auto and ratio components are accepted in either order");
        ok &= check(image_placement({0, 0}, "display:block;width:100px;height:auto;aspect-ratio:auto 2").height ==
                        50_px,
                    "auto with a fallback ratio uses the fallback before the image is decoded");

        const auto both_auto_max = image_placement({60, 30}, "display:block;aspect-ratio:4;max-height:10px");
        ok &= check(both_auto_max.width == 40_px && both_auto_max.height == 10_px,
                    "constraints transfer through aspect-ratio when both axes are auto");

        const auto border_box =
            image_placement({40, 30}, "display:block;box-sizing:border-box;width:100px;height:auto;"
                                      "padding:10px;border:5px solid;aspect-ratio:2");
        ok &= check(border_box.width == 70_px && border_box.height == 20_px,
                    "aspect-ratio applies to the border box when box-sizing is border-box");
        const auto content_box =
            image_placement({40, 30}, "display:block;box-sizing:content-box;width:100px;height:auto;"
                                      "padding:10px;border:5px solid;aspect-ratio:2");
        ok &= check(content_box.width == 100_px && content_box.height == 50_px,
                    "aspect-ratio applies to the content box when box-sizing is content-box");

        ok &= check(image_placement({40, 30}, "display:block;width:100px;height:auto;aspect-ratio:2;min-height:80px")
                            .height == 80_px,
                    "min-height can clamp an aspect-ratio derived height");
        ok &= check(image_placement({40, 30}, "display:block;height:40px;width:auto;aspect-ratio:2;max-width:60px")
                            .width == 60_px,
                    "max-width can clamp an aspect-ratio derived width");

        ok &= check(image_placement({40, 30}, "display:block;width:100px;height:auto;aspect-ratio:initial").height ==
                        75_px,
                    "initial resets aspect-ratio to auto");
        ok &= check(image_placement({40, 30}, "display:block;width:100px;height:auto;aspect-ratio:unset").height ==
                        75_px,
                    "unset resets aspect-ratio to auto");
        ok &= check(image_placement({40, 30}, "display:block;width:100px;height:auto;aspect-ratio:-1").height ==
                        75_px,
                    "an invalid aspect-ratio is ignored");
        ok &= check(image_placement({40, 30}, "display:block;width:100px;height:auto;aspect-ratio:1/0").height ==
                        75_px,
                    "a degenerate aspect-ratio falls back to the natural ratio");
    }

    // CSS aspect-ratio on non-replaced block boxes: transfer the preferred ratio between
    // the used width and height while respecting box-sizing, constraints and overflow.
    {
        const auto block_placement = [](const std::string& style, const std::string& wrapper_style = "width:400px") {
            grid_test_container container;
            const std::string html = "<!doctype html><style>body{margin:0}</style><div id=w style='" + wrapper_style +
                                     "'><div id=i style='" + style + "'></div></div>";
            const auto doc = document::createFromString(html.c_str(), &container);
            doc->render(800);
            const auto el = doc->root()->select_one("#i");
            return el ? el->get_placement() : position();
        };

        const auto width_height = block_placement("display:block;width:200px;height:auto;aspect-ratio:2");
        ok &= check(width_height.width == 200_px && width_height.height == 100_px,
                    "a block aspect-ratio sets an auto height from the used width");
        const auto border_box = block_placement(
            "display:block;box-sizing:border-box;width:200px;height:auto;padding:10px;border:5px solid;"
            "aspect-ratio:2");
        ok &= check(border_box.width == 170_px && border_box.height == 70_px,
                    "a block aspect-ratio applies to the border box when box-sizing is border-box");
        const auto content_box = block_placement(
            "display:block;box-sizing:content-box;width:200px;height:auto;padding:10px;border:5px solid;"
            "aspect-ratio:2");
        ok &= check(content_box.width == 200_px && content_box.height == 100_px,
                    "a block aspect-ratio applies to the content box when box-sizing is content-box");
        const auto height_definite = block_placement("display:block;width:auto;height:100px;aspect-ratio:2");
        ok &= check(height_definite.width == 200_px && height_definite.height == 100_px,
                    "a block aspect-ratio sets an auto width from a definite height");
        const auto both_definite =
            block_placement("display:block;width:200px;height:100px;aspect-ratio:3");
        ok &= check(both_definite.width == 200_px && both_definite.height == 100_px,
                    "a block with definite width and height ignores its aspect-ratio");
        const auto min_height = block_placement(
            "display:block;width:200px;height:auto;aspect-ratio:2;min-height:150px");
        ok &= check(min_height.width == 200_px && min_height.height == 150_px,
                    "min-height clamps an aspect-ratio derived block height");
        const auto max_height = block_placement(
            "display:block;width:200px;height:auto;aspect-ratio:2;max-height:80px");
        ok &= check(max_height.width == 200_px && max_height.height == 80_px,
                    "max-height clamps an aspect-ratio derived block height");
        const auto max_width = block_placement(
            "display:block;width:auto;height:100px;aspect-ratio:2;max-width:120px");
        ok &= check(max_width.width == 120_px && max_width.height == 100_px,
                    "max-width clamps an aspect-ratio derived block width");
        const auto inline_block = block_placement("display:inline-block;width:200px;height:auto;aspect-ratio:2");
        ok &= check(inline_block.width == 200_px && inline_block.height == 100_px,
                    "an inline-block aspect-ratio sets an auto height from the used width");
        const auto floated = block_placement("float:left;width:200px;height:auto;aspect-ratio:2");
        ok &= check(floated.width == 200_px && floated.height == 100_px,
                    "a float aspect-ratio sets an auto height from the used width");
        const auto stretch_block = block_placement("display:block;width:auto;height:auto;aspect-ratio:2", "width:300px");
        ok &= check(stretch_block.width == 300_px && stretch_block.height == 150_px,
                    "an auto-width block uses its stretched width to derive its aspect-ratio height");
        const auto unresolved_height = block_placement("display:block;width:100%;height:100%;aspect-ratio:2");
        ok &= check(unresolved_height.width == 400_px && unresolved_height.height == 200_px,
                    "an unresolved percentage height behaves as auto for aspect-ratio");
        const auto ratio_auto = block_placement("display:block;width:200px;height:auto;aspect-ratio:auto 2");
        ok &= check(ratio_auto.width == 200_px && ratio_auto.height == 100_px,
                    "aspect-ratio:auto <ratio> uses the fallback ratio on non-replaced blocks");
        const auto ratio_auto_last = block_placement("display:block;width:200px;height:auto;aspect-ratio:2 auto");
        ok &= check(ratio_auto_last.width == 200_px && ratio_auto_last.height == 100_px,
                    "aspect-ratio:<ratio> auto is accepted on non-replaced blocks");
        const auto auto_no_ratio = block_placement("display:block;width:200px;height:auto;aspect-ratio:auto");
        ok &= check(auto_no_ratio.width == 200_px && auto_no_ratio.height == 0_px,
                    "aspect-ratio:auto without a ratio leaves an empty block at its content height");
        const auto invalid_ratio = block_placement("display:block;width:200px;height:auto;aspect-ratio:-1");
        ok &= check(invalid_ratio.width == 200_px && invalid_ratio.height == 0_px,
                    "an invalid aspect-ratio is ignored on non-replaced blocks");
        const auto degenerate_ratio = block_placement("display:block;width:200px;height:auto;aspect-ratio:1/0");
        ok &= check(degenerate_ratio.width == 200_px && degenerate_ratio.height == 0_px,
                    "a degenerate aspect-ratio is ignored on non-replaced blocks");
    }

    // A ratio-derived height is definite for percentage-height children; overflow:visible keeps
    // the content height as the automatic minimum, while overflow:hidden keeps the ratio height.
    {
        const auto ratio_with_child = [](const std::string& style, const std::string& child_style) {
            grid_test_container container;
            const std::string html = "<!doctype html><style>body{margin:0}</style>"
                                     "<div id=i style='" + style + "'><div id=c style='" + child_style + "'></div></div>";
            const auto doc = document::createFromString(html.c_str(), &container);
            doc->render(800);
            const auto el = doc->root()->select_one("#i");
            return el ? el->get_placement() : position();
        };

        const auto visible = ratio_with_child(
            "display:block;width:200px;height:auto;aspect-ratio:2", "height:150px");
        ok &= check(visible.height == 150_px,
                    "an overflow:visible aspect-ratio block grows to taller in-flow content");
        const auto hidden = ratio_with_child(
            "display:block;width:200px;height:auto;aspect-ratio:2;overflow:hidden", "height:150px");
        ok &= check(hidden.height == 100_px,
                    "an overflow:hidden aspect-ratio block keeps its ratio-derived height");
        const auto pct_child = ratio_with_child(
            "display:block;width:200px;height:auto;aspect-ratio:2", "height:50%");
        ok &= check(pct_child.height == 100_px,
                    "an aspect-ratio block keeps its ratio-derived height for a smaller percentage child");
        const auto explicit_min = ratio_with_child(
            "display:block;width:200px;height:auto;aspect-ratio:2;min-height:50px", "height:150px");
        ok &= check(explicit_min.height == 100_px,
                    "an explicit min-height prevents the automatic content minimum from growing an aspect-ratio block");
    }

    // Grid aspect-ratio boxes use their content row height as the automatic minimum before
    // align-content is resolved.
    {
        const auto grid_with_item = [](const std::string& grid_style, const std::string& item_style) {
            grid_test_container container;
            const std::string html = "<!doctype html><style>body{margin:0}</style>"
                                     "<div id=g style='" + grid_style + "'><div id=c style='" + item_style +
                                     "'></div></div>";
            const auto doc  = document::createFromString(html.c_str(), &container);
            doc->render(800);
            const auto grid = doc->root()->select_one("#g");
            const auto item = doc->root()->select_one("#c");
            return std::make_pair(grid ? grid->get_placement() : position(),
                                  item ? item->get_placement() : position());
        };

        const auto tall = grid_with_item(
            "display:grid;width:100px;height:auto;aspect-ratio:2;max-width:50px;align-content:center",
            "width:100px;height:100px");
        ok &= check(tall.first.width == 50_px && tall.first.height == 100_px && tall.second.x == tall.first.x &&
                        tall.second.y == tall.first.y,
                    "an overflow-visible grid aspect-ratio container grows to its tall row without shifting it");

        const auto short_item = grid_with_item(
            "display:grid;width:100px;height:auto;aspect-ratio:2;max-width:50px;align-content:center",
            "width:100px;height:20px");
        ok &= check(short_item.first.width == 50_px && short_item.first.height == 25_px &&
                        short_item.second.y == short_item.first.y + 2.5_px,
                    "a short grid row is centered inside the ratio-derived height");

        const auto hidden = grid_with_item(
            "display:grid;width:100px;height:auto;aspect-ratio:2;max-width:50px;overflow:hidden;align-content:center",
            "width:100px;height:100px");
        ok &= check(hidden.first.width == 50_px && hidden.first.height == 25_px &&
                        hidden.second.y == hidden.first.y - 37.5_px,
                    "an overflow:hidden grid aspect-ratio container keeps the ratio-derived height");

        const auto explicit_min = grid_with_item(
            "display:grid;width:100px;height:auto;aspect-ratio:2;max-width:50px;min-height:50px;align-content:center",
            "width:100px;height:100px");
        ok &= check(explicit_min.first.width == 50_px && explicit_min.first.height == 50_px &&
                        explicit_min.second.y == explicit_min.first.y - 25_px,
                    "an explicit min-height prevents grid aspect-ratio content growth");
    }

    {
        image_reflow_container container;
        container.image_size = {40, 30};
        const auto doc = document::createFromString(
            "<!doctype html><style>body{margin:0}</style>"
            "<div style='aspect-ratio:2'><img id=i src=x style='display:block;width:100px;height:auto;"
            "aspect-ratio:inherit'></div>",
            &container);
        doc->render(800);
        const auto img = doc->root()->select_one("#i");
        ok &= check(img && img->get_placement().height == 50_px,
                    "aspect-ratio:inherit uses the parent's computed ratio");
    }

    {
        image_reflow_container container;
        container.image_size = {40, 30};
        const auto doc = document::createFromString(
            "<!doctype html><style>body{margin:0}"
            "#i{display:block;width:100px;height:auto;aspect-ratio:2}"
            "#i:hover{aspect-ratio:4}</style><img id=i src=x>",
            &container);
        doc->render(800);
        const auto img = doc->root()->select_one("#i");
        ok &= check(img && img->get_placement().height == 50_px,
                    "the initial aspect-ratio determines the auto height");
        doc->on_mouse_over(10_px, 10_px, 10_px, 10_px, container.redraw);
        ok &= check(img && img->get_placement().height == 25_px,
                    "an aspect-ratio-only style change invalidates layout");
    }

    // A specified border-box width includes padding, but floated and inline-block descendants resolve
    // percentages against the content box.
    {
        reflow_container container;
        const auto       doc = document::createFromString(
            "<!doctype html><style>body{margin:0}"
            ".outer{width:400px;padding:20px;box-sizing:border-box;overflow:hidden}"
            ".float{float:left}.inline{display:inline-block;width:100%}</style>"
            "<div class=outer><div id=float-full class=float style='width:100%;height:20px'></div></div>"
            "<div class=outer><div id=float-half class=float style='width:50%;height:20px'></div></div>"
            "<div class=outer><div id=float-pad class=float "
            "style='width:100%;padding:10%;box-sizing:border-box'>x</div></div>"
            "<div class=outer><span id=inline-full class=inline></span></div>",
            &container);
        doc->render(800);
        const auto float_full  = doc->root()->select_one("#float-full");
        const auto float_half  = doc->root()->select_one("#float-half");
        const auto float_pad   = doc->root()->select_one("#float-pad");
        const auto inline_full = doc->root()->select_one("#inline-full");
        ok &= check(float_full && float_full->get_placement().x == 20_px &&
                        float_full->get_placement().width == 360_px,
                    "a floated width:100% child of a padded border-box resolves against its content box");
        ok &= check(float_half && float_half->get_placement().width == 180_px,
                    "a floated percentage width of a padded border-box resolves against its content box");
        ok &= check(float_pad && float_pad->get_placement().width == 288_px && float_pad->get_render_item() &&
                        float_pad->get_render_item()->get_paddings().left == 36_px &&
                        float_pad->get_render_item()->get_paddings().right == 36_px,
                    "percentage padding on a float resolves against the border-box parent content width");
        ok &= check(inline_full && inline_full->get_placement().x == 20_px &&
                        inline_full->get_placement().width == 360_px,
                    "an inline-block width:100% child of a padded border-box resolves against its content box");
    }

    // CSS-wide unset/initial reset earlier flex-basis values; the CNET author card relies on
    // flex-basis: unset overriding the 220px basis from the wider media-query layout.
    {
        reflow_container container;
        const auto       doc = document::createFromString(
            "<!doctype html><style>body{margin:0}"
            ".wrap{display:flex;flex-direction:row;flex-wrap:wrap;gap:12px;width:640px}"
            ".card{display:flex;flex-direction:row;align-items:center;width:100%;flex-shrink:0;"
            "flex-basis:auto;gap:12px}"
            "@media(min-width: 640px){.card{width:180px;flex-basis:220px}}"
            ".card:has(.bio){width:unset;flex-basis:unset}"
            "@media(min-width: 640px){.card:has(.bio){width:100%;flex-basis:unset}}"
            "@media(min-width: 640px){.card:not(:has(.bio,.names)){width:auto;max-width:220px;flex:0 1 auto}}"
            ".header{width:120px;height:48px;flex-shrink:0}.wide{width:260px}"
            ".bio{flex:1;height:60px;padding-left:12px}"
            ".row{display:flex;width:400px}"
            ".ib{width:100%;flex-basis:220px;flex-basis:initial;flex-shrink:0;height:10px}"
            "</style>"
            "<div class=\"wrap\">"
            "<div class=\"card\" id=\"card\"><div class=\"header\"></div><div class=\"bio\" id=\"bio\"></div></div>"
            "<div class=\"card\" id=\"control\"><div class=\"header wide\"></div></div>"
            "</div>"
            "<div class=\"row\"><div class=\"ib\" id=\"initial-item\"></div></div>",
            &container);
        doc->render(800);
        const auto card         = doc->root()->select_one("#card");
        const auto bio          = doc->root()->select_one("#bio");
        const auto control      = doc->root()->select_one("#control");
        const auto initial_item = doc->root()->select_one("#initial-item");
        ok &= check(card && bio && control && initial_item,
                    "flex-basis unset/initial test elements should exist");
        if(card && bio && control && initial_item)
        {
            ok &= check(card->get_placement().width == 640_px,
                        "flex-basis: unset should reset the earlier 220px basis so width: 100% wins");
            ok &= check(bio->get_placement().width == 496_px,
                        "the bio flex item should fill the remaining card width");
            ok &= check(control->get_placement().width == 220_px,
                        "a card without a bio should keep the 220px max-width");
            ok &= check(initial_item->get_placement().width == 400_px,
                        "flex-basis: initial should reset the earlier 220px basis to auto");
        }
    }

    return ok ? 0 : 1;
}
