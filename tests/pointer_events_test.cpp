#include "litehtml/document.h"
#include "litehtml/element.h"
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

    class pointer_container : public grid_test_container
    {
      public:
        std::string                                          clicked_url;
        std::string                                          last_cursor;
        const std::function<void(const litehtml::position&)> redraw = [](const litehtml::position&) {};

        void on_anchor_click(const char* url, const litehtml::element::ptr&) override
        {
            clicked_url = url ? url : "";
        }

        void set_cursor(const char* cursor) override
        {
            last_cursor = cursor ? cursor : "";
        }
    };

    void click(const litehtml::document::ptr& doc, pointer_container& container, int x, int y)
    {
        doc->on_lbutton_down(x, y, x, y, container.redraw);
        doc->on_lbutton_up(x, y, x, y, container.redraw);
    }

    void collect_words(const litehtml::element::ptr& el, std::vector<litehtml::element::ptr>& words)
    {
        if(el->is_text() && !el->is_space() && !el->is_break())
        {
            words.push_back(el);
        }
        for(const auto& child : el->children())
        {
            collect_words(child, words);
        }
    }

    std::vector<litehtml::element::ptr> element_words(const litehtml::element::ptr& el)
    {
        std::vector<litehtml::element::ptr> words;
        if(el)
        {
            collect_words(el, words);
        }
        return words;
    }

    bool is_inside(const litehtml::element::const_ptr& el, const litehtml::element::ptr& ancestor)
    {
        return el && (el.get() == ancestor.get() || el->is_ancestor(ancestor));
    }

    void drag(const litehtml::document::ptr& doc, pointer_container& container, const litehtml::element::ptr& from,
              const litehtml::element::ptr& to)
    {
        const auto from_pos = from->get_placement();
        const auto to_pos   = to->get_placement();
        const int  fx       = static_cast<int>(from_pos.x + from_pos.width / 2);
        const int  fy       = static_cast<int>(from_pos.y + from_pos.height / 2);
        const int  tx       = static_cast<int>(to_pos.x + to_pos.width / 2);
        const int  ty       = static_cast<int>(to_pos.y + to_pos.height / 2);
        doc->on_lbutton_down(fx, fy, fx, fy, container.redraw);
        doc->on_mouse_over(tx, ty, tx, ty, container.redraw);
        doc->on_lbutton_up(tx, ty, tx, ty, container.redraw);
    }
} // namespace

