#include "litehtml/document.h"
#include "litehtml/render_item.h"
#include "grid_test_container.h"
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

    class focus_container : public grid_test_container
    {
      public:
        litehtml::position::vector redraws;

        const std::function<void(const litehtml::position&)> redraw = [this](const litehtml::position& box) {
            redraws.push_back(box);
        };

        void clear_redraws()
        {
            redraws.clear();
        }

        void on_anchor_click(const char* url, const litehtml::element::ptr&) override
        {
            clicked_anchors.emplace_back(url ? url : "");
        }

        std::vector<std::string> clicked_anchors;
    };

    bool focused(const litehtml::document::ptr& doc, const litehtml::element::ptr& el)
    {
        return doc->get_focused_element() == el;
    }

    bool matches(const litehtml::element::ptr& el, const char* selector)
    {
        return el->select(selector) != litehtml::select_no_match;
    }

    litehtml::position padding_box(const litehtml::element::ptr& el)
    {
        litehtml::position box = el->get_placement();
        if(const auto ri = el->get_render_item())
        {
            box += ri->get_paddings();
        }
        return box;
    }

    bool inside(const litehtml::position& box, const litehtml::position& clip)
    {
        return box.left() >= clip.left() && box.right() <= clip.right() && box.top() >= clip.top() &&
               box.bottom() <= clip.bottom();
    }

    bool has_box(const litehtml::position::vector& boxes, const litehtml::position& box)
    {
        for(const auto& item : boxes)
        {
            if(item == box)
            {
                return true;
            }
        }
        return false;
    }

    void click_at(const litehtml::document::ptr& doc, focus_container& container, int x, int y)
    {
        doc->on_lbutton_down(x, y, x, y, container.redraw);
        doc->on_lbutton_up(x, y, x, y, container.redraw);
    }

    void click_box(const litehtml::document::ptr& doc, focus_container& container, const litehtml::position& pos)
    {
        click_at(doc, container, static_cast<int>(pos.x + pos.width / 2), static_cast<int>(pos.y + pos.height / 2));
    }
} // namespace

