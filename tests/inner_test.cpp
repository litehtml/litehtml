#include "litehtml/document.h"
#include "litehtml/element.h"
#include "litehtml/style.h"
#include "grid_test_container.h"
#include <algorithm>
#include <cmath>
#include <cctype>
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

    // Applies text-transform like a real container would.
    class inner_test_container : public grid_test_container
    {
      public:
        void transform_text(std::string& text, litehtml::text_transform tt) override
        {
            switch(tt)
            {
            case litehtml::text_transform_uppercase:
                for(char& ch : text)
                {
                    ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
                }
                break;
            case litehtml::text_transform_lowercase:
                for(char& ch : text)
                {
                    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                }
                break;
            case litehtml::text_transform_capitalize:
                {
                    bool word_start = true;
                    for(char& ch : text)
                    {
                        if(std::isspace(static_cast<unsigned char>(ch)))
                        {
                            word_start = true;
                        } else
                        {
                            if(word_start)
                            {
                                ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
                            }
                            word_start = false;
                        }
                    }
                    break;
                }
            default:
                break;
            }
        }
    };

    std::string inner_text(const litehtml::document::ptr& doc, const char* selector)
    {
        const auto el = doc->root()->select_one(selector);
        return el ? el->get_inner_text() : std::string("<missing element>");
    }

    // Records every string passed to text_width() so tests can assert which text was measured.
    class counting_text_container : public inner_test_container
    {
      public:
        std::vector<std::string> measured;

        litehtml::pixel_t text_width(const char* text, litehtml::uint_ptr font) override
        {
            measured.emplace_back(text);
            return inner_test_container::text_width(text, font);
        }
    };

    bool measured_text(const counting_text_container& container, const char* text)
    {
        return std::find(container.measured.begin(), container.measured.end(), text) != container.measured.end();
    }

    litehtml::document::ptr make_document(inner_test_container& container, const char* html)
    {
        return litehtml::document::createFromString(html, &container);
    }
} // namespace

