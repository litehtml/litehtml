#include "litehtml/document.h"
#include "litehtml/element.h"
#include "grid_test_container.h"
#include <cmath>
#include <iostream>
#include <string>

// Tests the selector matching behind element::apply_stylesheet, in particular the selector lookup
// (selector_lookup) that limits the selectors visited per element: every selector kind, the cascade order
// across the lookup buckets, combinators, dynamic pseudo-classes and attribute matchers.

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

    litehtml::web_color color(unsigned int rgb)
    {
        return {static_cast<litehtml::byte>((rgb >> 16) & 0xff), static_cast<litehtml::byte>((rgb >> 8) & 0xff),
                static_cast<litehtml::byte>(rgb & 0xff)};
    }

    litehtml::web_color color_of(const litehtml::document::ptr& doc, const char* selector)
    {
        const auto el = doc->root()->select_one(selector);
        return el ? el->css().get_color() : litehtml::web_color(0, 0, 0, 0);
    }

    bool check_color(const litehtml::document::ptr& doc, const char* selector, unsigned int rgb,
                     const std::string& message)
    {
        const litehtml::web_color expected = color(rgb);
        const litehtml::web_color actual   = color_of(doc, selector);
        if(actual != expected)
        {
            std::cerr << message << ": expected " << expected.to_string() << ", got " << actual.to_string() << '\n';
            return false;
        }
        return true;
    }

    bool check_selector_kinds(grid_test_container& container)
    {
        const litehtml::document::ptr doc =
            litehtml::document::createFromString("<style>"
                                                 "div { color: #ff0000 }"
                                                 ".c { color: #00ff00 }"
                                                 "#target { color: #0000ff }"
                                                 "[data-a] { color: #00ffff }"
                                                 "</style>"
                                                 "<div id=target class=c data-a>text</div>",
                                                 &container);
        return check_color(doc, "#target", 0x0000ff, "the id selector has the highest specificity");
    }

    bool check_cascade_order_across_buckets(grid_test_container& container)
    {
        bool ok = true;

        // An attribute selector and a class selector have the same specificity, so the source order decides.
        // They are stored in different lookup buckets, so this also checks that the buckets are merged in
        // selector order.
        {
            const litehtml::document::ptr doc = litehtml::document::createFromString("<style>"
                                                                                     "[data-a] { color: #ff0000 }"
                                                                                     ".c { color: #00ff00 }"
                                                                                     "</style>"
                                                                                     "<div class=c data-a>text</div>",
                                                                                     &container);
            ok &= check_color(doc, "div", 0x00ff00, "a later class rule overrides an earlier attribute rule");
        }
        {
            const litehtml::document::ptr doc = litehtml::document::createFromString("<style>"
                                                                                     ".c { color: #00ff00 }"
                                                                                     "[data-a] { color: #ff0000 }"
                                                                                     "</style>"
                                                                                     "<div class=c data-a>text</div>",
                                                                                     &container);
            ok &= check_color(doc, "div", 0xff0000, "a later attribute rule overrides an earlier class rule");
        }
        {
            const litehtml::document::ptr doc = litehtml::document::createFromString("<style>"
                                                                                     "* { color: #ff0000 }"
                                                                                     "div { color: #00ff00 }"
                                                                                     ".c { color: #0000ff }"
                                                                                     "</style>"
                                                                                     "<div class=c>text</div>",
                                                                                     &container);
            ok &= check_color(doc, "div", 0x0000ff, "specificity wins over the universal and type selectors");
        }
        {
            const litehtml::document::ptr doc = litehtml::document::createFromString("<style>"
                                                                                     ".c { color: #0000ff }"
                                                                                     "div.c { color: #ff0000 }"
                                                                                     "</style>"
                                                                                     "<div class=c>text</div>",
                                                                                     &container);
            ok &= check_color(doc, "div", 0xff0000, "a type plus class selector wins over a class selector");
        }
        return ok;
    }

    bool check_combinators(grid_test_container& container)
    {
        bool                          ok = true;
        const litehtml::document::ptr doc =
            litehtml::document::createFromString("<style>"
                                                 ".p span { color: #ff0000 }"
                                                 ".p > em { color: #00ff00 }"
                                                 ".s + b { color: #0000ff }"
                                                 ".s ~ u { color: #00ffff }"
                                                 "</style>"
                                                 "<div class=p><span>a</span><em>b</em></div>"
                                                 "<div><i class=s>c</i><b>d</b><u>e</u></div>",
                                                 &container);
        ok &= check_color(doc, ".p span", 0xff0000, "the descendant combinator matches");
        ok &= check_color(doc, ".p > em", 0x00ff00, "the child combinator matches");
        ok &= check_color(doc, "b", 0x0000ff, "the adjacent sibling combinator matches");
        ok &= check_color(doc, "u", 0x00ffff, "the general sibling combinator matches");
        return ok;
    }

    bool check_is_where(grid_test_container& container)
    {
        bool                          ok = true;
        const litehtml::document::ptr doc =
            litehtml::document::createFromString("<style>"
                                                 ".box { color: #0000ff }"
                                                 ".box :where([data-flag]) { color: #ff0000 }"
                                                 ":is(.flag) { color: #00ff00 }"
                                                 "</style>"
                                                 "<div class=box><span data-flag>a</span><span>b</span></div>"
                                                 "<span class=flag>c</span>",
                                                 &container);
        ok &= check_color(doc, "span[data-flag]", 0xff0000, ":where() with a single selector matches");
        ok &= check_color(doc, ".box span:not([data-flag])", 0x0000ff, ":where() does not match a missing attribute");
        ok &= check_color(doc, "span.flag", 0x00ff00, ":is() with a single selector matches");
        return ok;
    }

    bool check_dynamic_pseudo_class(grid_test_container& container)
    {
        const litehtml::document::ptr doc = litehtml::document::createFromString("<style>"
                                                                                 ".h { color: #000000 }"
                                                                                 ".h:hover { color: #ff0000 }"
                                                                                 "</style>"
                                                                                 "<div class=h>text</div>",
                                                                                 &container);
        const auto                    el  = doc->root()->select_one(".h");
        if(!check(el != nullptr, "the hovered element exists"))
        {
            return false;
        }

        bool ok = check_color(doc, ".h", 0x000000, "without the pseudo-class the base rule applies");

        el->set_pseudo_class(litehtml::_hover_, true);
        el->refresh_styles(false);
        el->compute_styles(false);
        ok &= check_color(doc, ".h", 0xff0000, "the hover rule applies after the pseudo-class is set");

        el->set_pseudo_class(litehtml::_hover_, false);
        el->refresh_styles(false);
        el->compute_styles(false);
        ok &= check_color(doc, ".h", 0x000000, "the hover rule is removed again");
        return ok;
    }

    bool check_details_open_attribute(grid_test_container& container)
    {
        const litehtml::document::ptr doc = litehtml::document::createFromString(
            "<style>"
            "details { color: #000000 }"
            "[open] { color: #ff0000 }"
            "</style>"
            "<details id=d><summary>x</summary></details>",
            &container);
        const auto                    d = doc->root()->select_one("#d");
        if(!check(d != nullptr, "the details element exists"))
        {
            return false;
        }

        bool ok = check_color(doc, "#d", 0x000000, "details is closed initially");

        d->set_attr("open", "");
        ok &= check(d->requires_styles_update(), "setting details open should invalidate [open] selectors");
        d->refresh_styles(false);
        d->compute_styles(false);
        ok &= check_color(doc, "#d", 0xff0000, "[open] applies after details opens");

        d->remove_attr("open");
        ok &= check(d->requires_styles_update(), "removing details open should invalidate [open] selectors");
        d->refresh_styles(false);
        d->compute_styles(false);
        ok &= check_color(doc, "#d", 0x000000, "[open] is removed after details closes");
        return ok;
    }

    bool check_attribute_matchers(grid_test_container& container)
    {
        bool                          ok  = true;
        const litehtml::document::ptr doc = litehtml::document::createFromString(
            "<style>"
            "[data-eq=abc] { color: #ff0000 }"
            "[data-word~=two] { color: #00ff00 }"
            "[data-prefix^=ab] { color: #0000ff }"
            "[data-suffix$=yz] { color: #00ffff }"
            "[data-part*=mid] { color: #ff00ff }"
            "[lang|=en] { color: #123456 }"
            "[data-case=ABC i] { color: #654321 }"
            "</style>"
            "<p id=eq data-eq=abc></p>"
            "<p id=word data-word=\"one two three\"></p>"
            "<p id=prefix data-prefix=abcd></p>"
            "<p id=suffix data-suffix=xyz></p>"
            "<p id=part data-part=amidst></p>"
            "<p id=lang lang=en-US></p>"
            "<p id=case data-case=abc></p>"
            "<p id=none data-eq=xyz data-word=nope data-prefix=cd data-suffix=xy data-part=nope-part></p>",
            &container);
        ok &= check_color(doc, "#eq", 0xff0000, "the = matcher matches");
        ok &= check_color(doc, "#word", 0x00ff00, "the ~= matcher matches a whole word");
        ok &= check_color(doc, "#prefix", 0x0000ff, "the ^= matcher matches");
        ok &= check_color(doc, "#suffix", 0x00ffff, "the $= matcher matches");
        ok &= check_color(doc, "#part", 0xff00ff, "the *= matcher matches");
        ok &= check_color(doc, "#lang", 0x123456, "the |= matcher matches the language prefix");
        ok &= check_color(doc, "#case", 0x654321, "the i modifier makes the match case-insensitive");
        ok &= check_color(doc, "#none", 0x000000, "selectors with a non-matching value do not apply");
        return ok;
    }

    bool check_generated_content(grid_test_container& container)
    {
        const litehtml::document::ptr doc = litehtml::document::createFromString("<style>"
                                                                                 ".gen::before { content: \"B\" }"
                                                                                 ".gen{ font-size: 16px }"
                                                                                 "*::after { color: #ff0000 }"
                                                                                 "</style>"
                                                                                 "<p class=gen>text</p>"
                                                                                 "<p class=plain>other</p>",
                                                                                 &container);

        bool       ok         = true;
        const auto gen        = doc->root()->select_one(".gen");
        bool       has_before = false;
        if(gen)
        {
            for(const auto& child : gen->children())
            {
                has_before = has_before || child->tag() == litehtml::__tag_before_;
            }
        }
        ok &= check(has_before, "a ::before rule with content creates the generated element");

        const auto plain = doc->root()->select_one(".plain");
        if(plain)
        {
            bool has_after = false;
            for(const auto& child : plain->children())
            {
                has_after = has_after || child->tag() == litehtml::__tag_after_;
            }
            ok &= check(!has_after, "a universal ::after rule without content does not create an element");
        } else
        {
            ok &= check(false, "the plain element exists");
        }
        return ok;
    }

    bool check_item_display_blockification(grid_test_container& container)
    {
        constexpr const char* table_internal[] = {
            "table-caption", "table-cell", "table-column", "table-column-group",
            "table-footer-group", "table-header-group", "table-row", "table-row-group",
        };

        std::string items;
        for(const char* display : table_internal)
        {
            items += std::string("<div style='display:") + display + "'></div>";
        }

        const litehtml::document::ptr doc = litehtml::document::createFromString(
            "<style>.flex{display:flex}.grid{display:grid}</style>"
            "<div class=flex id=flex>" +
                items + "</div><div class=grid id=grid>" + items + "</div>",
            &container);

        bool       ok = true;
        const auto check_items = [&](const char* selector, const char* message) {
            const auto parent = doc->root()->select_one(selector);
            bool       valid =
                parent && parent->children().size() == sizeof(table_internal) / sizeof(table_internal[0]);
            if(valid)
            {
                for(const auto& child : parent->children())
                {
                    valid = valid && child->css().get_display() == litehtml::display_block;
                }
            }
            ok &= check(valid, message);
        };
        check_items("#flex", "layout-internal table displays should blockify on flex items");
        check_items("#grid", "layout-internal table displays should blockify on grid items");

        const litehtml::document::ptr pseudo_doc = litehtml::document::createFromString(
            "<style>"
            ".flex{display:flex}"
            ".flex::before{content:'b';display:table-row}"
            ".flex::after{content:'a';display:table-cell}"
            ".grid{display:grid}"
            ".grid::before{content:'b';display:table-row-group}"
            ".grid::after{content:'a';display:table-caption}"
            "</style><div class=flex id=flex></div><div class=grid id=grid></div>",
            &container);
        const auto check_pseudos = [&](const char* selector, const char* message) {
            const auto parent = pseudo_doc->root()->select_one(selector);
            bool       valid  = parent && parent->children().size() == 2;
            if(valid)
            {
                for(const auto& child : parent->children())
                {
                    valid = valid &&
                            (child->tag() == litehtml::__tag_before_ || child->tag() == litehtml::__tag_after_) &&
                            child->css().get_display() == litehtml::display_block;
                }
            }
            ok &= check(valid, message);
        };
        check_pseudos("#flex", "generated flex pseudo-elements should blockify layout-internal displays");
        check_pseudos("#grid", "generated grid pseudo-elements should blockify layout-internal displays");

        const litehtml::document::ptr control_doc = litehtml::document::createFromString(
            "<style>.flex{display:flex}.grid{display:grid}</style>"
            "<div class=flex>"
            "<div id=table style='display:table'></div>"
            "<div id=inline-table style='display:inline-table'></div>"
            "<div id=none style='display:none'></div>"
            "<div id=contents style='display:contents'></div>"
            "</div>"
            "<div class=grid>"
            "<div id=inline-flex style='display:inline-flex'></div>"
            "<div id=inline-grid style='display:inline-grid'></div>"
            "</div>",
            &container);
        const auto table        = control_doc->root()->select_one("#table");
        const auto inline_table = control_doc->root()->select_one("#inline-table");
        const auto none         = control_doc->root()->select_one("#none");
        const auto contents     = control_doc->root()->select_one("#contents");
        const auto inline_flex  = control_doc->root()->select_one("#inline-flex");
        const auto inline_grid  = control_doc->root()->select_one("#inline-grid");
        ok &= check(table && table->css().get_display() == litehtml::display_table &&
                        inline_table && inline_table->css().get_display() == litehtml::display_table &&
                        none && none->css().get_display() == litehtml::display_none &&
                        contents && contents->css().get_display() == litehtml::display_contents &&
                        inline_flex && inline_flex->css().get_display() == litehtml::display_flex &&
                        inline_grid && inline_grid->css().get_display() == litehtml::display_grid,
                    "blockification should preserve table and no-box displays and map inline-level containers");
        return ok;
    }

    bool check_css_nesting(grid_test_container& container)
    {
        bool ok = true;

        // Basic child combinator, nested chains, descendant combinator and selector lists.
        {
            const litehtml::document::ptr doc =
                litehtml::document::createFromString("<style>"
                                                     ".one, .two {"
                                                     "  & > p, & > span { color: #123456 }"
                                                     "  & > ul {"
                                                     "    & > li {"
                                                     "      & a { color: #00ffff }"
                                                     "    }"
                                                     "  }"
                                                     "}"
                                                     "</style>"
                                                     "<div class=one><p id=p1>a</p><span id=s1>b</span>"
                                                     "<ul><li><a id=link1>c</a></li></ul></div>"
                                                     "<div class=two><p id=p2>d</p><span id=s2>e</span>"
                                                     "<ul><li><a id=link2>f</a></li></ul></div>"
                                                     "<div class=three><p id=p3>g</p></div>",
                                                     &container);
            ok &= check_color(doc, "#p1", 0x123456, "nested & > p applies to the first parent selector");
            ok &= check_color(doc, "#s1", 0x123456, "nested selector list applies to a sibling child");
            ok &= check_color(doc, "#p2", 0x123456, "nested & > p applies to the second parent selector");
            ok &= check_color(doc, "#s2", 0x123456, "nested selector list applies in the second parent");
            ok &= check_color(doc, "#link1", 0x00ffff, "nested chain & > ul { & > li { & a } } applies");
            ok &= check_color(doc, "#link2", 0x00ffff, "nested chain applies for the second parent selector");
            ok &= check_color(doc, "#p3", 0x000000, "unmatched parent does not apply nested rules");
        }

        // Pseudo-classes, pseudo-elements, specificity/source order and invalid nested rules.
        {
            const litehtml::document::ptr doc =
                litehtml::document::createFromString("<style>"
                                                     "p.target { color: #0000ff }"
                                                     "#later { color: #000000 }"
                                                     ".box {"
                                                     "  color: #00ff00;"
                                                     "  & > > p { color: #000000 }"
                                                     "  & > p { color: #ff0000 }"
                                                     "  &:first-child { color: #abcdef }"
                                                     "  &::after { content: \"X\"; color: #ff00ff }"
                                                     "}"
                                                     "</style>"
                                                     "<div class=box><p id=target class=target>a</p></div>"
                                                     "<div class=box id=second><p id=other>b</p></div>",
                                                     &container);
            ok &= check_color(doc, "#target", 0xff0000,
                              "a valid nested rule applies after an invalid one and wins by specificity/order");
            ok &= check_color(doc, "#other", 0xff0000, "nested & > p applies to all matching children");

            ok &= check_color(doc, ".box", 0xabcdef, "nested &:first-child matches the first .box");
            ok &= check_color(doc, "#second", 0x00ff00, "nested &:first-child does not match the second .box");

            const auto second = doc->root()->select_one("#second");
            if(second)
            {

                bool has_after = false;
                for(const auto& child : second->children())
                {
                    has_after = has_after || child->tag() == litehtml::__tag_after_;
                }
                ok &= check(has_after, "nested &::after creates the generated element");
            } else
            {
                ok &= check(false, "the second .box exists");
            }
        }

        // Nested rule inside @media screen.
        {
            const litehtml::document::ptr doc =
                litehtml::document::createFromString("<style>"
                                                     "@media screen {"
                                                     "  .media {"
                                                     "    & > p { color: #654321 }"
                                                     "  }"
                                                     "}"
                                                     "</style>"
                                                     "<div class=media><p id=media-p>a</p></div>",
                                                     &container);
            ok &= check_color(doc, "#media-p", 0x654321, "nested rule inside @media screen applies");
        }

        return ok;
    }

    bool check_implicit_css_nesting(grid_test_container& container)
    {
        bool ok = true;

        // Arch navbar shape: a bare nested selector followed by explicit nested rules.
        {
            const litehtml::document::ptr doc = litehtml::document::createFromString(
                "<style>"
                "#archnavbar {"
                "  --archnavbar-logo-width: 190px;"
                "  #logo { width: var(--archnavbar-logo-width); height: 40px; float: left; background-color: #08c; }"
                "  & #archnavbarlist li a { color: #999999; font-weight: bold; }"
                "  & ul { display: block; list-style: none; margin: 0; padding: 0; text-align: right; font-size: 0;"
                "    & li { display: inline-block; font-size: 14px; padding-top: 14px; }"
                "  }"
                "}"
                "</style>"
                "<div id=archnavbar>"
                "<div id=logo><a id=logo-link href=#>Arch Linux</a></div>"
                "<ul id=archnavbarlist><li id=nav-home><a id=nav-home-link href=#>Home</a></li>"
                "<li id=nav-packages><a id=nav-packages-link href=#>Packages</a></li></ul>"
                "</div>",
                &container);
            const auto logo     = doc->root()->select_one("#logo");
            const auto list     = doc->root()->select_one("#archnavbarlist");
            const auto home     = doc->root()->select_one("#nav-home");
            const auto packages = doc->root()->select_one("#nav-packages");

            ok &= check_color(doc, "#nav-home-link", 0x999999,
                              "the rule after the implicit nested #logo rule still applies");
            ok &= check(logo && logo->css().get_float() == litehtml::float_left &&
                            std::abs(logo->css().get_width().calc_percent(0).value() - 190.0f) < 0.001f,
                        "the implicit #logo nested rule applies");
            ok &= check(list && list->css().get_display() == litehtml::display_block &&
                            list->css().get_list_style_type() == litehtml::list_style_type_none &&
                            list->css().get_text_align() == litehtml::text_align_right,
                        "the & ul nested rule applies after the bare nested selector");
            ok &= check(home && packages && home->css().get_display() == litehtml::display_inline_block &&
                            packages->css().get_display() == litehtml::display_inline_block &&
                            home->css().get_font_size() == litehtml::pixel_t{14},
                        "the nested & li rule makes the menu items inline blocks");
            if(home && packages)
            {
                doc->render(800);
                const auto home_box     = home->get_placement();
                const auto package_box  = packages->get_placement();
                ok                     &= check(home_box.y == package_box.y && package_box.x > home_box.x,
                                                "inline-block menu items are laid out horizontally");
            }
        }

        // Implicit descendants, leading combinators, selector lists, specificity, type selectors with pseudo-classes,
        // & in non-leading positions, and invalid-rule recovery.
        {
            const litehtml::document::ptr doc = litehtml::document::createFromString(
                "<style>"
                ".scope {"
                "  .child { color: #112233 }"
                "  p { color: #334455 }"
                "  [data-flag] { color: #445566 }"
                "  #inside-id { color: #223344 }"
                "  > .direct { color: #556677 }"
                "  + .adjacent { color: #667788 }"
                "  ~ .sibling { color: #778899 }"
                "}"
                ".child { color: #ff0000 }"
                ".one, .two { > .a, .b { color: #0a0b0c } }"
                ".card { a:first-child { color: #abcdef } }"
                ".outer { .target & { color: #123abc } }"
                ".invalid-parent { .bad > > .x { color: #ff0000 } .good { color: #00ff00 } }"
                "#empty-nested { color: #000000; { color: #ff0000 } }"
                "</style>"
                "<div id=parent>"
                "  <div class=scope>"
                "    <span id=inside-class class=child>a</span>"
                "    <p id=inside-p>b</p>"
                "    <div id=inside-attr data-flag>c</div>"
                "    <div id=inside-id>d</div>"
                "    <div id=inside-direct class=direct>e</div>"
                "  </div>"
                "  <div id=adjacent class=adjacent>f</div>"
                "  <div id=sibling class=sibling>g</div>"
                "</div>"
                "<div class=outside>"
                "  <span id=outside-class class=child>h</span>"
                "  <p id=outside-p>i</p>"
                "  <div id=outside-attr data-flag>j</div>"
                "  <div id=outside-direct class=direct>k</div>"
                "</div>"
                "<div class=one><p id=list-direct class=a>l</p><div><p id=list-desc class=b>m</p></div></div>"
                "<div class=two><p id=list-direct-two class=a>n</p><p id=list-desc-two class=b>o</p></div>"
                "<div class=three><p id=list-control class=a>p</p></div>"
                "<div class=card><a id=pseudo-link href=#>q</a></div>"
                "<div class=target><div id=nested-outer class=outer>r</div></div>"
                "<div id=outer-control class=outer>s</div>"
                "<div class=invalid-parent><div id=invalid-good class=good>t</div></div>"
                "<div id=empty-nested>u</div>",
                &container);

            ok &= check_color(doc, "#inside-class", 0x112233, "a bare nested class applies to the parent's descendant");
            ok &= check_color(doc, "#outside-class", 0xff0000,
                              "the implicit parent adds specificity and keeps the nested class scoped");
            ok &= check_color(doc, "#inside-p", 0x334455, "a bare nested type selector applies");
            ok &= check_color(doc, "#outside-p", 0x000000, "a bare nested type selector does not escape the parent");
            ok &= check_color(doc, "#inside-attr", 0x445566, "a bare nested attribute selector applies");
            ok &= check_color(doc, "#outside-attr", 0x000000,
                              "a bare nested attribute selector does not escape the parent");
            ok &= check_color(doc, "#inside-id", 0x223344, "a bare nested id selector applies");
            ok &= check_color(doc, "#inside-direct", 0x556677, "a nested child combinator applies");
            ok &= check_color(doc, "#outside-direct", 0x000000,
                              "a nested child combinator does not match outside the parent");
            ok &= check_color(doc, "#adjacent", 0x667788, "a nested adjacent sibling combinator applies");
            ok &= check_color(doc, "#sibling", 0x778899, "a nested general sibling combinator applies");
            ok &= check_color(doc, "#list-direct", 0x0a0b0c, "the first parent selector list item applies");
            ok &= check_color(doc, "#list-desc", 0x0a0b0c, "the nested descendant in the selector list applies");
            ok &= check_color(doc, "#list-direct-two", 0x0a0b0c, "the second parent selector list item applies");
            ok &= check_color(doc, "#list-desc-two", 0x0a0b0c,
                              "the nested descendant applies in the second parent selector");
            ok &= check_color(doc, "#list-control", 0x000000, "the selector list is scoped to its parents");
            ok &= check_color(doc, "#pseudo-link", 0xabcdef,
                              "a nested type selector with a pseudo-class falls back from declaration parsing");
            ok &= check_color(doc, "#nested-outer", 0x123abc,
                              "a nested selector with & after another selector keeps its explicit placement");
            ok &= check_color(doc, "#outer-control", 0x000000,
                              "a non-leading & selector does not get an implicit descendant prefix");
            ok &= check_color(doc, "#invalid-good", 0x00ff00,
                              "an invalid implicit nested rule does not drop the following nested rule");
            ok &= check_color(doc, "#empty-nested", 0x000000,
                              "an empty nested rule prelude is ignored instead of matching the parent");
        }

        // A function containing & is still recognized as a nesting selector and is not implicitly prefixed.
        {
            const litehtml::document::ptr doc =
                litehtml::document::createFromString("<style>"
                                                     ".parent { color: #000000; :not(&) { color: #123456 } }"
                                                     "</style>"
                                                     "<div id=parent class=parent><span id=child>a</span></div>"
                                                     "<span id=outside-not>b</span>",
                                                     &container);
            ok &= check_color(doc, "#child", 0x123456, ":not(&) expands inside its function argument");
            ok &= check_color(doc, "#outside-not", 0x123456,
                              ":not(&) is not implicitly prefixed with the parent selector");
            ok &= check_color(doc, "#parent", 0x000000, ":not(&) still excludes the parent element");
        }

        return ok;
    }

    bool check_preparsed_stylesheets(grid_test_container& container)
    {
        auto master = std::make_shared<litehtml::css>();
        master->set_cascade_scope(litehtml::cascade_scope_user_agent);
        master->parse_css_stylesheet(std::string(litehtml::master_css), "", nullptr);
        master->sort_selectors();
        const size_t master_count = master->selectors().size();

        auto user = std::make_shared<litehtml::css>();
        user->set_cascade_scope(litehtml::cascade_scope_user);
        user->parse_css_stylesheet(std::string("p.u { color: #123456; }"), "", nullptr);
        user->sort_selectors();

        // Reuse the same pre-parsed master and user stylesheets across standards mode and quirks mode.
        const auto doc_std = litehtml::document::createFromString(
            "<!DOCTYPE html><html><body style='font-size:32px'><table><tr><td id=c>x</td></tr></table>"
            "<p class=u id=u>y</p></body></html>",
            &container, master, user);
        const auto doc_quirks = litehtml::document::createFromString(
            "<html><body style='font-size:32px'><table><tr><td id=c>x</td></tr></table>"
            "<p class=u id=u>y</p></body></html>",
            &container, master, user);

        bool ok = true;
        ok &= check(master->selectors().size() == master_count,
                    "pre-parsed master_css is not mutated by quirks-mode documents");
        ok &= check_color(doc_std, "#u", 0x123456, "pre-parsed user_css applies in standards mode");
        ok &= check_color(doc_quirks, "#u", 0x123456, "pre-parsed user_css applies in quirks mode");

        const auto td_std    = doc_std->root()->select_one("#c");
        const auto td_quirks = doc_quirks->root()->select_one("#c");
        ok &= check(td_std && td_std->css().get_font_size() == litehtml::pixel_t{32},
                    "standards mode table inherits 32px font-size with pre-parsed master_css");
        ok &= check(td_quirks && td_quirks->css().get_font_size() == litehtml::pixel_t{16},
                    "quirks mode table resets font-size to medium (16px) via pre-parsed quirks_css");
        return ok;
    }
} // namespace

int main()
{
    grid_test_container container;
    bool                ok = true;

    ok &= check_selector_kinds(container);
    ok &= check_cascade_order_across_buckets(container);
    ok &= check_combinators(container);
    ok &= check_is_where(container);
    ok &= check_dynamic_pseudo_class(container);
    ok &= check_details_open_attribute(container);
    ok &= check_attribute_matchers(container);
    ok &= check_generated_content(container);
    ok &= check_item_display_blockification(container);
    ok &= check_css_nesting(container);
    ok &= check_implicit_css_nesting(container);
    ok &= check_preparsed_stylesheets(container);

    if(!ok)
    {
        std::cerr << "style match tests failed\n";
        return 1;
    }
    std::cout << "style match tests passed\n";
    return 0;
}
