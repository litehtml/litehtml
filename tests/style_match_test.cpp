#include "litehtml/document.h"
#include "litehtml/element.h"
#include "grid_test_container.h"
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
    ok &= check_attribute_matchers(container);
    ok &= check_generated_content(container);
    ok &= check_css_nesting(container);
    ok &= check_preparsed_stylesheets(container);

    if(!ok)
    {
        std::cerr << "style match tests failed\n";
        return 1;
    }
    std::cout << "style match tests passed\n";
    return 0;
}