int main()
{
    using namespace litehtml;
    bool ok = true;

    // can_be_focused/tab_index defaults, tab order and wrapping.
    {
        focus_container container;
        const auto      doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}</style>"
            "<div id=wrap><a id=a href='#'>a</a><div id=b tabindex='1'>b</div><a id=c href='#'>c</a>"
            "<div id=d tabindex='0'>d</div><div id=e tabindex='-1'>e</div><a id=f>f</a>"
            "<div id=g tabindex='bad'>g</div><a id=hidden href='#' style='display:none'>h</a></div>",
            &container);
        doc->render(800);

        const auto wrap   = doc->root()->select_one("#wrap");
        const auto a      = doc->root()->select_one("#a");
        const auto b      = doc->root()->select_one("#b");
        const auto c      = doc->root()->select_one("#c");
        const auto d      = doc->root()->select_one("#d");
        const auto e      = doc->root()->select_one("#e");
        const auto f      = doc->root()->select_one("#f");
        const auto g      = doc->root()->select_one("#g");
        const auto hidden = doc->root()->select_one("#hidden");

        ok &= check(a && b && c && d && e && f && g && hidden && wrap, "all test elements should exist");
        ok &= check(!doc->get_focused_element(), "a new document has no focused element");
        ok &= check(a->can_be_focused() && !a->tab_index(), "a link with href is focusable without a tabindex");
        ok &= check(b->can_be_focused() && b->tab_index().value_or(0) == 1, "an element with tabindex is focusable");
        ok &= check(e->can_be_focused() && e->tab_index().value_or(0) == -1,
                    "tabindex=-1 is focusable but not sequentially focusable");
        ok &= check(!f->can_be_focused(), "a link without href is not focusable");
        ok &= check(!g->can_be_focused() && !g->tab_index(), "an invalid tabindex does not make an element focusable");
        ok &= check(hidden->can_be_focused(), "a hidden link still can_be_focused, but is skipped by navigation");
        ok &=
            check(!doc->set_focus(hidden, true, container.redraw), "set_focus should not focus a display:none element");

        // Positive tabindex values come first, then document order; tabindex=-1 and display:none are skipped.
        const auto expect_next = [&](const element::ptr& expected) {
            container.clear_redraws();
            const auto     pos       = doc->focus_next(container.redraw);
            const position placement = expected->get_placement();
            // Block elements report the exact border box; inline elements report the line box fragments
            // inside the placement.
            const bool position_ok =
                pos && (placement.height > 0_px ? *pos == placement
                                                : (pos->x == placement.x && pos->y >= placement.y &&
                                                   pos->width > 0_px && pos->height > 0_px));
            return check(pos && focused(doc, expected) && position_ok,
                         "focus_next should focus the expected element and return its position");
        };

        ok &= expect_next(b);
        ok &= check(b->select("div:focus") != select_no_match, "the focused element matches :focus");
        ok &= expect_next(a);
        ok &= check(!matches(b, "div:focus"), "the previously focused element loses :focus");
        ok &= expect_next(c);
        ok &= expect_next(d);
        ok &= expect_next(b); // wraps around

        const auto pos  = doc->focus_prev(container.redraw);
        ok             &= check(pos && focused(doc, d) && *pos == d->get_placement(),
                                "focus_prev from the first element should wrap to the last one");

        // focus_prev from the last element goes backwards through the same order.
        ok &= check(doc->focus_prev(container.redraw) && focused(doc, c), "focus_prev should move backwards");

        // Without a focused element focus_prev starts at the last tabbable element.
        ok &= check(doc->set_focus(nullptr, false, container.redraw) && !doc->get_focused_element(),
                    "the focus should be cleared");
        ok &= check(doc->focus_prev(container.redraw) && focused(doc, d),
                    "focus_prev without a focused element should focus the last element");
    }

    // :focus, :focus-visible and :focus-within.
    {
        focus_container container;
        const auto      doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}"
            "#wrap:focus-within{background:#ddd}#a:focus{color:#f00}#a:focus-visible{color:#0f0}"
            "#b:focus{color:#00f}#other{background:#fff}</style>"
            "<div id=wrap><a id=a href='#'>a</a><a id=b href='#'>b</a></div><div id=other>other</div>",
            &container);
        doc->render(800);

        const auto wrap  = doc->root()->select_one("#wrap");
        const auto a     = doc->root()->select_one("#a");
        const auto b     = doc->root()->select_one("#b");
        const auto other = doc->root()->select_one("#other");

        container.clear_redraws();
        const auto a_pos  = doc->focus_next(container.redraw);
        ok               &= check(a_pos && focused(doc, a), "focus_next should focus the first link");
        ok               &= check(a_pos && a_pos->width == 8_px && a_pos->height == 16_px && a_pos->y == 2_px,
                                  "the returned position should cover the inline link");
        ok               &= check(matches(a, "a:focus") && matches(a, "a:focus-visible"),
                                  "keyboard focus sets both :focus and :focus-visible");
        ok &= check(a->css().get_color() == web_color(0, 255, 0), "the :focus-visible style should win over :focus");
        ok &= check(a->css().get_outline().style == border_style_auto &&
                        pixel_t{a->css().get_outline().width.val()} == 1_px &&
                        a->css().get_outline().color == web_color(229, 151, 0) &&
                        pixel_t{a->css().get_outline_offset().val()} == 1_px,
                    "a keyboard-focused link should use the UA focus ring with the link offset");
        ok &= check(matches(wrap, "div:focus-within") && !matches(other, "div:focus-within"),
                    ":focus-within should match only the ancestors of the focused element");
        ok &= check(!container.redraws.empty(), "a focus style change should request a redraw");

        const auto b_pos  = doc->focus_next(container.redraw);
        ok               &= check(b_pos && focused(doc, b), "focus_next should move to the second link");
        ok               &= check(!matches(a, "a:focus") && !matches(a, "a:focus-visible"),
                                  "the previous element loses both focus pseudo classes");
        ok               &= check(matches(b, "a:focus") && matches(b, "a:focus-visible"),
                                  "the newly focused element matches the focus pseudo classes");

        // A mouse click focuses without :focus-visible, even for an already focused element.
        if(b_pos)
        {
            click_box(doc, container, *b_pos);
        }
        ok &= check(focused(doc, b), "a click should keep the focus on the clicked link");
        ok &= check(matches(b, "a:focus") && !matches(b, "a:focus-visible"),
                    "a mouse focus does not match :focus-visible");
        ok &= check(b->css().get_color() == web_color(0, 0, 255), "the :focus only style should be applied");
        ok &= check(b->css().get_outline().style == border_style_none && b->css().outline_extent() == 0_px,
                    "a mouse-focused link should not use the UA focus ring");

        // Clicking outside any focusable element clears the focus.
        doc->on_lbutton_down(500, 500, 500, 500, container.redraw);
        doc->on_lbutton_up(500, 500, 500, 500, container.redraw);
        ok &= check(!doc->get_focused_element(), "a click outside any focusable element clears the focus");
        ok &= check(!matches(b, "a:focus") && !matches(b, "a:focus-visible") && !matches(wrap, "div:focus-within"),
                    "clearing the focus removes all focus pseudo classes");
    }

    // Text-entry controls always match :focus-visible, even when the focus came from the mouse or script.
    {
        focus_container container;
        const auto      doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}</style>"
            "<input id=t type=text><input id=n type=number><input id=p type=password>"
            "<input id=se type=search><textarea id=ta></textarea>"
            "<select id=sel><option>x</option></select>"
            "<input id=c type=checkbox><input id=r type=radio><button id=b>b</button><a id=l href='#'>l</a>",
            &container);
        doc->render(800);

        for(const char* id : {"#t", "#n", "#p", "#se", "#ta", "#sel"})
        {
            const auto el  = doc->root()->select_one(id);
            ok            &= check(el && doc->set_focus(el, false, container.redraw),
                                   std::string("a text-entry control should be focusable: ") + id);
            ok            &= check(el && matches(el, ":focus-visible"),
                                   std::string("mouse-style focus should keep :focus-visible for ") + id);
            ok            &= check(el && el->css().get_outline().style == border_style_auto,
                                   std::string("mouse-style focus should apply the UA focus ring for ") + id);
        }
        for(const char* id : {"#c", "#r", "#b", "#l"})
        {
            const auto el  = doc->root()->select_one(id);
            ok            &= check(el && doc->set_focus(el, false, container.redraw),
                                   std::string("a non-text control should be focusable: ") + id);
            ok            &= check(el && !matches(el, ":focus-visible"),
                                   std::string("mouse-style focus should not set :focus-visible for ") + id);
            ok            &= check(el && el->css().outline_extent() == 0_px,
                                   std::string("mouse-style focus should not apply the UA focus ring for ") + id);
        }

        const auto c  = doc->root()->select_one("#c");
        ok           &= check(c && doc->set_focus(c, true, container.redraw) &&
                                  pixel_t{c->css().get_outline_offset().val()} == 2_px,
                              "a keyboard-focused checkbox should use the 2px focus ring offset");
        const auto l  = doc->root()->select_one("#l");
        ok           &= check(l && doc->set_focus(l, true, container.redraw) &&
                                  pixel_t{l->css().get_outline_offset().val()} == 1_px,
                              "a keyboard-focused link should use the 1px focus ring offset");
    }

    // Programmatic focus.
    {
        focus_container container;
        const auto      doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}#a:focus{color:#f00}</style>"
            "<a id=a href='#'>a</a><div id=plain>plain</div>",
            &container);
        doc->render(800);

        const auto a     = doc->root()->select_one("#a");
        const auto plain = doc->root()->select_one("#plain");

        ok &= check(doc->set_focus(a, false, container.redraw) && focused(doc, a) && matches(a, "a:focus"),
                    "set_focus should focus the element");
        ok &= check(!matches(a, "a:focus-visible"), "set_focus with focus_visible=false should not set :focus-visible");
        ok &= check(!doc->set_focus(plain, true, container.redraw) && focused(doc, a),
                    "set_focus should ignore elements that cannot be focused");
        ok &= check(doc->set_focus(nullptr, false, container.redraw) && !doc->get_focused_element(),
                    "set_focus(nullptr) should clear the focus");
    }

    // Keyboard focus reveals links and inputs inside scrollable overflow containers.
    {
        focus_container container;
        const auto      doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}"
            "#scroller{width:120px;height:40px;overflow:hidden}"
            ".row{height:24px}.spacer{height:64px}"
            "#input{display:block;width:80px;height:20px;margin:0;padding:0;border:0}</style>"
            "<div id=scroller>"
            "<div class=row><a id=first href='#'>first</a></div>"
            "<div class=spacer></div>"
            "<div class=row><a id=link href='#'>link</a></div>"
            "<div class=row><input id=input type=text></div>"
            "</div>",
            &container);
        doc->render(800);

        const auto scroller = doc->root()->select_one("#scroller");
        const auto first    = doc->root()->select_one("#first");
        const auto link     = doc->root()->select_one("#link");
        const auto input    = doc->root()->select_one("#input");
        ok &= check(scroller && first && link && input && scroller->get_render_item(),
                    "the overflow focus test elements should exist");
        if(scroller && first && link && input && scroller->get_render_item())
        {
            const position scrollport    = padding_box(scroller);
            const position link_initial  = link->get_placement();
            const position input_initial = input->get_placement();
            ok &= check(link_initial.top() >= scrollport.bottom() && input_initial.top() >= scrollport.bottom(),
                        "the link and input should start outside the overflow container");

            ok &= check(doc->focus_next(container.redraw) && focused(doc, first),
                        "focus_next should focus the visible first link");
            container.clear_redraws();

            const auto link_pos = doc->focus_next(container.redraw);
            ok &= check(link_pos && focused(doc, link), "focus_next should focus the offscreen link");
            ok &= check(scroller->get_render_item()->get_scroll_top() > 0_px,
                        "focusing the offscreen link should scroll the overflow container");
            ok &= check(link->get_placement().top() < link_initial.top(),
                        "the focused link should move up with the scrolled container");
            ok &= check(link_pos && inside(*link_pos, scrollport),
                        "the returned link position should be inside the scrollport");
            ok &= check(has_box(container.redraws, scrollport),
                        "the scrolled container should be reported for redraw");

            const pixel_t scroll_after_link = scroller->get_render_item()->get_scroll_top();
            container.clear_redraws();

            const auto input_pos = doc->focus_next(container.redraw);
            ok &= check(input_pos && focused(doc, input), "focus_next should focus the offscreen input");
            ok &= check(scroller->get_render_item()->get_scroll_top() > scroll_after_link,
                        "focusing the offscreen input should scroll further");
            ok &= check(input_pos && inside(*input_pos, scrollport),
                        "the returned input position should be inside the scrollport");
            ok &= check(has_box(container.redraws, scrollport),
                        "the container should be reported for redraw when focusing the input");

            const pixel_t scroll_after_input = scroller->get_render_item()->get_scroll_top();
            container.clear_redraws();

            const auto prev_pos = doc->focus_prev(container.redraw);
            ok &= check(prev_pos && focused(doc, link), "focus_prev should move back to the link");
            ok &= check(scroller->get_render_item()->get_scroll_top() < scroll_after_input,
                        "focus_prev should scroll the container back up");
            ok &= check(prev_pos && inside(*prev_pos, scrollport),
                        "the focus_prev position should be inside the scrollport");
            ok &= check(has_box(container.redraws, scrollport),
                        "the container should be reported for redraw when focus_prev scrolls");
        }
    }

    // Keyboard focus reveals an element through nested scrollable overflow containers.
    {
        focus_container container;
        const auto      doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}"
            "#outer{width:140px;height:60px;overflow:hidden;padding:5px}"
            "#inner{width:110px;height:30px;overflow:hidden;padding:3px}"
            ".spacer{height:64px}</style>"
            "<div id=outer><div class=spacer></div><div id=inner>"
            "<div class=spacer></div><a id=nested href='#'>nested</a>"
            "</div></div>",
            &container);
        doc->render(800);

        const auto outer  = doc->root()->select_one("#outer");
        const auto inner  = doc->root()->select_one("#inner");
        const auto nested = doc->root()->select_one("#nested");
        ok &= check(outer && inner && nested && outer->get_render_item() && inner->get_render_item(),
                    "the nested overflow focus test elements should exist");
        if(outer && inner && nested && outer->get_render_item() && inner->get_render_item())
        {
            const position outer_port        = padding_box(outer);
            const position inner_port_before = padding_box(inner);
            container.clear_redraws();

            const auto pos = doc->focus_next(container.redraw);
            ok &= check(pos && focused(doc, nested), "focus_next should focus the nested offscreen link");
            ok &= check(inner->get_render_item()->get_scroll_top() > 0_px,
                        "the inner overflow container should scroll");
            ok &= check(outer->get_render_item()->get_scroll_top() > 0_px,
                        "the outer overflow container should scroll");
            const position inner_port = padding_box(inner);
            ok &= check(inner_port.top() != inner_port_before.top(),
                        "the outer scroll should move the inner scrollport");
            ok &= check(pos && inside(*pos, inner_port) && inside(*pos, outer_port),
                        "the returned nested link position should be inside both scrollports");
            ok &= check(has_box(container.redraws, outer_port) && has_box(container.redraws, inner_port),
                        "both scrolled overflow containers should be reported for redraw");
        }
    }

    // Keyboard focus scrolls a scrollable overflow container minimally: visible elements do not
    // scroll it, elements below align their bottom with the scrollport bottom, and top alignment
    // remains for fragment navigation.
    {
        focus_container container;
        const auto      doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}"
            "#scroller{width:120px;height:60px;overflow:hidden}"
            ".row{height:30px}</style>"
            "<div id=scroller>"
            "<div class=row><a id=row1 href='#'>one</a></div>"
            "<div class=row><a id=row2 href='#'>two</a></div>"
            "<div class=row><a id=row3 href='#'>three</a></div>"
            "<div class=row><a id=row4 href='#'>four</a></div>"
            "</div>",
            &container);
        doc->render(800);

        const auto scroller = doc->root()->select_one("#scroller");
        const auto row1     = doc->root()->select_one("#row1");
        const auto row2     = doc->root()->select_one("#row2");
        const auto row3     = doc->root()->select_one("#row3");
        ok &= check(scroller && row1 && row2 && row3 && scroller->get_render_item(),
                    "the minimal scroll test elements should exist");
        if(scroller && row1 && row2 && row3 && scroller->get_render_item())
        {
            const auto     scroll_top = [&]() { return scroller->get_render_item()->get_scroll_top(); };
            const position scrollport = padding_box(scroller);

            const auto row1_pos = doc->focus_next(container.redraw);
            ok &= check(row1_pos && focused(doc, row1) && scroll_top() == 0_px,
                        "focusing a fully visible element should not scroll the container");

            const auto row2_pos = doc->focus_next(container.redraw);
            ok &= check(row2_pos && focused(doc, row2) && scroll_top() == 0_px,
                        "focusing another fully visible element should not scroll the container");

            const auto row3_pos = doc->focus_next(container.redraw);
            ok &= check(row3_pos && focused(doc, row3), "focus_next should focus the element below the scrollport");
            ok &= check(scroll_top() > 0_px && row3_pos && inside(*row3_pos, scrollport),
                        "focusing an element below should scroll it fully into the scrollport");
            ok &= check(row3_pos && row3_pos->bottom() == scrollport.bottom(),
                        "focusing an element below should align its bottom with the scrollport bottom");

            const auto row2_prev = doc->focus_prev(container.redraw);
            ok &= check(row2_prev && focused(doc, row2) && scroll_top() > 0_px && row2_prev &&
                            inside(*row2_prev, scrollport),
                        "focus_prev on an element above should reveal it with minimal scrolling");

            const pixel_t  scroll_before = scroll_top();
            const position row2_box      = *row2_prev;
            row2->ensure_visible(scroll_alignment::top);
            ok &= check(scroll_top() - scroll_before == row2_box.top() - scrollport.top(),
                        "top alignment should align the element top with the scrollport top");
        }
    }

    // Mouse-origin focus does not scroll; keyboard-origin focus still reveals an already focused input.
    {
        focus_container container;
        const auto      doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}"
            "#scroller{width:120px;height:40px;overflow:hidden}"
            "#spacer{height:80px}"
            "#input{display:block;width:80px;height:20px;margin:0;padding:0;border:0}</style>"
            "<div id=scroller><div id=spacer></div><input id=input type=text></div>",
            &container);
        doc->render(800);

        const auto scroller = doc->root()->select_one("#scroller");
        const auto input    = doc->root()->select_one("#input");
        ok &= check(scroller && input && scroller->get_render_item(), "the mouse focus test elements should exist");
        if(scroller && input && scroller->get_render_item())
        {
            const position scrollport  = padding_box(scroller);
            const position input_before = input->get_placement();
            ok &= check(input_before.top() >= scrollport.bottom(),
                        "the input should start outside the overflow container");

            container.clear_redraws();
            ok &= check(doc->set_focus(input, false, container.redraw) && focused(doc, input),
                        "mouse-origin focus should focus the text input");
            ok &= check(matches(input, ":focus-visible"),
                        "a mouse-focused text input should still match :focus-visible");
            ok &= check(scroller->get_render_item()->get_scroll_top() == 0_px &&
                            input->get_placement().top() == input_before.top(),
                        "mouse-origin focus should not scroll the overflow container");

            container.clear_redraws();
            doc->set_focus(input, true, container.redraw);
            ok &= check(scroller->get_render_item()->get_scroll_top() > 0_px,
                        "keyboard-origin focus should reveal an input already focused by the mouse");
            ok &= check(inside(input->get_placement(), scrollport),
                        "the keyboard-focused input should be inside the scrollport");
            ok &= check(has_box(container.redraws, scrollport),
                        "the scrolled container should be reported when keyboard focus reveals the input");
        }
    }

    // inert and click suppression.
    {
        focus_container container;
        const auto      doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}#x{display:block;width:50px;height:20px}</style>"
            "<div id=inertwrap inert><a id=x href='#'>x</a><div id=y tabindex='0'>y</div></div>"
            "<a id=z href='#'>z</a>",
            &container);
        doc->render(800);

        const auto x = doc->root()->select_one("#x");
        const auto y = doc->root()->select_one("#y");
        const auto z = doc->root()->select_one("#z");

        ok &= check(x && y && z, "the inert test elements should exist");
        ok &= check(x->is_inert() && y->is_inert() && !z->is_inert(),
                    "is_inert should cover the element and its descendants");
        ok &= check(!x->can_be_focused() && !y->can_be_focused(),
                    "links and tabindex elements inside an inert subtree cannot be focused");

        const auto pos  = doc->focus_next(container.redraw);
        ok             &= check(pos && focused(doc, z), "focus navigation should skip inert subtrees");

        const position x_pos = x->get_placement();
        const int      x_cx  = static_cast<int>(x_pos.x + x_pos.width / 2);
        const int      x_cy  = static_cast<int>(x_pos.y + x_pos.height / 2);
        doc->on_lbutton_down(x_cx, x_cy, x_cx, x_cy, container.redraw);
        ok &= check(!matches(x, "a:active"), "an inert element should not get :active");
        doc->on_lbutton_up(x_cx, x_cy, x_cx, x_cy, container.redraw);
        ok &= check(container.clicked_anchors.empty(), "a click inside an inert subtree should not activate the link");
        ok &= check(!doc->get_focused_element(), "a click inside an inert subtree should not focus anything");

        if(pos)
        {
            click_box(doc, container, *pos);
        }
        ok &= check(container.clicked_anchors.size() == 1 && container.clicked_anchors.front() == "#",
                    "a click on a normal link should still activate it");
        ok &= check(focused(doc, z), "a click on a normal link should focus it");
    }

    // No focusable elements at all.
    {
        focus_container container;
        const auto      doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}</style><div>plain text</div>", &container);
        doc->render(800);

        ok &= check(!doc->focus_next(container.redraw), "focus_next returns nothing when no element can be focused");
        ok &= check(!doc->focus_prev(container.redraw), "focus_prev returns nothing when no element can be focused");
    }

    // opacity: 0 only affects painting; the element stays tabbable and focusable by click.
    {
        focus_container container;
        const auto      doc =
            document::createFromString("<style>body{margin:0;font-size:16px;line-height:20px}"
                                       "#hidden{display:block;width:80px;height:20px;opacity:0}</style>"
                                       "<a id=hidden href='/hidden'>hidden</a><a id=after href='/after'>after</a>",
                                       &container);
        doc->render(800);

        const auto hidden  = doc->root()->select_one("#hidden");
        const auto after   = doc->root()->select_one("#after");
        ok                &= check(hidden && after, "opacity focus test elements exist");
        if(hidden && after)
        {
            ok &= check(doc->focus_next(container.redraw) && focused(doc, hidden),
                        "opacity:0 link is still the first tab stop");
            click_at(doc, container, 10, 10);
            ok &= check(focused(doc, hidden) && container.clicked_anchors.size() == 1 &&
                            container.clicked_anchors.front() == "/hidden",
                        "clicking an opacity:0 link still focuses and activates it");
        }
    }

    // Keyboard scrolling targets the clicked scrollable overflow container.
    {
        focus_container container;
        const auto      doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}"
            "#scroller{width:120px;height:40px;overflow:auto}"
            "#filler{height:40px}.row{height:40px}</style>"
            "<div id=scroller><div class=row></div><div class=row></div><div class=row></div>"
            "<div class=row></div><div class=row></div></div>"
            "<div id=filler></div>",
            &container);
        doc->render(800);

        const auto scroller = doc->root()->select_one("#scroller");
        const auto filler   = doc->root()->select_one("#filler");
        ok &=
            check(scroller && filler && scroller->get_render_item(), "the keyboard scroll test elements should exist");
        if(scroller && filler && scroller->get_render_item())
        {
            const auto ri  = scroller->get_render_item();
            ok            &= check(!doc->scroll(scroll_type::down, container.redraw) && ri->get_scroll_top() == 0_px,
                                   "scroll should return false when no scrollable element is tracked");

            click_at(doc, container, 10, 10);
            container.clear_redraws();
            ok &= check(doc->scroll(scroll_type::down, container.redraw) && ri->get_scroll_top() == 40_px,
                        "clicking inside the scroller should make it the keyboard scroll target");
            ok &= check(has_box(container.redraws, padding_box(scroller)),
                        "scrolling the element should report its padding box for redraw");
            ok &= check(doc->scroll(scroll_type::down, container.redraw) && ri->get_scroll_top() == 80_px,
                        "scroll down should keep moving the scroller");
            ok &= check(doc->scroll(scroll_type::end, container.redraw) && ri->get_scroll_top() == 160_px,
                        "End should scroll the scroller to its bottom");
            container.clear_redraws();
            ok &= check(!doc->scroll(scroll_type::down, container.redraw) && ri->get_scroll_top() == 160_px,
                        "scroll down at the end of the range should return false for document scrolling");
            ok &= check(container.redraws.empty(), "an unhandled scroll should not report a redraw box");
            ok &= check(doc->scroll(scroll_type::page_up, container.redraw) && ri->get_scroll_top() == 120_px,
                        "Page Up should move the scroller by the scrollport height");
            ok &= check(doc->scroll(scroll_type::page_down, container.redraw) && ri->get_scroll_top() == 160_px,
                        "Page Down should move the scroller by the scrollport height");
            ok &= check(doc->scroll(scroll_type::home, container.redraw) && ri->get_scroll_top() == 0_px,
                        "Home should scroll the scroller to the top");
            ok &= check(!doc->scroll(scroll_type::up, container.redraw) &&
                            !doc->scroll(scroll_type::home, container.redraw) && ri->get_scroll_top() == 0_px,
                        "scroll up and Home at the top should return false");
            ok &= check(doc->scroll(scroll_type::down, container.redraw) &&
                            doc->scroll(scroll_type::up, container.redraw) && ri->get_scroll_top() == 0_px,
                        "scroll up should move the scroller back to the top");

            click_at(doc, container, 10, 60);
            ok &= check(!doc->scroll(scroll_type::down, container.redraw),
                        "a click outside the scroller should clear the keyboard scroll target");
        }
    }

    // Focus moving into a scrollable container tracks it; focusing outside clears it.
    {
        focus_container container;
        const auto      doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}"
            "#scroller{width:120px;height:40px;overflow:auto}.row{height:40px}</style>"
            "<a id=outside href='#'>outside</a>"
            "<div id=scroller><div class=row></div><div class=row></div>"
            "<div class=row><a id=inside href='#'>inside</a></div><div class=row></div></div>",
            &container);
        doc->render(800);

        const auto outside   = doc->root()->select_one("#outside");
        const auto scroller  = doc->root()->select_one("#scroller");
        const auto inside    = doc->root()->select_one("#inside");
        ok                  &= check(outside && scroller && inside && scroller->get_render_item(),
                                     "the focus scroll test elements should exist");
        if(outside && scroller && inside && scroller->get_render_item())
        {
            const auto ri  = scroller->get_render_item();
            ok            &= check(doc->set_focus(inside, true, container.redraw) && focused(doc, inside),
                                   "focusing the inside link should succeed");
            ok            &= check(ri->get_scroll_top() > 0_px, "keyboard focus should reveal the inside link");
            const pixel_t focused_top = ri->get_scroll_top();
            ok &= check(doc->scroll(scroll_type::up, container.redraw) && ri->get_scroll_top() == focused_top - 40_px,
                        "scroll up should move the focused element's scroller");

            ok &= check(doc->set_focus(outside, true, container.redraw) && focused(doc, outside),
                        "focusing the outside link should succeed");
            ok &= check(!doc->scroll(scroll_type::down, container.redraw),
                        "focusing an element outside every scroller should clear the scroll target");
        }
    }

    // Nested scroll containers: the innermost one under the click or containing the focus is tracked.
    {
        focus_container container;
        const auto      doc =
            document::createFromString("<style>body{margin:0;font-size:16px;line-height:20px}"
                                       "#outer{width:140px;height:100px;overflow:auto}"
                                       "#inner{width:100px;height:40px;overflow:auto}"
                                       ".row{height:40px}</style>"
                                       "<div id=outer>"
                                       "<div class=row></div><div class=row></div>"
                                       "<div id=inner><div class=row><a id=nested href='#'>nested</a></div>"
                                       "<div class=row></div><div class=row></div></div>"
                                       "<div class=row></div>"
                                       "</div>",
                                       &container);
        doc->render(800);

        const auto outer   = doc->root()->select_one("#outer");
        const auto inner   = doc->root()->select_one("#inner");
        const auto nested  = doc->root()->select_one("#nested");
        ok                &= check(outer && inner && nested && outer->get_render_item() && inner->get_render_item(),
                                   "the nested keyboard scroll test elements should exist");
        if(outer && inner && nested && outer->get_render_item() && inner->get_render_item())
        {
            const auto outer_ri = outer->get_render_item();
            const auto inner_ri = inner->get_render_item();

            click_at(doc, container, 50, 90);
            ok &= check(doc->scroll(scroll_type::down, container.redraw) && inner_ri->get_scroll_top() == 40_px &&
                            outer_ri->get_scroll_top() == 0_px,
                        "a click inside the nested scroller should scroll only the inner one");

            click_at(doc, container, 10, 10);
            ok &= check(doc->scroll(scroll_type::down, container.redraw) && outer_ri->get_scroll_top() == 40_px &&
                            inner_ri->get_scroll_top() == 40_px,
                        "a click in the outer container should scroll only the outer one");

            ok                         &= check(doc->set_focus(nested, true, container.redraw) && focused(doc, nested),
                                                "focusing the nested link should succeed");
            const pixel_t outer_before  = outer_ri->get_scroll_top();
            const pixel_t inner_before  = inner_ri->get_scroll_top();
            ok &= check(doc->scroll(scroll_type::down, container.redraw) && inner_ri->get_scroll_top() > inner_before &&
                            outer_ri->get_scroll_top() == outer_before,
                        "focus inside the nested scroller should target the inner container");
        }
    }

    // overflow: hidden containers are not keyboard-scrollable and are never tracked.
    {
        focus_container container;
        const auto      doc =
            document::createFromString("<style>body{margin:0;font-size:16px;line-height:20px}"
                                       "#clipped{width:120px;height:40px;overflow:hidden}.row{height:40px}</style>"
                                       "<div id=clipped><div class=row></div>"
                                       "<div class=row><a id=link href='#'>link</a></div>"
                                       "<div class=row></div></div>",
                                       &container);
        doc->render(800);

        const auto clipped  = doc->root()->select_one("#clipped");
        const auto link     = doc->root()->select_one("#link");
        ok                 &= check(clipped && link, "the hidden overflow test elements should exist");
        if(clipped && link)
        {
            click_at(doc, container, 10, 10);
            ok &= check(!doc->scroll(scroll_type::down, container.redraw),
                        "clicking inside an overflow:hidden container should not track it");
            ok &= check(doc->set_focus(link, true, container.redraw), "focusing the clipped link should succeed");
            ok &= check(!doc->scroll(scroll_type::down, container.redraw),
                        "focusing inside an overflow:hidden container should not track it");
        }
    }

    // Horizontal scrolling and vertical-only Home/End.
    {
        focus_container container;
        const auto doc = document::createFromString("<style>body{margin:0;font-size:16px;line-height:20px}"
                                                    "#hscroll{width:100px;height:40px;overflow:auto;white-space:nowrap}"
                                                    ".wide{display:inline-block;width:200px;height:40px}</style>"
                                                    "<div id=hscroll><div class=wide></div></div>",
                                                    &container);
        doc->render(800);

        const auto hscroll = doc->root()->select_one("#hscroll");
        ok &= check(hscroll && hscroll->get_render_item(), "the horizontal scroll test elements should exist");
        if(hscroll && hscroll->get_render_item())
        {
            const auto ri = hscroll->get_render_item();
            click_at(doc, container, 10, 10);
            ok &= check(!doc->scroll(scroll_type::left, container.redraw) && ri->get_scroll_left() == 0_px,
                        "scroll left at the start of the horizontal range should return false");
            ok &= check(doc->scroll(scroll_type::right, container.redraw) && ri->get_scroll_left() == 40_px,
                        "scroll right should move the horizontal scroller by 40px");
            ok &= check(!doc->scroll(scroll_type::home, container.redraw) &&
                            !doc->scroll(scroll_type::end, container.redraw) && ri->get_scroll_left() == 40_px,
                        "Home and End are vertical only and should not move a horizontal scroller");
            ok &= check(doc->scroll(scroll_type::left, container.redraw) && ri->get_scroll_left() == 0_px,
                        "scroll left should move the horizontal scroller back");
        }
    }

    // Tab navigation is scoped to the tracked scrollable container: entering focuses the first
    // element inside, continuing walks the elements inside it, and the last one leaves it.
    {
        focus_container container;
        const auto      doc =
            document::createFromString("<style>body{margin:0;font-size:16px;line-height:20px}"
                                       "#scroller{width:120px;height:40px;overflow:auto}.row{height:40px}</style>"
                                       "<a id=before href='#'>before</a>"
                                       "<div id=scroller><div class=row></div>"
                                       "<div class=row><a id=first href='#'>first</a></div>"
                                       "<div class=row><a id=second href='#'>second</a></div>"
                                       "<div class=row></div></div>"
                                       "<a id=after href='#'>after</a>",
                                       &container);
        doc->render(800);

        const auto before   = doc->root()->select_one("#before");
        const auto scroller = doc->root()->select_one("#scroller");
        const auto first    = doc->root()->select_one("#first");
        const auto second   = doc->root()->select_one("#second");
        const auto after    = doc->root()->select_one("#after");
        ok &= check(before && scroller && first && second && after, "the scoped tab test elements should exist");
        if(before && scroller && first && second && after)
        {
            const position box                  = padding_box(scroller);
            const auto     click_scroll_content = [&]() {
                // The right side of the rows is outside the inline links, so the click clears the focus.
                click_at(doc, container, static_cast<int>(box.left()) + 100, static_cast<int>(box.top()) + 10);
            };

            click_scroll_content();
            ok &= check(!doc->get_focused_element(), "clicking non-focusable scroll content clears the focus");
            ok &= check(doc->focus_next(container.redraw) && focused(doc, first),
                        "Tab should focus the first element inside the tracked scroller");
            ok &= check(doc->focus_next(container.redraw) && focused(doc, second),
                        "Tab should move to the next element inside the scroller");
            ok &= check(doc->focus_next(container.redraw) && focused(doc, after),
                        "Tab past the last element inside the scroller should leave it");
            ok &= check(doc->focus_next(container.redraw) && focused(doc, before),
                        "Tab after leaving the scroller should continue in document order");

            click_scroll_content();
            ok &= check(doc->focus_next(container.redraw) && focused(doc, first),
                        "Tab should re-enter the scroller at its first element");
            ok &= check(doc->focus_prev(container.redraw) && focused(doc, before),
                        "Shift+Tab from the first element inside the scroller should leave it");
        }
    }

    // Tab from a focused scrollable container focuses the first element inside it.
    {
        focus_container container;
        const auto      doc =
            document::createFromString("<style>body{margin:0;font-size:16px;line-height:20px}"
                                       "#scroller{width:120px;height:40px;overflow:auto}.row{height:40px}</style>"
                                       "<a id=before href='#'>before</a>"
                                       "<div id=scroller tabindex='0'><div class=row></div>"
                                       "<div class=row><a id=inside href='#'>inside</a></div>"
                                       "<div class=row></div></div>"
                                       "<a id=after href='#'>after</a>",
                                       &container);
        doc->render(800);

        const auto before   = doc->root()->select_one("#before");
        const auto scroller = doc->root()->select_one("#scroller");
        const auto inside   = doc->root()->select_one("#inside");
        const auto after    = doc->root()->select_one("#after");
        ok &= check(before && scroller && inside && after, "the focusable scroller test elements should exist");
        if(before && scroller && inside && after)
        {
            const auto box = padding_box(scroller);
            click_at(doc, container, static_cast<int>(box.left()) + 100, static_cast<int>(box.top()) + 10);
            ok &= check(focused(doc, scroller), "clicking the focusable scroller should focus it");
            ok &= check(doc->focus_next(container.redraw) && focused(doc, inside),
                        "Tab should focus the first element inside the focused scroller");
            ok &= check(doc->focus_next(container.redraw) && focused(doc, after),
                        "Tab past the last element inside the scroller should leave it");
        }
    }

    if(ok)
    {
        std::cout << "All focus tests passed\n";
    }
    return ok ? 0 : 1;
}
