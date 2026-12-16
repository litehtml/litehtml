#include "litehtml/document.h"
#include "litehtml/render_item.h"
#include "grid_test_container.h"
#include <iostream>
#include <string>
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

    struct tooltip_call
    {
        bool              shown = false;
        std::string       text;
        litehtml::position box;
    };

    class tooltip_container : public grid_test_container
    {
      public:
        std::vector<tooltip_call> calls;
        const std::function<void(const litehtml::position&)> redraw = [](const litehtml::position&) {};

        void show_tooltip(const litehtml::element::ptr& /*el*/, const litehtml::position& pos,
                          const std::string& text) override
        {
            calls.push_back({true, text, pos});
        }
        void close_tooltip(const litehtml::element::ptr& /*el*/, const litehtml::position& pos,
                           const std::string& text) override
        {
            calls.push_back({false, text, pos});
        }
        void clear()
        {
            calls.clear();
        }
    };

    void hover(const litehtml::document::ptr& doc, tooltip_container& container, int x, int y)
    {
        doc->on_mouse_over(x, y, x, y, container.redraw);
    }
} // namespace

int main()
{
    using namespace litehtml;
    bool ok = true;

    // A single show_tooltip call per hovered title, closed when the pointer leaves the element.
    {
        tooltip_container container;
        const auto        doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}</style>"
            "<div id=a title='alpha' style='width:100px;height:20px'>a</div>"
            "<div id=plain style='width:100px;height:20px'>p</div>"
            "<div id=b title='beta' style='width:100px;height:20px'>b</div>",
            &container);
        doc->render(800);

        const auto a     = doc->root()->select_one("#a");
        const auto plain = doc->root()->select_one("#plain");
        const auto b     = doc->root()->select_one("#b");
        ok &= check(a && plain && b, "all test elements should exist");

        hover(doc, container, 10, 10);
        ok &= check(container.calls.size() == 1, "hovering a titled element shows one tooltip");
        if(!container.calls.empty())
        {
            ok &= check(container.calls[0].shown && container.calls[0].text == "alpha",
                        "the tooltip text is the title attribute value");
            ok &= check(container.calls[0].box == a->get_placement(),
                        "the tooltip box is the titled element's border box");
        }

        container.clear();
        hover(doc, container, 20, 10);
        ok &= check(container.calls.empty(), "moving within the same titled element does not notify again");

        container.clear();
        hover(doc, container, 10, 50);
        ok &= check(container.calls.size() == 2 && !container.calls[0].shown && container.calls[0].text == "alpha" &&
                        container.calls[1].shown && container.calls[1].text == "beta",
                    "moving between two titled elements closes the old tooltip and shows the new one");

        container.clear();
        hover(doc, container, 10, 30);
        ok &= check(container.calls.size() == 1 && !container.calls[0].shown && container.calls[0].text == "beta",
                    "moving to an untitled element closes the tooltip");
    }

    // The title attribute is inherited from the nearest ancestor; title="" suppresses it.
    {
        tooltip_container container;
        const auto        doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}</style>"
            "<div id=parent title='outer' style='width:200px;height:40px'>"
            "<span id=child style='display:inline-block;width:50px;height:20px'>x</span>"
            "<span id=suppressed title='' style='display:inline-block;width:50px;height:20px'>y</span>"
            "</div>",
            &container);
        doc->render(800);

        const auto parent = doc->root()->select_one("#parent");
        ok &= check(parent != nullptr, "the parent element should exist");

        hover(doc, container, 10, 10);
        ok &= check(container.calls.size() == 1 && container.calls[0].shown && container.calls[0].text == "outer",
                    "a child without title inherits the ancestor's title");
        if(!container.calls.empty())
        {
            ok &= check(container.calls[0].box == parent->get_placement(),
                        "the inherited tooltip box is the titled ancestor's box");
        }

        container.clear();
        hover(doc, container, 70, 10);
        ok &= check(container.calls.size() == 1 && !container.calls[0].shown,
                    "title='' on the element suppresses the inherited title");

        container.clear();
        hover(doc, container, 20, 30);
        ok &= check(container.calls.size() == 1 && container.calls[0].shown && container.calls[0].text == "outer",
                    "moving back to the titled area shows the ancestor title again");
    }

    // on_mouse_leave and a button press close the tooltip; LF characters are passed through.
    {
        tooltip_container container;
        const auto        doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}</style>"
            "<div id=multi title='line1\nline2' style='width:100px;height:20px'>m</div>",
            &container);
        doc->render(800);

        hover(doc, container, 10, 10);
        ok &= check(container.calls.size() == 1 && container.calls[0].text == "line1\nline2",
                    "LINE FEED characters in the title are preserved for the tooltip");

        container.clear();
        doc->on_mouse_leave(container.redraw);
        ok &= check(container.calls.size() == 1 && !container.calls[0].shown,
                    "leaving the document closes the tooltip");

        container.clear();
        hover(doc, container, 10, 10);
        ok &= check(container.calls.size() == 1 && container.calls[0].shown, "hovering again shows the tooltip");
        container.clear();
        doc->on_lbutton_down(10, 10, 10, 10, mouse_modifier_none, container.redraw);
        ok &= check(container.calls.size() == 1 && !container.calls[0].shown, "a button press closes the tooltip");
    }

    // Elements without any title in their ancestor chain never show a tooltip.
    {
        tooltip_container container;
        const auto        doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}</style>"
            "<div style='width:100px;height:20px'>none</div>",
            &container);
        doc->render(800);

        hover(doc, container, 10, 10);
        ok &= check(container.calls.empty(), "an element without title shows no tooltip");
    }

    return ok ? 0 : 1;
}
