#include "grid_test_container.h"
#include "litehtml/document.h"
#include "litehtml/element.h"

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

    void click_box(const litehtml::document::ptr& doc, const litehtml::element::ptr& el)
    {
        const auto pos    = el->get_placement();
        const auto x      = static_cast<int>(pos.x + pos.width / 2);
        const auto y      = static_cast<int>(pos.y + pos.height / 2);
        const auto redraw = [](const litehtml::position&) {};
        doc->on_lbutton_down(x, y, x, y, redraw);
        doc->on_lbutton_up(x, y, x, y, redraw);
    }
} // namespace

int main()
{
    using namespace litehtml;
    bool                ok = true;
    grid_test_container container;

    // Closed details hide non-summary children; open details show them. Author display rules on a
    // closed child must not expose it.
    {
        const auto doc =
            document::createFromString("<!doctype html><style>html,body{margin:0;padding:0}"
                                       "summary{display:block;height:20px}"
                                       "#closed-content,#open-content{height:40px}"
                                       "#after{height:20px}</style>"
                                       "<details id=closed><summary id=closed-summary>closed</summary>"
                                       "<div id=closed-content style='display:block'>hidden</div></details>"
                                       "<details id=open open><summary id=open-summary>open</summary>"
                                       "<div id=open-content>shown</div></details>"
                                       "<div id=after>after</div>",
                                       &container);
        doc->render(800);

        const auto closed         = doc->root()->select_one("#closed");
        const auto closed_summary = doc->root()->select_one("#closed-summary");
        const auto closed_content = doc->root()->select_one("#closed-content");
        const auto open           = doc->root()->select_one("#open");
        const auto open_content   = doc->root()->select_one("#open-content");
        const auto after          = doc->root()->select_one("#after");

        ok &= check(closed && closed_summary && closed_content && open && open_content && after,
                    "details test elements should exist");
        if(closed && closed_summary && closed_content && open && open_content && after)
        {
            ok &= check(closed_content->css().get_display() == display_none &&
                            closed_content->get_render_item() == nullptr,
                        "a non-summary child of closed details must not be rendered");
            ok &= check(closed_summary->get_render_item() != nullptr && closed_summary->get_placement().height == 20_px,
                        "the summary of closed details must remain rendered");
            ok &= check(closed->get_placement().height == 20_px, "closed details height must contain only its summary");
            ok &= check(open_content->css().get_display() != display_none &&
                            open_content->get_placement().height == 40_px,
                        "children of open details must be rendered");
            ok &= check(open->get_placement().height == 60_px,
                        "open details height must include its summary and children");
            ok &= check(after->get_placement().y == 80_px,
                        "following content must start after the closed and open details boxes");
        }
    }

    // Clicking the summary toggles open and reflows the page; clicking content inside an open
    // details must not toggle it.
    {
        const auto doc = document::createFromString(
            "<!doctype html><style>html,body{margin:0;padding:0}"
            "summary{display:block;height:20px}"
            "#content{height:40px}#after{height:20px}</style>"
            "<details id=d><summary id=s>Menu</summary><div id=content>content</div></details>"
            "<div id=after>after</div>",
            &container);
        doc->render(800);

        const auto d       = doc->root()->select_one("#d");
        const auto s       = doc->root()->select_one("#s");
        const auto content = doc->root()->select_one("#content");
        const auto after   = doc->root()->select_one("#after");

        ok &= check(d && s && content && after, "click details test elements should exist");
        if(d && s && content && after)
        {
            ok &= check(content->css().get_display() == display_none && after->get_placement().y == 20_px,
                        "details should start closed");

            click_box(doc, s);
            ok &= check(d->get_attr("open") != nullptr, "clicking the summary should set the open attribute");
            ok &= check(content->css().get_display() != display_none && content->get_placement().height == 40_px &&
                            after->get_placement().y == 60_px,
                        "opening details should render content and move following content down");

            click_box(doc, content);
            ok &= check(d->get_attr("open") != nullptr,
                        "clicking a non-summary child of open details must not toggle it");

            click_box(doc, s);
            ok &= check(d->get_attr("open") == nullptr, "clicking the summary again should remove the open attribute");
            ok &= check(content->css().get_display() == display_none && after->get_placement().y == 20_px,
                        "closing details should hide content and restore following content");
        }
    }

    // Only the first summary child toggles its parent; nested details are independent.
    {
        const auto doc = document::createFromString(
            "<!doctype html><style>html,body{margin:0;padding:0}"
            "summary{display:block;height:20px}p{height:20px;margin:0}</style>"
            "<details id=outer><summary id=first>first</summary><summary id=second>second</summary>"
            "<div id=body>body<details id=inner><summary id=inner-summary>inner</summary>"
            "<p id=inner-body>inside</p></details></div></details>"
            "<summary id=orphan>orphan</summary>",
            &container);
        doc->render(800);

        const auto outer         = doc->root()->select_one("#outer");
        const auto first         = doc->root()->select_one("#first");
        const auto second        = doc->root()->select_one("#second");
        const auto body          = doc->root()->select_one("#body");
        const auto inner         = doc->root()->select_one("#inner");
        const auto inner_summary = doc->root()->select_one("#inner-summary");
        const auto inner_body    = doc->root()->select_one("#inner-body");
        const auto orphan        = doc->root()->select_one("#orphan");

        ok &= check(outer && first && second && body && inner && inner_summary && inner_body && orphan,
                    "nested details test elements should exist");
        if(outer && first && second && body && inner && inner_summary && inner_body && orphan)
        {
            ok &= check(second->css().get_display() == display_none,
                        "a non-first summary must be hidden while details is closed");
            ok &= check(body->css().get_display() == display_none && inner_body->get_render_item() == nullptr,
                        "closed outer details should hide its content and nested details");

            second->on_click();
            ok &= check(outer->get_attr("open") == nullptr, "clicking a non-first summary must not toggle details");

            click_box(doc, first);
            ok &= check(outer->get_attr("open") != nullptr && body->css().get_display() != display_none,
                        "clicking the first summary should open outer details");
            ok &= check(inner_body->css().get_display() == display_none,
                        "nested details should remain closed when outer details opens");

            click_box(doc, inner_summary);
            ok &= check(inner->get_attr("open") != nullptr && inner_body->css().get_display() != display_none,
                        "clicking a nested summary should open nested details");

            click_box(doc, first);
            ok &= check(outer->get_attr("open") == nullptr && body->css().get_display() == display_none,
                        "clicking the outer summary again should close outer details");

            orphan->on_click();
            ok &= check(outer->get_attr("open") == nullptr, "a summary outside details must not toggle anything");
        }
    }

    // Author [open] selectors apply and are removed when the summary toggles the attribute.
    {
        const auto doc = document::createFromString(
            "<!doctype html><style>html,body{margin:0;padding:0}"
            "summary{display:block;height:20px}#content{height:20px}"
            "details{color:#000000}details[open]{color:#ff0000}"
            "details[open] #content{height:50px}</style>"
            "<details id=d><summary id=s>Menu</summary><div id=content>content</div></details>",
            &container);
        doc->render(800);

        const auto d       = doc->root()->select_one("#d");
        const auto s       = doc->root()->select_one("#s");
        const auto content = doc->root()->select_one("#content");

        ok &= check(d && s && content, "open selector test elements should exist");
        if(d && s && content)
        {
            ok &= check(d->css().get_color() == web_color(0, 0, 0), "details[open] rule should not apply while closed");

            click_box(doc, s);
            ok &= check(d->css().get_color() == web_color(255, 0, 0), "details[open] rule should apply after opening");
            ok &= check(content->css().get_display() != display_none && content->get_placement().height == 50_px,
                        "details[open] descendant rule should apply after opening");

            click_box(doc, s);
            ok &=
                check(d->css().get_color() == web_color(0, 0, 0), "details[open] rule should be removed after closing");
            ok &= check(content->css().get_display() == display_none,
                        "details[open] descendant rule should be removed after closing");
        }
    }

    if(ok)
    {
        std::cout << "All details tests passed\n";
    }
    return ok ? 0 : 1;
}