int main()
{
    using namespace litehtml;
    bool ok = true;

    // The tagged case: white space collapsing, inline content and <br>. get_inner_text() lays the
    // document out itself, so no document::render() call is needed.
    {
        inner_test_container container;
        const auto           doc =
            make_document(container, "<!DOCTYPE html><html><body>"
                                     "<h1 id=\"t1\">\n"
                                     "Lorem ipsum dolor             sit amet<a href=\"#\">consectetur</a>\n"
                                     "adipisicing elit.<br>\n"
                                     "Facere enim temporibus quis quae.\n"
                                     "</h1></body></html>");
        const auto text  = inner_text(doc, "#t1");
        ok              &= check(text == "Lorem ipsum dolor sit ametconsectetur adipisicing elit.\n"
                                         "Facere enim temporibus quis quae.",
                                 "h1 inner text is wrong: " + text);
    }

    // Leading and trailing collapsible white space is removed.
    {
        inner_test_container container;
        const auto           doc   = make_document(container, "<!DOCTYPE html><div id=\"t\">  hello   world  </div>");
        const auto           text  = inner_text(doc, "#t");
        ok                        &= check(text == "hello world", "white space collapsing is wrong: " + text);
    }

    // display:none and visibility:hidden content is not rendered.
    {
        inner_test_container container;
        const auto doc   = make_document(container, "<!DOCTYPE html><div id=\"t\">visible "
                                                    "<span style=\"display:none\">hidden</span>"
                                                    "<span style=\"visibility:hidden\">secret</span>text</div>");
        const auto text  = inner_text(doc, "#t");
        ok              &= check(text == "visible text", "display/visibility is wrong: " + text);
    }
    // A visibility:visible descendant of a hidden element is still rendered.
    {
        inner_test_container container;
        const auto           doc =
            make_document(container, "<!DOCTYPE html><div id=\"t\"><span style=\"visibility:hidden\">hidden"
                                     "<span style=\"visibility:visible\">shown</span></span>tail</div>");
        const auto text  = inner_text(doc, "#t");
        ok              &= check(text == "showntail", "visibility:visible descendant is wrong: " + text);
    }
    // Text inside a display:none subtree is not measured during style computation.
    {
        counting_text_container container;
        const auto              doc = make_document(
            container,
            "<!DOCTYPE html><div id=\"t\"><span style=\"display:none\">hidden text</span>visible text</div>");
        const auto text = inner_text(doc, "#t");
        ok &= check(text == "visible text", "display:none text leaked into inner text: " + text);
        // Text nodes are split at white space, so "hidden text" is measured as "hidden", " " and "text".
        ok &= check(!measured_text(container, "hidden"), "text in a display:none subtree should not be measured");
        ok &= check(measured_text(container, "visible") && measured_text(container, "text"),
                    "visible text should be measured");
    }
    // The background/mask early-outs must keep the values that are still used.
    {
        inner_test_container container;
        const auto doc = make_document(
            container,
            "<!DOCTYPE html><div id=\"clip\" style=\"background-color:red;background-clip:content-box\">x</div>"
            "<div id=\"image\" style=\"background-image:url(bg.png);background-position:10px 20px\">x</div>"
            "<div id=\"mask\" style=\"mask-image:url(mask.png);mask-position:10px 20px\">x</div>"
            "<div id=\"inherit-parent\" style=\"background-repeat:repeat-x\">"
            "<div id=\"inherit-child\" style=\"background-image:url(bg.png);background-repeat:inherit\">x</div>"
            "</div>");
        const auto clip         = doc->root()->select_one("#clip");
        const auto image        = doc->root()->select_one("#image");
        const auto mask         = doc->root()->select_one("#mask");
        const auto inherit_child = doc->root()->select_one("#inherit-child");
        ok &= check(clip && image && mask && inherit_child, "background/mask test elements should exist");
        if(clip && image && mask && inherit_child)
        {
            const auto& bg_clip = clip->css().get_bg().m_clip;
            ok &= check(bg_clip.size() == 1 && bg_clip.front() == background_box_content,
                        "background-clip should be computed for a color-only background");
            const auto& positions_x = image->css().get_bg().m_position_x;
            const auto& positions_y = image->css().get_bg().m_position_y;
            ok &= check(positions_x.size() == 1 && positions_y.size() == 1 &&
                            std::abs(positions_x.front().val() - 10.0f) < 0.001f &&
                            std::abs(positions_y.front().val() - 20.0f) < 0.001f,
                        "background position should be computed when an image layer exists");
            const auto& mask_x = mask->css().get_mask().m_position_x;
            const auto& mask_y = mask->css().get_mask().m_position_y;
            ok &= check(mask_x.size() == 1 && mask_y.size() == 1 &&
                            std::abs(mask_x.front().val() - 10.0f) < 0.001f &&
                            std::abs(mask_y.front().val() - 20.0f) < 0.001f,
                        "mask position should be computed when a mask layer exists");
            const auto& inherited_repeat = inherit_child->css().get_bg().m_repeat;
            ok &= check(inherited_repeat.size() == 1 && inherited_repeat.front() == background_repeat_repeat_x,
                        "background-repeat: inherit should use the parent's computed value");
        }
    }
    // CSS-wide initial/unset reset the non-inherited button background color.
    {
        inner_test_container container;
        const auto doc = make_document(
            container,
            "<!DOCTYPE html><style>button{background-color:#efefef}"
            ".initial{background-color:initial}.unset{background-color:unset}"
            ".inherited{background-color:inherit}</style>"
            "<button id=\"initial\" class=\"initial\">initial</button>"
            "<button id=\"unset\" class=\"unset\">unset</button>"
            "<div id=\"inherit-parent\" style=\"background-color:#123456\">"
            "<button id=\"inherited\" class=\"inherited\">inherit</button></div>");
        const auto initial   = doc->root()->select_one("#initial");
        const auto unset     = doc->root()->select_one("#unset");
        const auto inherited = doc->root()->select_one("#inherited");
        ok &= check(initial && unset && inherited, "background-color initial/unset test elements should exist");
        if(initial && unset && inherited)
        {
            ok &= check(initial->css().get_bg().m_color == web_color::transparent,
                        "background-color: initial should reset a button background to transparent");
            ok &= check(unset->css().get_bg().m_color == web_color::transparent,
                        "background-color: unset should reset a button background to transparent");
            ok &= check(inherited->css().get_bg().m_color == web_color(0x12, 0x34, 0x56),
                        "background-color: inherit should continue to use the parent color");
        }
    }
    // CSS-wide initial/unset apply to every property, including shorthands not handled by a
    // property-specific parser.
    {
        style declarations;
        declarations.add("flex-basis:220px;flex-basis:unset;margin:8px;margin:initial;"
                         "text-decoration:unset;border-radius:10px;border-radius:unset;"
                         "background-position:center;background-position:unset");
        ok &= check(declarations.get_property(_flex_basis_).is<unset_value>(),
                    "flex-basis: unset should store an unset marker");
        ok &= check(declarations.get_property(_margin_top_).is<initial_value>(),
                    "margin: initial should expand initial markers to every side");
        ok &= check(declarations.get_property(_text_decoration_line_).is<unset_value>() &&
                        declarations.get_property(_text_decoration_color_).is<unset_value>() &&
                        declarations.get_property(_text_decoration_style_).is<unset_value>() &&
                        declarations.get_property(_text_decoration_thickness_).is<unset_value>(),
                    "text-decoration: unset should reset every text-decoration longhand");
        ok &= check(declarations.get_property(_border_top_left_radius_x_).is<unset_value>() &&
                        declarations.get_property(_border_bottom_right_radius_y_).is<unset_value>(),
                    "border-radius: unset should reset both radius axes");
        ok &= check(declarations.get_property(_background_position_x_).is<unset_value>() &&
                        declarations.get_property(_background_position_y_).is<unset_value>(),
                    "background-position: unset should reset both position axes");
    }
    // CSS 2.1 18.4: hidden is not a legal outline-style value, for either the longhand or the
    // outline shorthand, so the invalid declaration must be ignored by the cascade.
    {
        inner_test_container container;
        const auto doc = make_document(
            container,
            "<!DOCTYPE html><style>"
            "#solid-hidden{outline:15px solid green;outline-style:hidden}"
            "#hidden-only{outline-width:15px;outline-color:green;outline-style:hidden}"
            "#shorthand-hidden{outline:15px solid green;outline:15px hidden red}"
            "#important-hidden{outline:15px solid green;outline-style:hidden!important}"
            "#solid-control{outline:15px solid green}"
            "#auto-control{outline-style:auto}"
            "#border-hidden{border-style:hidden}"
            "</style>"
            "<div id=\"solid-hidden\"></div><div id=\"hidden-only\"></div>"
            "<div id=\"shorthand-hidden\"></div><div id=\"important-hidden\"></div>"
            "<div id=\"solid-control\"></div><div id=\"auto-control\"></div>"
            "<div id=\"border-hidden\"></div>");
        const auto solid_hidden      = doc->root()->select_one("#solid-hidden");
        const auto hidden_only       = doc->root()->select_one("#hidden-only");
        const auto shorthand_hidden  = doc->root()->select_one("#shorthand-hidden");
        const auto important_hidden  = doc->root()->select_one("#important-hidden");
        const auto solid_control     = doc->root()->select_one("#solid-control");
        const auto auto_control      = doc->root()->select_one("#auto-control");
        const auto border_hidden     = doc->root()->select_one("#border-hidden");
        ok &= check(solid_hidden && hidden_only && shorthand_hidden && important_hidden && solid_control &&
                        auto_control && border_hidden,
                    "outline-style hidden test elements should exist");
        if(solid_hidden && hidden_only && shorthand_hidden && important_hidden && solid_control && auto_control &&
           border_hidden)
        {
            const auto& outline      = solid_hidden->css().get_outline();
            const auto& shorthand    = shorthand_hidden->css().get_outline();
            const auto& important    = important_hidden->css().get_outline();
            const auto& control      = solid_control->css().get_outline();
            const auto& only_hidden  = hidden_only->css().get_outline();
            ok &= check(outline.style == border_style_solid && solid_hidden->css().outline_extent() == 15_px &&
                            outline.color == web_color(0, 128, 0),
                        "outline-style: hidden must not override a preceding solid outline");
            ok &= check(shorthand.style == border_style_solid &&
                            shorthand_hidden->css().outline_extent() == 15_px &&
                            shorthand.color == web_color(0, 128, 0),
                        "an outline shorthand containing hidden must be ignored without resetting earlier values");
            ok &= check(important.style == border_style_solid && important_hidden->css().outline_extent() == 15_px,
                        "an invalid outline-style: hidden !important declaration must be ignored");
            ok &= check(only_hidden.style == border_style_none && hidden_only->css().outline_extent() == 0_px,
                        "outline-style: hidden alone must leave the initial none style");
            ok &= check(control.style == border_style_solid && solid_control->css().outline_extent() == 15_px,
                        "the valid solid outline control must still parse");
            ok &= check(auto_control->css().get_outline().style == border_style_auto,
                        "outline-style: auto must remain valid");
            ok &= check(border_hidden->css().get_borders().left.style == border_style_hidden,
                        "border-style: hidden must remain valid");
        }
    }
    // Huge border radii clamp against the shorter box axis. The scale ratio must be compared as
    // raw floats: pixel_t's comparison tolerance treats tiny ratios as equal and would scale the
    // radius by the width ratio only (a 2147483647px radius on a 480x58 box became 240px tall).
    {
        const auto clamp_all = [](float radius, pixel_t width, pixel_t height) {
            const css_length  value(radius, css_units_px);
            css_border_radius css_radius;
            css_radius.top_left_x     = value;
            css_radius.top_left_y     = value;
            css_radius.top_right_x    = value;
            css_radius.top_right_y    = value;
            css_radius.bottom_right_x = value;
            css_radius.bottom_right_y = value;
            css_radius.bottom_left_x  = value;
            css_radius.bottom_left_y  = value;
            return css_radius.calc_percents(width, height);
        };
        const auto has_uniform_radius = [](const border_radiuses& r, pixel_t x, pixel_t y) {
            return r.top_left_x == x && r.top_left_y == y && r.top_right_x == x && r.top_right_y == y &&
                   r.bottom_right_x == x && r.bottom_right_y == y && r.bottom_left_x == x && r.bottom_left_y == y;
        };
        ok &= check(has_uniform_radius(clamp_all(2147483647.0f, 480_px, 58_px), 29_px, 29_px),
                    "rounded-full on a wide box should clamp to half its height");
        ok &= check(has_uniform_radius(clamp_all(2147483647.0f, 58_px, 480_px), 29_px, 29_px),
                    "rounded-full on a tall box should clamp to half its width");
        ok &= check(has_uniform_radius(clamp_all(2147483647.0f, 100_px, 100_px), 50_px, 50_px),
                    "rounded-full on a square box should stay circular");
        ok &= check(has_uniform_radius(clamp_all(16777215.0f, 480_px, 58_px), 29_px, 29_px),
                    "calc(infinity * 1px) censored radius should clamp to half the height");
        ok &= check(has_uniform_radius(clamp_all(30.0f, 480_px, 60_px), 30_px, 30_px),
                    "a radius that fits in the box should not be clamped");

        css_border_radius one_corner;
        one_corner.top_left_x = one_corner.top_left_y = css_length(2147483647.0f, css_units_px);
        const auto one_clamped                        = one_corner.calc_percents(480_px, 58_px);
        ok &= check(one_clamped.top_left_x == 29_px && one_clamped.top_left_y == 29_px &&
                        one_clamped.top_right_x == 0_px && one_clamped.top_right_y == 0_px &&
                        one_clamped.bottom_right_x == 0_px && one_clamped.bottom_right_y == 0_px &&
                        one_clamped.bottom_left_x == 0_px && one_clamped.bottom_left_y == 0_px,
                    "a single huge corner should clamp without dividing by a zero radius");
    }
    {
        inner_test_container container;
        const auto doc = make_document(
            container,
            "<!DOCTYPE html><style>"
            ".row{display:flex;width:400px}"
            ".parent{color:#ff0000}"
            ".color-unset{color:unset}.color-initial{color:initial}"
            ".item{flex:1 0 50px}.item.unset{flex:unset}"
            ".box{width:120px;max-width:40px;margin:12px}"
            ".box.unset{width:unset;max-width:unset;margin:unset}"
            ".box.initial{width:initial;max-width:initial;margin:initial}"
            "</style>"
            "<div class=\"parent\"><div id=\"color-unset\" class=\"color-unset\"></div>"
            "<div id=\"color-initial\" class=\"color-initial\"></div></div>"
            "<div class=\"row\"><div id=\"flex-unset\" class=\"item unset\"></div></div>"
            "<div id=\"box-unset\" class=\"box unset\"></div>"
            "<div id=\"box-initial\" class=\"box initial\"></div>");
        const auto color_unset  = doc->root()->select_one("#color-unset");
        const auto color_initial = doc->root()->select_one("#color-initial");
        const auto flex_unset   = doc->root()->select_one("#flex-unset");
        const auto box_unset    = doc->root()->select_one("#box-unset");
        const auto box_initial  = doc->root()->select_one("#box-initial");
        ok &= check(color_unset && color_initial && flex_unset && box_unset && box_initial,
                    "CSS-wide keyword test elements should exist");
        if(color_unset && color_initial && flex_unset && box_unset && box_initial)
        {
            ok &= check(color_unset->css().get_color() == web_color(0xff, 0, 0),
                        "color: unset should inherit the parent's color");
            ok &= check(color_initial->css().get_color() == web_color::black,
                        "color: initial should reset to the initial black color");
            ok &= check(flex_unset->css().get_flex_grow() == 0.0f && flex_unset->css().get_flex_shrink() == 1.0f &&
                            flex_unset->css().get_flex_basis().is_auto_or_none(),
                        "flex: unset should reset grow/shrink/basis to 0/1/auto");
            ok &= check(box_unset->css().get_width().is_auto_or_none() &&
                            box_unset->css().get_max_width().is_auto_or_none() &&
                            box_unset->css().get_margins().left.val() == 0.0f &&
                            box_unset->css().get_margins().top.val() == 0.0f,
                        "unset should reset width, max-width and the margin shorthand to initial values");
            ok &= check(box_initial->css().get_width().is_auto_or_none() &&
                            box_initial->css().get_max_width().is_auto_or_none() &&
                            box_initial->css().get_margins().left.val() == 0.0f &&
                            box_initial->css().get_margins().top.val() == 0.0f,
                        "initial should reset width, max-width and the margin shorthand to initial values");
        }
    }

    // text-transform is applied through the container (rendered text of the nodes).
    {
        inner_test_container container;
        auto doc   = make_document(container,
                                   "<!DOCTYPE html><div id=\"t\" style=\"text-transform:uppercase\">hello world</div>");
        auto text  = inner_text(doc, "#t");
        ok        &= check(text == "HELLO WORLD", "uppercase is wrong: " + text);

        doc   = make_document(container,
                              "<!DOCTYPE html><div id=\"t\" style=\"text-transform:capitalize\">hello world</div>");
        text  = inner_text(doc, "#t");
        ok   &= check(text == "Hello World", "capitalize is wrong: " + text);
    }

    // Block-level boxes and <p> produce the required line breaks.
    {
        inner_test_container container;
        const auto           doc   = make_document(container, "<!DOCTYPE html><div id=\"t\"><div>a</div><div>b</div>"
                                                              "<p>c</p><p>d</p></div>");
        const auto           text  = inner_text(doc, "#t");
        ok                        &= check(text == "a\nb\n\nc\n\nd", "block line breaks are wrong: " + text);
    }

    // <br> produces a newline; white space around it is removed.
    {
        inner_test_container container;
        const auto           doc   = make_document(container, "<!DOCTYPE html><div id=\"t\">a <br> b</div>");
        const auto           text  = inner_text(doc, "#t");
        ok                        &= check(text == "a\nb", "br is wrong: " + text);
    }

    // Table cells are separated by tabs and table rows by newlines.
    {
        inner_test_container container;
        const auto           doc   = make_document(container, "<!DOCTYPE html><div id=\"t\"><table>"
                                                              "<tr><td>a</td><td>b</td></tr>"
                                                              "<tr><td>c</td><td>d</td></tr>"
                                                              "</table></div>");
        const auto           text  = inner_text(doc, "#t");
        ok                        &= check(text == "a\tb\nc\td", "table is wrong: " + text);
    }

    // Atomic inline-level boxes keep the spaces around them even when their content starts or ends
    // with block boxes.
    {
        inner_test_container container;
        auto                 doc = make_document(
            container,
            "<!DOCTYPE html><div id=\"t\">x <span style=\"display:inline-block\"><div>a</div></span> y</div>");
        auto text  = inner_text(doc, "#t");
        ok        &= check(text == "x \na\n y", "inline-block spacing is wrong: " + text);

        doc   = make_document(container, "<!DOCTYPE html><div id=\"t\">x <select><option>a</option></select> y</div>");
        text  = inner_text(doc, "#t");
        ok   &= check(text == "x \na\n y", "select spacing is wrong: " + text);
    }

    // A hidden inline box still occupies line space, so a following space is not at the line start.
    {
        inner_test_container container;
        const auto           doc =
            make_document(container, "<!DOCTYPE html><div id=\"t\"><span style=\"visibility:hidden\">h</span> y</div>");
        const auto text  = inner_text(doc, "#t");
        ok              &= check(text == " y", "hidden inline box spacing is wrong: " + text);
    }

    // display:contents keeps the children rendered.
    {
        inner_test_container container;
        const auto           doc = make_document(
            container, "<!DOCTYPE html><div id=\"t\"><span style=\"display:contents\">a<span>b</span></span>c</div>");
        const auto text  = inner_text(doc, "#t");
        ok              &= check(text == "abc", "display:contents is wrong: " + text);
    }
    {
        inner_test_container container;
        const auto           doc  = make_document(container, "<!DOCTYPE html><span id=\"t\" style=\"display:contents\">"
                                                             "<div>a</div><div>b</div></span>");
        const auto           text = inner_text(doc, "#t");
        ok &= check(text == "a\nb", "display:contents element is wrong: " + text);
    }

    // white-space: pre preserves spaces and segment breaks; pre-line collapses spaces but keeps breaks.
    {
        inner_test_container container;
        auto                 doc   = make_document(container, "<!DOCTYPE html><div id=\"t\"><pre>a  b\nc</pre></div>");
        auto                 text  = inner_text(doc, "#t");
        ok                        &= check(text == "a  b\nc", "pre is wrong: " + text);

        doc =
            make_document(container, "<!DOCTYPE html><div id=\"t\" style=\"white-space:pre-line\">a   b\nc   d</div>");
        text  = inner_text(doc, "#t");
        ok   &= check(text == "a b\nc d", "pre-line is wrong: " + text);
    }

    // A select lists its options like innerText does; other replaced controls do not render descendants.
    {
        inner_test_container container;
        auto                 doc = make_document(
            container, "<!DOCTYPE html><div id=\"t\"><select><option>one</option><option>two</option></select></div>");
        auto text  = inner_text(doc, "#t");
        ok        &= check(text == "one\ntwo", "select is wrong: " + text);

        doc   = make_document(container, "<!DOCTYPE html><div id=\"t\"><textarea>ta</textarea>x</div>");
        text  = inner_text(doc, "#t");
        ok   &= check(text == "x", "textarea is wrong: " + text);

        doc   = make_document(container, "<!DOCTYPE html><div id=\"t\">x <input value=\"v\"> y</div>");
        text  = inner_text(doc, "#t");
        ok   &= check(text == "x  y", "input spacing is wrong: " + text);
    }

    // An element that is not being rendered returns its text content.
    {
        inner_test_container container;
        const auto           doc =
            make_document(container, "<!DOCTYPE html><div id=\"t\" style=\"display:none\">hidden <b>text</b></div>");
        const auto text  = inner_text(doc, "#t");
        ok              &= check(text == "hidden text", "text content fallback is wrong: " + text);
    }
    {
        inner_test_container container;
        const auto           doc =
            make_document(container, "<!DOCTYPE html><div id=\"t\" style=\"visibility:hidden\">secret</div>");
        const auto text  = inner_text(doc, "#t");
        ok              &= check(text.empty(), "hidden element should be empty: " + text);
    }

    // The whole document works too; content of the non-rendered head is left out.
    {
        inner_test_container container;
        const auto           doc   = make_document(container, "<!DOCTYPE html><html><head><title>Title</title></head>"
                                                              "<body><div>a</div><div>b</div></body></html>");
        const auto           text  = doc->root()->get_inner_text();
        ok                        &= check(text == "a\nb", "root inner text is wrong: " + text);
    }

    // A leading UTF-8 BOM is an encoding marker, not document text.
    {
        inner_test_container container;
        const auto           doc  = make_document(container, "\xEF\xBB\xBF<!DOCTYPE html><p id=\"t\">a</p>");
        const auto           text = doc->root()->get_inner_text();
        ok                       &= check(text == "a", "UTF-8 BOM became document text: " + text);
    }

    if(ok)
    {
        std::cout << "All inner tests passed\n";
    }
    return ok ? 0 : 1;
}