int main()
{
    using namespace litehtml;
    bool ok = true;

    // Computed value, inheritance, CSS-wide keywords and case-insensitive keyword matching.
    {
        pointer_container container;
        const auto       doc = document::createFromString(
            "<style>body{margin:0}</style>"
            "<div id=parent style='pointer-events:none'>"
            "<span id=child></span>"
            "<span id=auto style='pointer-events:auto'></span>"
            "<span id=unset style='pointer-events:unset'></span>"
            "<span id=initial style='pointer-events:initial'></span>"
            "<span id=vp style='pointer-events:visiblePainted'></span>"
            "<span id=all style='pointer-events:ALL'></span>"
            "</div>"
            "<div id=default></div>",
            &container);
        doc->render(800);

        const auto parent  = doc->root()->select_one("#parent");
        const auto child   = doc->root()->select_one("#child");
        const auto auto_el = doc->root()->select_one("#auto");
        const auto unset   = doc->root()->select_one("#unset");
        const auto initial = doc->root()->select_one("#initial");
        const auto vp      = doc->root()->select_one("#vp");
        const auto all     = doc->root()->select_one("#all");
        const auto def     = doc->root()->select_one("#default");

        ok &= check(parent && parent->css().get_pointer_events() == pointer_events_none,
                    "pointer-events: none should be computed on the element");
        ok &= check(child && child->css().get_pointer_events() == pointer_events_none,
                    "pointer-events should be inherited");
        ok &= check(auto_el && auto_el->css().get_pointer_events() == pointer_events_auto,
                    "a child should be able to reset inherited pointer-events to auto");
        ok &= check(unset && unset->css().get_pointer_events() == pointer_events_none,
                    "pointer-events: unset should inherit the parent value");
        ok &= check(initial && initial->css().get_pointer_events() == pointer_events_auto,
                    "pointer-events: initial should reset to auto");
        ok &= check(vp && vp->css().get_pointer_events() == pointer_events_visible_painted,
                    "pointer-events should accept SVG keywords case-insensitively");
        ok &= check(all && all->css().get_pointer_events() == pointer_events_all,
                    "pointer-events should accept all case-insensitively");
        ok &= check(def && def->css().get_pointer_events() == pointer_events_auto,
                    "pointer-events should default to auto");
    }

    // A fixed full-viewport pointer-events: none overlay lets hover, click, focus and selection
    // reach the content below it.
    {
        pointer_container container;
        const auto       doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}"
            "#overlay{position:fixed;left:0;top:0;width:100%;height:100%;z-index:59;opacity:0;"
            "pointer-events:none}"
            "#link{display:block;width:120px;height:30px;background-color:#eeeeee}"
            "#link:hover{background-color:#ff0000}"
            "#text{margin:0}"
            "</style>"
            "<div id=overlay></div>"
            "<a id=link href='/target'>Link</a>"
            "<p id=text>Hello world</p>",
            &container);
        doc->render(800);

        const auto link   = doc->root()->select_one("#link");
        const auto text   = doc->root()->select_one("#text");
        const auto words  = element_words(text);
        const auto lbox   = link ? link->get_placement() : position{};
        const int  lx     = static_cast<int>(lbox.x + lbox.width / 2);
        const int  ly     = static_cast<int>(lbox.y + lbox.height / 2);

        const bool hovered = doc->on_mouse_over(lx, ly, lx, ly, container.redraw);
        ok &= check(hovered && is_inside(doc->get_over_element(), link),
                    "hovering through a pointer-events: none overlay should target the link below");
        ok &= check(link && link->css().get_bg().m_color == web_color(255, 0, 0),
                    "the link below a pointer-events: none overlay should receive :hover styles");

        click(doc, container, lx, ly);
        ok &= check(container.clicked_url == "/target",
                    "clicking through a pointer-events: none overlay should activate the link");
        ok &= check(doc->get_focused_element() == link,
                    "clicking through a pointer-events: none overlay should focus the link");

        ok &= check(text && words.size() >= 2, "the paragraph should contain selectable words");
        if(words.size() >= 2)
        {
            const auto pos = words[0]->get_placement();
            doc->on_mouse_over(static_cast<int>(pos.x + pos.width / 2),
                               static_cast<int>(pos.y + pos.height / 2),
                               static_cast<int>(pos.x + pos.width / 2),
                               static_cast<int>(pos.y + pos.height / 2), container.redraw);
            ok &= check(container.last_cursor == "text",
                        "text under a pointer-events: none overlay should use the text cursor");

            drag(doc, container, words[0], words[1]);
            ok &= check(doc->get_selection() == "Hello world",
                        "dragging across text under a pointer-events: none overlay should select it");
        }
        ok &= check(!words.empty() && doc->is_selected(words[0].get()),
                    "selected text under the overlay should report is_selected");
    }

    // A pointer-events: auto overlay is still an opaque hit target.
    {
        pointer_container container;
        const auto       doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}"
            "#overlay{position:fixed;left:0;top:0;width:100%;height:100%;z-index:59;opacity:0}"
            "#link{display:block;width:120px;height:30px;background-color:#eeeeee}"
            "#link:hover{background-color:#ff0000}"
            "#text{margin:0}"
            "</style>"
            "<div id=overlay></div>"
            "<a id=link href='/target'>Link</a>"
            "<p id=text>Hello world</p>",
            &container);
        doc->render(800);

        const auto overlay = doc->root()->select_one("#overlay");
        const auto link    = doc->root()->select_one("#link");
        const auto text    = doc->root()->select_one("#text");
        const auto words   = element_words(text);
        const auto lbox    = link ? link->get_placement() : position{};
        const int  lx      = static_cast<int>(lbox.x + lbox.width / 2);
        const int  ly      = static_cast<int>(lbox.y + lbox.height / 2);

        doc->on_mouse_over(lx, ly, lx, ly, container.redraw);
        ok &= check(doc->get_over_element() == overlay,
                    "a pointer-events: auto overlay should remain the hover target");
        ok &= check(link && link->css().get_bg().m_color == web_color(238, 238, 238),
                    "the content below an auto overlay should not receive :hover styles");
        click(doc, container, lx, ly);
        ok &= check(container.clicked_url.empty() && doc->get_focused_element() == nullptr,
                    "a pointer-events: auto overlay should block clicks and focus");
        if(words.size() >= 2)
        {
            drag(doc, container, words[0], words[1]);
            ok &= check(doc->get_selection().empty(), "a pointer-events: auto overlay should block text selection");
        }
    }

    // The subtree of a pointer-events: none element stays reachable when a descendant sets
    // pointer-events: auto, while the rest of the element passes events through.
    {
        pointer_container container;
        const auto       doc = document::createFromString(
            "<style>body{margin:0}"
            "#overlay{position:fixed;left:0;top:0;width:100%;height:100%;z-index:50;pointer-events:none}"
            "#child{position:absolute;left:0;top:0;width:100px;height:100px;pointer-events:auto}"
            "#link{display:block;width:200px;height:50px}"
            "</style>"
            "<div id=overlay><div id=child></div></div>"
            "<a id=link href='/target'>Link</a>",
            &container);
        doc->render(800);

        const auto overlay = doc->root()->select_one("#overlay");
        const auto child   = doc->root()->select_one("#child");
        const auto link    = doc->root()->select_one("#link");

        doc->on_mouse_over(50, 25, 50, 25, container.redraw);
        ok &= check(doc->get_over_element() == child,
                    "a pointer-events: auto child should be hit inside a none parent");
        click(doc, container, 50, 25);
        ok &= check(container.clicked_url.empty(),
                    "the auto child should block the content below it while being hit itself");

        doc->on_mouse_over(150, 25, 150, 25, container.redraw);
        ok &= check(is_inside(doc->get_over_element(), link),
                    "the none area of the overlay should pass events to the content below");
        click(doc, container, 150, 25);
        ok &= check(container.clicked_url == "/target",
                    "clicking a none area of the overlay should activate the link below");

        ok &= check(overlay && child, "the overlay and child should exist");
    }

    // Wheel hit testing also passes through a pointer-events: none overlay.
    {
        pointer_container container;
        const auto       doc = document::createFromString(
            "<style>body{margin:0}"
            "#overlay{position:fixed;left:0;top:0;width:100%;height:100%;z-index:59;pointer-events:none}"
            "#scroller{position:absolute;left:20px;top:20px;width:200px;height:100px;overflow:auto}"
            "#content{height:400px}"
            "</style>"
            "<div id=overlay></div>"
            "<div id=scroller><div id=content></div></div>",
            &container);
        doc->render(800);

        const auto wheel = doc->on_scroll(0_px, 20_px, 50_px, 40_px, 50_px, 40_px);
        ok &= check(wheel.dy != 0_px, "wheel scrolling through a pointer-events: none overlay should reach the scroller");
    }

    return ok ? 0 : 1;
}
