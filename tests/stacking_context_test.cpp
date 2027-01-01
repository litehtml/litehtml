#include "litehtml/document.h"
#include "litehtml/render_item.h"
#include "grid_test_container.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <iterator>
#include <limits>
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

    class click_container : public grid_test_container
    {
      public:
        std::string                                  clicked;
        std::vector<std::string>                     texts;
        std::vector<litehtml::web_color>             fills;
        std::vector<std::vector<litehtml::position>> fill_clips;
        std::vector<std::vector<int>>                fill_clip_depths;
        std::vector<int>                             fill_depths;
        std::vector<float>                           opacity_pushes;
        int                                          opacity_depth = 0;
        std::vector<litehtml::mix_blend_mode>        blend_pushes;
        int                                          blend_depth = 0;
        std::vector<litehtml::transform_matrix>      transform_pushes;
        int                                          transform_depth = 0;
        // Layer and fill calls in order: "blend", "/blend", "opacity", "/opacity", "fill"
        std::vector<std::string> layer_events;
        // Background fill and border/outline draw calls in paint order.
        std::vector<std::string> paint_events;

        void on_anchor_click(const char* url, const litehtml::element::ptr&) override
        {
            clicked = url;
        }
        void draw_text(litehtml::uint_ptr, const char* text, const litehtml::draw_text_opt&) override
        {
            texts.emplace_back(text);
            paint_events.emplace_back("text");
        }
        void draw_solid_fill(litehtml::uint_ptr, const litehtml::background_layer&, const litehtml::web_color& color,
                             const litehtml::clipping* clip) override
        {
            fills.push_back(color);
            fill_depths.push_back(opacity_depth);
            layer_events.emplace_back("fill");
            paint_events.emplace_back("fill");
            fill_clips.emplace_back();
            fill_clip_depths.emplace_back();
            litehtml::clipping::apply(clip, [this](const litehtml::clipping& region) {
                fill_clips.back().push_back(region.pos());
                fill_clip_depths.back().push_back(region.transform_depth());
            });
        }
        void draw_borders(litehtml::uint_ptr, const litehtml::borders&, const litehtml::position&, bool,
                          const litehtml::clipping*) override
        {
            paint_events.emplace_back("border");
        }
        void push_transform(litehtml::uint_ptr, const litehtml::transform_matrix& matrix) override
        {
            transform_pushes.push_back(matrix);
            ++transform_depth;
        }
        void pop_transform(litehtml::uint_ptr) override
        {
            --transform_depth;
        }
        void push_opacity(litehtml::uint_ptr, float opacity) override
        {
            opacity_pushes.push_back(opacity);
            ++opacity_depth;
            layer_events.emplace_back("opacity");
        }
        void pop_opacity(litehtml::uint_ptr) override
        {
            --opacity_depth;
            layer_events.emplace_back("/opacity");
        }
        void push_blend(litehtml::uint_ptr, litehtml::mix_blend_mode mode) override
        {
            blend_pushes.push_back(mode);
            ++blend_depth;
            layer_events.emplace_back("blend");
        }
        void pop_blend(litehtml::uint_ptr) override
        {
            --blend_depth;
            layer_events.emplace_back("/blend");
        }
    };

    void click(const litehtml::document::ptr& doc, litehtml::pixel_t x, litehtml::pixel_t y)
    {
        auto redraw = [](const litehtml::position&) {};
        doc->on_lbutton_down(x, y, x, y, redraw);
        doc->on_lbutton_up(x, y, x, y, redraw);
    }

    std::string hover_id(const litehtml::document::ptr& doc, litehtml::pixel_t x, litehtml::pixel_t y)
    {
        auto redraw = [](const litehtml::position&) {};
        doc->on_mouse_over(x, y, x, y, redraw);
        auto over = doc->get_over_element();
        if(!over)
        {
            return {};
        }
        auto id = over->get_attr("id");
        return id ? id : over->get_tagName();
    }
} // namespace

int main()
{
    using namespace litehtml;
    bool ok = true;

    {
        click_container container;
        auto            doc = document::createFromString(
            "<!doctype html><style>body{margin:0}.page{position:relative;width:80px;height:80px}"
            "a{position:absolute;left:0;top:0;width:40px;height:40px}"
            "#under{z-index:-1;background:#ff0000}#first{z-index:2;background:#00ff00}"
            "#last{z-index:2;background:#0000ff}</style>"
            "<div class=page><div><a id=first href=/first></a></div>"
            "<a id=under href=/under></a><div><a id=last href=/last></a></div></div>",
            &container);
        for(int i = 0; i < 2; ++i)
        {
            doc->render(800);
            container.fills.clear();
            doc->draw(0, 0, 0, nullptr);
            ok &= check(container.fills ==
                            std::vector<web_color>{web_color(255, 0, 0), web_color(0, 255, 0), web_color(0, 0, 255)},
                        "positioned paint order follows z-index and tree order across repeated layouts");
            ok &= check(hover_id(doc, 10, 10) == "last", "later equal-z positioned sibling wins hit-testing");
        }
    }

    {
        click_container container;
        auto            doc = document::createFromString(
            "<!doctype html><style>body{margin:0}.page{position:relative;width:80px;height:80px}"
            ".box{position:absolute;left:0;top:0;width:80px;height:80px}</style>"
            "<div class=page>"
            "<div id=max class=box style='background:#00ff00;z-index:2147483647'></div>"
            "<div id=below class=box style='background:#ff0000;z-index:2147483646'></div>"
            "<div id=low class=box style='background:#0000ff;z-index:100'></div>"
            "<div id=clamped class=box style='z-index:2147483648'></div>"
            "<div id=plus class=box style='z-index:+2147483647'></div>"
            "<div id=neg class=box style='z-index:-2147483646'></div>"
            "<div id=floor class=box style='z-index:-2147483648'></div>"
            "<div id=underflow class=box style='z-index:-2147483649'></div>"
            "<div id=auto class=box style='z-index:auto'></div>"
            "<div id=zero class=box style='z-index:0'></div>"
            "</div>",
            &container);
        doc->render(800);
        container.fills.clear();
        doc->draw(0, 0, 0, nullptr);
        ok &= check(container.fills ==
                        std::vector<web_color>{web_color(0, 0, 255), web_color(255, 0, 0), web_color(0, 255, 0)},
                    "32-bit z-index values preserve exact order above lower z-index boxes");

        const auto max_el       = doc->root()->select_one("#max");
        const auto below_el     = doc->root()->select_one("#below");
        const auto clamped_el   = doc->root()->select_one("#clamped");
        const auto plus_el      = doc->root()->select_one("#plus");
        const auto neg_el       = doc->root()->select_one("#neg");
        const auto floor_el     = doc->root()->select_one("#floor");
        const auto underflow_el = doc->root()->select_one("#underflow");
        const auto auto_el      = doc->root()->select_one("#auto");
        const auto zero_el      = doc->root()->select_one("#zero");
        const auto max_int      = std::numeric_limits<int>::max();
        const auto min_int      = std::numeric_limits<int>::min();
        ok &= check(max_el && max_el->css().get_z_index() == max_int && !max_el->css().z_index_is_auto(),
                    "z-index maximum integer is preserved");
        ok &= check(below_el && below_el->css().get_z_index() == max_int - 1,
                    "z-index maximum integer minus one is preserved");
        ok &= check(clamped_el && clamped_el->css().get_z_index() == max_int,
                    "z-index above the signed 32-bit range clamps to the maximum");
        ok &= check(plus_el && plus_el->css().get_z_index() == max_int,
                    "z-index maximum integer with a plus sign is preserved");
        ok &= check(neg_el && neg_el->css().get_z_index() == -2147483646,
                    "negative z-index near the minimum is preserved");
        ok &= check(floor_el && floor_el->css().get_z_index() == min_int, "z-index minimum integer is preserved");
        ok &= check(underflow_el && underflow_el->css().get_z_index() == min_int,
                    "z-index below the signed 32-bit range clamps to the minimum");
        ok &= check(auto_el && auto_el->css().z_index_is_auto() && auto_el->css().get_z_index() == 0,
                    "z-index auto remains distinct from zero");
        ok &= check(zero_el && !zero_el->css().z_index_is_auto() && zero_el->css().get_z_index() == 0,
                    "z-index zero remains an explicit stacking value");
    }

    for(const auto* layout : {"flex", "grid"})
    {
        click_container container;
        auto            doc = document::createFromString(
            std::string("<!doctype html><style>body{margin:0}.page{position:relative;width:200px;height:100px}"
                        ".layout{display:") +
                layout +
                ";width:200px;height:100px;grid-template-columns:80px;grid-template-rows:100px}"
                ".item{width:80px;height:100px;z-index:1}"
                "a{position:absolute;left:50%;top:10px;width:40px;height:40px}"
                "#inner{z-index:20;background:#ff0000}#sibling{z-index:2;background:#0000ff}</style>"
                "<div class=page><div class=layout><div class=item><div><a id=inner href=/inner></a></div>"
                "</div></div><a id=sibling href=/sibling></a></div>",
            &container);
        const auto inner = doc->root()->select_one("#inner");
        for(const auto mode : {render_all, render_no_fixed, render_fixed_only})
        {
            doc->render(800, mode);
            container.fills.clear();
            doc->draw(0, 0, 0, nullptr);
            ok &= check(inner && inner->get_placement().x == 100_px &&
                            container.fills == std::vector<web_color>{web_color(255, 0, 0), web_color(0, 0, 255)} &&
                            hover_id(doc, 110, 20) == "sibling",
                        std::string("static ") + layout +
                            " stacking context must not replace the positioned containing block");
        }
    }

    for(const auto& wrapper : {
            std::pair{"<div id=outer>",            "</div>"            },
            std::pair{"<table id=outer><caption>", "</caption></table>"},
            std::pair{"<table id=outer><tr><td>",  "</td></tr></table>"}
    })
    {
        for(const auto mode : {render_all, render_no_fixed, render_fixed_only})
        {
            click_container container;
            const auto      doc = document::createFromString(
                std::string("<!doctype html><style>body{margin:0}#outer{margin-top:1000px}"
                            "#target{position:fixed;left:5px;top:5px;width:40px;height:40px;background:red}"
                            "</style>") +
                    wrapper.first + "<div id=target></div>" + wrapper.second,
                &container);
            doc->render(800);
            const auto target  = doc->root()->select_one("#target");
            ok                &= check(target != nullptr, "the positioned traversal test target exists");
            if(!target)
            {
                continue;
            }
            const position clip(0, 0, 100, 100);
            for(const auto value : {element_position_fixed, element_position_static, element_position_fixed})
            {
                target->css().set_position(value);
                doc->render(800, mode);
                container.fills.clear();
                doc->draw(0, 0, 0, &clip);
                const auto expected = value == element_position_fixed ? std::vector<web_color>{web_color(255, 0, 0)}
                                                                      : std::vector<web_color>{};
                ok &= check(container.fills == expected,
                            "positioned branch pruning refreshes in every render mode and preserves fixed "
                            "descendants of offscreen blocks, captions and cells");
            }
        }
    }

    {
        click_container container;
        auto            doc = document::createFromString(
            "<!doctype html><style>body{margin:0}.page{position:relative;width:100px;height:100px}"
            "#wrapper{position:relative;z-index:1;width:80px;height:80px}"
            "a{position:absolute;left:10px;top:10px;width:40px;height:40px}"
            "#inner{z-index:20;background:#ff0000}#sibling{z-index:2;background:#0000ff}</style>"
            "<div class=page><div id=wrapper><a id=inner href=/inner></a></div>"
            "<a id=sibling href=/sibling></a></div>",
            &container);
        const auto wrapper  = doc->root()->select_one("#wrapper");
        const auto inner    = doc->root()->select_one("#inner");
        ok                 &= check(wrapper && inner, "changing stacking-context test elements exist");
        if(wrapper && inner)
        {
            struct state
            {
                element_position position;
                render_type      mode;
            };
            for(const auto current : {
                    state{element_position_relative, render_all       },
                    state{element_position_static,   render_fixed_only},
                    state{element_position_relative, render_fixed_only},
                    state{element_position_static,   render_no_fixed  },
                    state{element_position_relative, render_all       }
            })
            {
                wrapper->css().set_position(current.position);
                doc->render(800, current.mode);
                container.fills.clear();
                doc->draw(0, 0, 0, nullptr);
                const bool confined = current.position == element_position_relative;
                const auto expected = confined ? std::vector<web_color>{web_color(255, 0, 0), web_color(0, 0, 255)}
                                               : std::vector<web_color>{web_color(0, 0, 255), web_color(255, 0, 0)};
                ok &= check(container.fills == expected && inner->get_placement().x == 10_px &&
                                inner->get_placement().y == 10_px &&
                                hover_id(doc, 20, 20) == (confined ? "sibling" : "inner"),
                            "every render mode refreshes changed stacking ownership without changing geometry");
                click(doc, 20, 20);
                ok &= check(container.clicked == (confined ? "/sibling" : "/inner"),
                            "clicks follow refreshed stacking ownership");
            }
        }
    }

    {
        // Links inside position:absolute; z-index:auto containers must remain
        // clickable, even though the positioned descendants are hoisted into the
        // root stacking context.
        click_container container;
        auto            doc = document::createFromString(
            "<style>"
            "body{margin:0;font-size:16px;line-height:20px}"
            ".page{position:relative;height:100px}"
            ".navbar{position:absolute;top:0;left:0;height:22px}"
            ".head{float:left;padding:2px 4px}"
            ".tools{position:absolute;bottom:0;left:0}"
            ".tools a{display:block;padding:4px}"
            "</style>"
            "<div class='page'>"
            "<div class='navbar'><div class='head'><a id='cpp' href='/cpp'>C++</a></div></div>"
            "<div class='tools'><a id='discussion' href='/talk'>Discussion</a></div>"
            "</div>",
            &container);
        doc->render(800);

        ok &= check(hover_id(doc, 6, 4) == "cpp", "absolute navbar link should be the hover target");
        click(doc, 6, 4);
        ok &= check(container.clicked == "/cpp", "absolute navbar link should activate on click");

        container.clicked.clear();
        ok &= check(hover_id(doc, 6, 96) == "discussion", "absolute tools link should be the hover target");
        click(doc, 6, 96);
        ok &= check(container.clicked == "/talk", "absolute tools link should activate on click");
    }

    {
        // A relative z-index:auto wrapper does not create a stacking context, so
        // its absolutely positioned link belongs to the root context and must be
        // reachable behind the wrapper's own box.
        click_container container;
        auto            doc = document::createFromString(
            "<style>"
            "body{margin:0;font-size:16px;line-height:20px}"
            ".page{position:relative;height:100px}"
            ".wrapper{position:relative;z-index:auto;width:80px;height:80px;background:#eee}"
            ".wrapper a{position:absolute;left:10px;top:10px;width:60px;height:20px}"
            "</style>"
            "<div class='page'><div class='wrapper'><a id='inner' href='/inner'>inner</a></div></div>",
            &container);
        doc->render(800);

        ok &=
            check(hover_id(doc, 15, 15) == "inner", "link in relative z-index:auto wrapper should be the hover target");
        click(doc, 15, 15);
        ok &= check(container.clicked == "/inner", "link in relative z-index:auto wrapper should activate on click");
    }

    {
        // A positioned element with a real z-index establishes a stacking
        // context, so a higher-z sibling must win over its positioned child.
        click_container container;
        auto            doc = document::createFromString(
            "<style>"
            "body{margin:0;font-size:16px;line-height:20px}"
            ".page{position:relative;height:100px}"
            ".wrapper{position:relative;z-index:2;width:80px;height:80px;background:#eee}"
            ".wrapper a{position:absolute;left:10px;top:10px;width:40px;height:20px}"
            ".sibling{position:absolute;left:15px;top:15px;width:40px;height:40px;z-index:5}"
            "</style>"
            "<div class='page'><div class='wrapper'><a id='inner' href='/inner'>inner</a></div>"
            "<a id='sibling' class='sibling' href='/sibling'>sibling</a></div>",
            &container);
        doc->render(800);

        ok &= check(hover_id(doc, 20, 20) == "sibling",
                    "higher-z sibling should be the hover target over a stacking-context child");
        click(doc, 20, 20);
        ok &= check(container.clicked == "/sibling", "higher-z sibling should activate on click");
    }

    {
        // A flex item with z-index creates a stacking context and paints above a
        // later flex item it overlaps.
        click_container container;
        auto doc = document::createFromString("<style>"
                                              "body{margin:0;font-size:16px;line-height:20px}"
                                              ".flex{display:flex;width:200px;height:100px}"
                                              ".item1{width:120px;height:100px;z-index:1}"
                                              ".item2{width:120px;height:100px;margin-left:-60px}"
                                              "</style>"
                                              "<div class='flex'><a id='a1' class='item1' href='/a1'>one</a><a id='a2' "
                                              "class='item2' href='/a2'>two</a></div>",
                                              &container);
        doc->render(800);

        ok &= check(hover_id(doc, 80, 50) == "a1", "z-index flex item should be the hover target in the overlap");
        click(doc, 80, 50);
        ok &= check(container.clicked == "/a1", "z-index flex item should activate on click");
    }

    {
        // A grid item with z-index creates a stacking context and paints above a
        // later grid item in the same cell.
        click_container container;
        auto            doc = document::createFromString(
            "<style>"
            "body{margin:0;font-size:16px;line-height:20px}"
            ".grid{display:grid;width:200px;height:100px;grid-template-columns:200px;grid-template-rows:100px}"
            ".item1{grid-column:1;grid-row:1;z-index:1}"
            ".item2{grid-column:1;grid-row:1}"
            "</style>"
            "<div class='grid'><a id='g1' class='item1' href='/g1'>one</a><a id='g2' class='item2' "
            "href='/g2'>two</a></div>",
            &container);
        doc->render(800);

        ok &= check(hover_id(doc, 50, 50) == "g1", "z-index grid item should be the hover target in the overlap");
        click(doc, 50, 50);
        ok &= check(container.clicked == "/g1", "z-index grid item should activate on click");
    }

    for(const auto* layout : {"flex", "grid"})
    {
        const std::string layout_name = layout;
        const bool        is_flex     = layout_name == "flex";
        // CSS Flexbox 5.4.5 / CSS Grid 5.4: items paint and hit-test in order-modified document
        // order. Negative margins make the two items overlap regardless of their layout order.
        for(const auto* stacking : {"", "z-index:0;", "z-index:-1;"})
        {
            const std::string z    = stacking;
            std::string       html = "<!doctype html><style>body{margin:0}";
            if(is_flex)
            {
                html += ".layout{display:flex;width:40px;height:20px;margin-left:40px}"
                        ".item{flex:none;width:40px;height:20px;margin-left:-40px}";
            } else
            {
                html += ".layout{display:grid;width:40px;height:20px;margin-left:40px;grid-template:20px/40px}"
                        ".item{grid-area:1/1;width:40px;height:20px;margin-left:-40px}";
            }
            html += "#a{background:#ff0000;";
            html += z;
            html += "}#b{background:#0000ff;order:-1;";
            html += z;
            html += "}</style><div class=layout><div id=a class=item></div><div id=b class=item></div></div>";

            click_container container;
            auto            doc = document::createFromString(html, &container);
            doc->render(800);
            container.fills.clear();
            doc->draw(0, 0, 0, nullptr);
            std::string paint_message = layout_name + " items paint in order-modified document order";
            if(stacking[0])
            {
                paint_message += " with ";
                paint_message += stacking;
            }
            ok &= check(container.fills == std::vector<web_color>{web_color(0, 0, 255), web_color(255, 0, 0)},
                        paint_message);
            if(z != "z-index:-1;")
            {
                // Negative z-index items paint behind the in-flow body, so the body wins hit-testing.
                std::string hit_message = layout_name + " hit-testing follows order-modified document order";
                if(stacking[0])
                {
                    hit_message += " with ";
                    hit_message += stacking;
                }
                ok &= check(hover_id(doc, 20, 10) == "a", hit_message);
            }
        }

        // Absolutely positioned children are not flex/grid items; order must not reorder them.
        std::string html  = "<!doctype html><style>body{margin:0}";
        html             += is_flex ? ".layout{display:flex;width:40px;height:20px}"
                                    : ".layout{display:grid;width:40px;height:20px;grid-template:20px/40px}";
        html             += ".layout{position:relative}"
                            ".abs{position:absolute;left:0;top:0;width:40px;height:20px}"
                            "#a{background:#ff0000;order:2}#b{background:#0000ff;order:-1}</style>"
                            "<div class=layout><div id=a class=abs></div><div id=b class=abs></div></div>";
        click_container container;
        auto            doc = document::createFromString(html, &container);
        doc->render(800);
        container.fills.clear();
        doc->draw(0, 0, 0, nullptr);
        ok &= check(container.fills == std::vector<web_color>{web_color(255, 0, 0), web_color(0, 0, 255)},
                    layout_name + " out-of-flow children ignore order when painting");
    }

    {
        // A table caption shifts the cells; hit-testing must follow the table grid
        // (like draw_children does) instead of the render-tree child positions.
        click_container container;
        auto            doc = document::createFromString(
            "<style>"
            "body{margin:0;font-size:16px;line-height:20px}"
            "table{width:220px;border:1px solid #999;background:#f8f9fa}"
            "td{padding:4px}"
            "</style>"
            "<table><caption>Title</caption>"
            "<tbody><tr><td><a id='cell-a' href='/cell-a'>First link</a></td></tr>"
            "<tr><td><a id='cell-b' href='/cell-b'>Second link</a></td></tr></tbody></table>",
            &container);
        doc->render(800);

        ok &= check(hover_id(doc, 10, 30) == "cell-a",
                    "link in the first table cell below a caption should be the hover target");
        click(doc, 10, 30);
        ok &= check(container.clicked == "/cell-a",
                    "link in the first table cell below a caption should activate on click");
    }

    {
        // Links nested inside inline elements (sup, spans) must hit-test through
        // to the anchor instead of returning the outer inline element.
        click_container container;
        auto            doc = document::createFromString(
            "<style>"
            "body{margin:0;font-size:16px;line-height:20px}"
            "table{width:300px}td{padding:4px}sup{font-size:12px}"
            "</style>"
            "<p>Text with reference <sup><a id='ref' href='#cite-12'>"
            "<span class='mw-reflink-text'><span class='cite-bracket'>[</span>12<span class='cite-bracket'>]</span>"
            "</span></a></sup> end</p>"
            "<table><tbody>"
            "<tr><td><span class='plainlinks'><a id='coord' href='/coord'>"
            "<span class='geo-default'><span class='geo-dms'>42deg</span></span></a></span></td></tr>"
            "<tr><td><span lang='la'><a id='veritas' href='/veritas'>Veritas</a></span></td></tr>"
            "</tbody></table>",
            &container);
        doc->render(800);

        click(doc, 160, 22);
        ok &= check(container.clicked == "#cite-12", "superscript reference link should activate on click");

        container.clicked.clear();
        ok &= check(hover_id(doc, 6, 92) == "veritas",
                    "link wrapped in a span should be the hover target, not the outer span");
        click(doc, 6, 92);
        ok &= check(container.clicked == "/veritas", "link wrapped in a span should activate on click");

        container.clicked.clear();
        click(doc, 6, 62);
        ok &= check(container.clicked == "/coord", "nested-span coordinate link should activate on click");
    }

    {
        // An absolutely positioned box must not be clipped by the overflow of a static ancestor
        // between itself and its containing block (CSS 2.1 11.1.1), while in-flow content is clipped.
        click_container container;
        auto            doc = document::createFromString(
            "<style>body{margin:0}"
            ".overflow{width:100px;height:100px;background:#ff0000;overflow:hidden}"
            ".inflow{width:50px;height:50px;background:#0000ff;margin-left:150px}"
            ".abs{position:absolute;left:150px;top:150px;width:50px;height:50px;background:#00ff00}"
            "</style>"
            "<div class=overflow><div class=inflow></div><a id=abs class=abs href=/abs></a></div>",
            &container);
        doc->render(800);
        container.fills.clear();
        container.fill_clips.clear();
        doc->draw(0, 0, 0, nullptr);

        ok &= check(container.fills ==
                        std::vector<web_color>{web_color(255, 0, 0), web_color(0, 0, 255), web_color(0, 255, 0)},
                    "static overflow:hidden draws its in-flow child and the absolute child");
        ok &= check(container.fill_clips.size() == 3 && container.fill_clips[0].empty(),
                    "static overflow:hidden does not clip its own background");
        ok &= check(container.fill_clips.size() == 3 && container.fill_clips[1].size() == 1 &&
                        container.fill_clips[1][0].x == 0_px && container.fill_clips[1][0].y == 0_px &&
                        container.fill_clips[1][0].width == 100_px && container.fill_clips[1][0].height == 100_px,
                    "in-flow content of static overflow:hidden is clipped by the box");
        ok &= check(container.fill_clips.size() == 3 && container.fill_clips[2].empty(),
                    "absolute child of static overflow:hidden is not clipped");

        ok &= check(hover_id(doc, 160, 160) == "abs",
                    "absolute child outside a static overflow:hidden ancestor is the hover target");
        click(doc, 160, 160);
        ok &= check(container.clicked == "/abs",
                    "absolute child outside a static overflow:hidden ancestor activates on click");
    }

    {
        // A positioned ancestor is the containing block, so its overflow clips absolute children.
        click_container container;
        auto            doc = document::createFromString(
            "<style>body{margin:0}"
            ".overflow{position:relative;width:100px;height:100px;background:#ff0000;overflow:hidden}"
            ".abs{position:absolute;left:50px;top:50px;width:100px;height:100px;background:#00ff00}"
            "</style>"
            "<div class=overflow><a id=abs class=abs href=/abs></a></div>",
            &container);
        doc->render(800);
        container.fills.clear();
        container.fill_clips.clear();
        doc->draw(0, 0, 0, nullptr);

        ok &= check(container.fills == std::vector<web_color>{web_color(255, 0, 0), web_color(0, 255, 0)},
                    "positioned overflow:hidden draws its absolute child");
        ok &= check(container.fill_clips.size() == 2 && container.fill_clips[1].size() == 1 &&
                        container.fill_clips[1][0].width == 100_px && container.fill_clips[1][0].height == 100_px,
                    "absolute child of positioned overflow:hidden is clipped by the containing block");
        ok &= check(hover_id(doc, 120, 120) != "abs",
                    "absolute child outside its positioned containing block is not the hover target");
    }

    {
        // Only the containing block and its ancestors clip an absolute box; a static overflow:hidden
        // below the containing block must not clip it.
        click_container container;
        auto            doc = document::createFromString(
            "<style>body{margin:0}"
            ".cb{position:relative;width:100px;height:100px;overflow:hidden;background:#ff0000}"
            ".nested{width:60px;height:60px;overflow:hidden;background:#0000ff}"
            ".abs{position:absolute;left:50px;top:50px;width:100px;height:100px;background:#00ff00}"
            "</style>"
            "<div class=cb><div class=nested><div class=abs></div></div></div>",
            &container);
        doc->render(800);
        container.fills.clear();
        container.fill_clips.clear();
        doc->draw(0, 0, 0, nullptr);

        const auto green  = std::find(container.fills.begin(), container.fills.end(), web_color(0, 255, 0));
        ok               &= check(green != container.fills.end(), "absolute child of a nested overflow draws");
        if(green != container.fills.end())
        {
            const auto index = static_cast<size_t>(std::distance(container.fills.begin(), green));
            ok &= check(container.fill_clips.size() == container.fills.size() &&
                            container.fill_clips[index].size() == 1 && container.fill_clips[index][0].width == 100_px &&
                            container.fill_clips[index][0].height == 100_px,
                        "absolute child is clipped by its containing block only, not by a nested static overflow");
        }
    }

    {
        // Fixed elements are positioned relative to the viewport and are never clipped by ancestors.
        click_container container;
        auto            doc = document::createFromString(
            "<style>body{margin:0}"
            ".overflow{position:relative;width:100px;height:100px;background:#ff0000;overflow:hidden}"
            ".fixed{position:fixed;left:150px;top:150px;width:50px;height:50px;background:#00ff00}"
            "</style>"
            "<div class=overflow><a id=fixed class=fixed href=/fixed></a></div>",
            &container);
        doc->render(800);
        container.fills.clear();
        container.fill_clips.clear();
        doc->draw(0, 0, 0, nullptr);

        ok &= check(container.fills == std::vector<web_color>{web_color(255, 0, 0), web_color(0, 255, 0)},
                    "fixed child of overflow:hidden draws");
        ok &= check(container.fill_clips.size() == 2 && container.fill_clips[1].empty(),
                    "fixed child of overflow:hidden is not clipped");

        ok &= check(hover_id(doc, 160, 160) == "fixed",
                    "fixed child outside an overflow:hidden ancestor is the hover target");
        click(doc, 160, 160);
        ok &=
            check(container.clicked == "/fixed", "fixed child outside an overflow:hidden ancestor activates on click");
    }

    {
        // Relative boxes are in-flow: they stay clipped by every ancestor.
        click_container container;
        auto            doc =
            document::createFromString("<style>body{margin:0}"
                                       ".overflow{width:100px;height:100px;background:#ff0000;overflow:hidden}"
                                       ".rel{position:relative;left:150px;width:50px;height:50px;background:#00ff00}"
                                       "</style>"
                                       "<div class=overflow><div class=rel></div></div>",
                                       &container);
        doc->render(800);
        container.fills.clear();
        container.fill_clips.clear();
        doc->draw(0, 0, 0, nullptr);

        ok &= check(container.fills == std::vector<web_color>{web_color(255, 0, 0), web_color(0, 255, 0)},
                    "relative child of overflow:hidden draws");
        ok &= check(container.fill_clips.size() == 2 && container.fill_clips[1].size() == 1,
                    "relative child of overflow:hidden stays clipped");
    }

    {
        // A positioned containing block without overflow does not clip, and neither does a static
        // overflow:hidden element between it and the absolute child.
        click_container container;
        auto            doc = document::createFromString(
            "<style>body{margin:0}"
            ".cb{position:relative;width:100px;height:100px;background:#ff9800}"
            ".nested{width:60px;height:60px;background:#1e88e5;overflow:hidden}"
            ".abs{position:absolute;left:50px;top:50px;width:100px;height:100px;background:#43a047}"
            "</style>"
            "<div class=cb><div class=nested><div class=abs></div></div></div>",
            &container);
        doc->render(800);
        container.fills.clear();
        container.fill_clips.clear();
        doc->draw(0, 0, 0, nullptr);

        const auto green = std::find(container.fills.begin(), container.fills.end(), web_color(67, 160, 71));
        ok &= check(green != container.fills.end(), "absolute child of a non-clipping containing block draws");
        if(green != container.fills.end())
        {
            const auto index = static_cast<size_t>(std::distance(container.fills.begin(), green));
            ok &= check(container.fill_clips.size() == container.fills.size() && container.fill_clips[index].empty(),
                        "absolute child is not clipped without an overflow ancestor at or above its containing block");
        }
    }

    for(const auto* atomic : {"inline-block", "inline-table", "inline-flex", "inline-grid"})
    {
        // CSS 2.1 E.2 step 7.2.1: an atomic inline-level box paints as if it created a stacking
        // context, so its content paints in the inline pass, above the block backgrounds.
        click_container container;
        auto            doc =
            document::createFromString(std::string("<!doctype html><style>body{margin:0}"
                                                   ".wrapper{width:40px;height:40px}"
                                                   ".atomic{display:") +
                                           atomic +
                                           ";width:40px;height:40px;vertical-align:top}"
                                           ".atomic > div{width:40px;height:40px;background:#00ff00}"
                                           "#after{width:40px;height:40px;margin-top:-40px;background:#ff0000}</style>"
                                           "<div class=wrapper><span class=atomic><div></div></span></div>"
                                           "<div id=after></div>",
                                       &container);
        doc->render(800);
        container.fills.clear();
        doc->draw(0, 0, 0, nullptr);
        ok &= check(container.fills == std::vector<web_color>{web_color(255, 0, 0), web_color(0, 255, 0)},
                    std::string(atomic) + " content paints in the inline pass, above the block background");
    }

    {
        // CSS Color 4: opacity less than 1 creates a stacking context painted at stack level 0,
        // so a non-positioned opacity element paints above a later in-flow sibling. Everything it
        // paints must be wrapped into one container layer composited with that opacity.
        click_container container;
        auto doc = document::createFromString("<!doctype html><style>body{margin:0}"
                                              "#first{width:100px;height:100px;background:#0000ff;opacity:.5}"
                                              "#second{width:100px;height:100px;margin-top:-50px;"
                                              "background:#ff0000}</style>"
                                              "<div id=first></div><div id=second></div>",
                                              &container);
        doc->render(800);
        container.fills.clear();
        container.fill_depths.clear();
        container.opacity_pushes.clear();
        doc->draw(0, 0, 0, nullptr);

        ok &= check(container.fills == std::vector<web_color>{web_color(255, 0, 0), web_color(0, 0, 255)},
                    "opacity element paints in the stack-level-0 layer, above a later in-flow sibling");
        ok &= check(container.fill_depths == std::vector<int>{0, 1},
                    "opacity element is painted inside one container layer");
        ok &= check(container.opacity_pushes == std::vector<float>{0.5f} && container.opacity_depth == 0,
                    "one opacity layer with the computed value wraps the element and is closed");
    }

    for(const auto* display : {"inline", "inline-block"})
    {
        // Hovering an opacity rule creates a stacking context in a paint-only style update. The
        // inline element must keep painting its text inside that new layer and lose the context
        // again on leave; a stale stacking membership used to drop the text entirely.
        click_container container;
        auto            doc = document::createFromString(
            std::string("<!doctype html><style>body{margin:0;font-size:16px;line-height:20px}"
                        ".pkg h2{margin:0;font-size:inherit;font-weight:normal}a{display:") +
                display +
                ";color:#000}.pkg h2>a:hover{opacity:.7}</style>"
                "<div class=pkg><h2><a id=link href=/link>hovered link</a></h2></div><p>tail</p>",
            &container);
        doc->render(800);
        const auto link   = doc->root()->select_one("#link");
        const auto joined = [&container]() {
            std::string text;
            for(const auto& part : container.texts)
            {
                text += part;
            }
            return text;
        };
        container.texts.clear();
        doc->draw(0, 0, 0, nullptr);
        ok &= check(joined().find("hovered") != std::string::npos && joined().find("tail") != std::string::npos,
                    std::string(display) + " link text paints before hover");

        container.texts.clear();
        container.opacity_pushes.clear();
        container.opacity_depth = 0;
        const bool hovered      = doc->on_mouse_over(20, 8, 20, 8, [](const position&) {});
        doc->draw(0, 0, 0, nullptr);
        ok &= check(hovered && joined().find("hovered") != std::string::npos &&
                        joined().find("tail") != std::string::npos,
                    std::string(display) + " link text still paints when hover opacity creates a stacking context");
        ok &= check(container.opacity_pushes == std::vector<float>{0.7f} && container.opacity_depth == 0,
                    std::string(display) + " hover opacity wraps the link in one closed layer");
        ok &= check(link && link->get_render_item() && link->get_render_item()->is_stacked_member(),
                    std::string(display) + " hover opacity refreshes stacking membership");

        container.texts.clear();
        container.opacity_pushes.clear();
        doc->on_mouse_leave([](const position&) {});
        doc->draw(0, 0, 0, nullptr);
        ok &= check(joined().find("hovered") != std::string::npos && container.opacity_pushes.empty() && link &&
                        link->get_render_item() && !link->get_render_item()->is_stacked_member(),
                    std::string(display) + " link keeps painting after hover opacity is removed");
    }

    {
        // A hovered opacity block becomes a stack-level-0 context, so it has to paint above a
        // later in-flow sibling; leaving restores the original paint order.
        click_container container;
        auto            doc = document::createFromString(
            "<!doctype html><style>body{margin:0}#first{width:100px;height:100px;background:#0000ff}"
            "#first:hover{opacity:.5}#second{width:100px;height:100px;margin-top:-50px;"
            "background:#ff0000}</style><div id=first></div><div id=second></div>",
            &container);
        doc->render(800);
        container.fills.clear();
        container.fill_depths.clear();
        doc->draw(0, 0, 0, nullptr);
        ok &= check(container.fills == std::vector<web_color>{web_color(0, 0, 255), web_color(255, 0, 0)},
                    "opacity element initially paints below a later in-flow sibling");

        container.fills.clear();
        container.fill_depths.clear();
        container.opacity_pushes.clear();
        container.opacity_depth = 0;
        const bool hovered      = doc->on_mouse_over(20, 20, 20, 20, [](const position&) {});
        doc->draw(0, 0, 0, nullptr);
        ok &= check(hovered && container.fills == std::vector<web_color>{web_color(255, 0, 0), web_color(0, 0, 255)},
                    "hover opacity promotes the element above a later in-flow sibling");
        ok &= check(container.fill_depths == std::vector<int>{0, 1} &&
                        container.opacity_pushes == std::vector<float>{0.5f} && container.opacity_depth == 0,
                    "hover opacity paints the promoted element inside one closed container layer");
        ok &= check(hover_id(doc, 20, 70) == "first", "hover stacking refresh updates hit-testing order");

        container.fills.clear();
        container.fill_depths.clear();
        container.opacity_pushes.clear();
        doc->on_mouse_leave([](const position&) {});
        doc->draw(0, 0, 0, nullptr);
        ok &= check(container.fills == std::vector<web_color>{web_color(0, 0, 255), web_color(255, 0, 0)} &&
                        container.opacity_pushes.empty(),
                    "leaving opacity hover restores the original paint order");
    }

    {
        // Nested opacity layers push in order, wrap the innermost painting and close in reverse.
        click_container container;
        auto            doc = document::createFromString("<style>body{margin:0}"
                                                         ".outer{opacity:.5;width:50px;height:50px}"
                                                         ".inner{opacity:.25;width:50px;height:50px;background:#00ff00}"
                                                         "</style><div class=outer><div class=inner></div></div>",
                                                         &container);
        doc->render(800);
        container.fills.clear();
        container.fill_depths.clear();
        container.opacity_pushes.clear();
        doc->draw(0, 0, 0, nullptr);

        ok &= check(container.opacity_pushes == std::vector<float>{0.5f, 0.25f},
                    "nested opacity layers push the outer and inner values in order");
        ok &= check(container.fill_depths == std::vector<int>{2}, "nested opacity fills inside both layers");
        ok &= check(container.opacity_depth == 0, "nested opacity layers are all closed");
    }

    {
        // Compositing 1: a mix-blend-mode other than normal creates a stacking context painted at
        // stack level 0, like opacity, and everything the element paints goes into one blend layer,
        // outside its opacity layer (the element is blended after its opacity is applied).
        click_container container;
        auto            doc = document::createFromString("<!doctype html><style>body{margin:0}"
                                                         "#first{width:100px;height:100px;background:#0000ff;"
                                                         "mix-blend-mode:screen;opacity:.5}"
                                                         "#second{width:100px;height:100px;margin-top:-50px;"
                                                         "background:#ff0000}</style>"
                                                         "<div id=first></div><div id=second></div>",
                                                         &container);
        doc->render(800);
        container.fills.clear();
        container.layer_events.clear();
        doc->draw(0, 0, 0, nullptr);

        ok &= check(container.fills == std::vector<web_color>{web_color(255, 0, 0), web_color(0, 0, 255)},
                    "a blended element paints in the stack-level-0 layer, above a later in-flow sibling");
        ok &= check(container.blend_pushes == std::vector<mix_blend_mode>{mix_blend_mode_screen} &&
                        container.blend_depth == 0,
                    "one blend layer with the computed mode wraps the element and is closed");
        ok &= check(container.layer_events ==
                        std::vector<std::string>{"fill", "blend", "opacity", "fill", "/opacity", "/blend"},
                    "the blend layer wraps the opacity layer, which wraps the painting");
    }

    {
        // mix-blend-mode keywords; an invalid value is ignored; the property is not inherited.
        click_container container;
        auto            doc =
            document::createFromString("<style>body{margin:0}div{width:10px;height:10px;background:#000}</style>"
                                       "<div id=diff style='mix-blend-mode:difference'><div id=child></div></div>"
                                       "<div id=bad style='mix-blend-mode:difference;mix-blend-mode:sideways'></div>"
                                       "<div id=hard style='mix-blend-mode:hard-light'></div>",
                                       &container);
        doc->render(800);

        const auto mode = [&](const char* selector) {
            return doc->root()->select_one(selector)->css().get_mix_blend_mode();
        };
        ok &= check(mode("#diff") == mix_blend_mode_difference && mode("#hard") == mix_blend_mode_hard_light,
                    "mix-blend-mode keywords are parsed");
        ok &= check(mode("#bad") == mix_blend_mode_difference, "an invalid mix-blend-mode declaration is ignored");
        ok &= check(mode("#child") == mix_blend_mode_normal, "mix-blend-mode is not inherited");

        container.blend_pushes.clear();
        doc->draw(0, 0, 0, nullptr);
        ok &= check(container.blend_pushes == std::vector<mix_blend_mode>{mix_blend_mode_difference,
                                                                          mix_blend_mode_difference,
                                                                          mix_blend_mode_hard_light},
                    "each blended element is drawn in its own blend layer, the others are not");
    }

    {
        // Computed opacity: numbers, percentages, clamping and inheritance.
        grid_test_container container;
        auto                doc = document::createFromString(
            "<style>body{margin:0}</style>"
            "<div id=pct style='opacity:50%'></div>"
            "<div id=high style='opacity:2'></div>"
            "<div id=low style='opacity:-1'></div>"
            "<div id=plain></div>"
            "<div id=parent style='opacity:.4'><div id=child style='opacity:inherit'></div></div>"
            "<div id=resets style='opacity:.4'><div id=reset></div></div>",
            &container);
        doc->render(800);

        const auto pct    = doc->root()->select_one("#pct");
        const auto high   = doc->root()->select_one("#high");
        const auto low    = doc->root()->select_one("#low");
        const auto plain  = doc->root()->select_one("#plain");
        const auto parent = doc->root()->select_one("#parent");
        const auto child  = doc->root()->select_one("#child");
        const auto reset  = doc->root()->select_one("#reset");
        ok &= check(pct && high && low && plain && parent && child && reset, "opacity property test elements exist");
        if(pct && high && low && plain && parent && child && reset)
        {
            const auto near  = [](float a, float b) { return std::abs(a - b) < 0.0001f; };
            ok              &= check(near(pct->css().get_opacity(), 0.5f), "opacity percentage computes to a fraction");
            ok              &= check(near(high->css().get_opacity(), 1.0f), "opacity above 1 is clamped to 1");
            ok              &= check(near(low->css().get_opacity(), 0.0f), "opacity below 0 is clamped to 0");
            ok              &= check(near(plain->css().get_opacity(), 1.0f), "opacity defaults to 1");
            ok              &= check(near(child->css().get_opacity(), parent->css().get_opacity()),
                                     "opacity: inherit takes the parent's computed value");
            ok              &= check(near(reset->css().get_opacity(), 1.0f), "opacity is not inherited by default");
        }
    }

    {
        // Opacity 0 only affects painting: the element remains hoverable and clickable.
        click_container container;
        auto doc = document::createFromString("<style>body{margin:0}.wrap{width:80px;height:40px}"
                                              "#hidden{display:block;width:80px;height:40px;opacity:0}"
                                              "</style><div class=wrap><a id=hidden href=/hidden>hidden</a></div>",
                                              &container);
        doc->render(800);

        ok &= check(hover_id(doc, 10, 10) == "hidden", "opacity:0 element is still the hover target");
        click(doc, 10, 10);
        ok &= check(container.clicked == "/hidden", "opacity:0 element still activates on click");
    }

    {
        // The root element's opacity wraps the whole document painting into one layer.
        click_container container;
        auto            doc =
            document::createFromString("<!doctype html><html style='opacity:.5'><body style='margin:0'>"
                                       "<div style='width:20px;height:20px;background:#00ff00'></div></body></html>",
                                       &container);
        doc->render(800);
        container.fills.clear();
        container.fill_depths.clear();
        container.opacity_pushes.clear();
        doc->draw(0, 0, 0, nullptr);

        ok &= check(container.opacity_pushes == std::vector<float>{0.5f} && container.opacity_depth == 0,
                    "root element opacity wraps the whole document in one closed layer");
        ok &=
            check(container.fill_depths == std::vector<int>{1}, "root element opacity encloses the document painting");
    }

    {
        // Table internal boxes are painted by the table algorithm, so opacity on them is not
        // composited. They must not become stacking contexts either: that would make the positioned
        // descendants unreachable and drop them from the painting.
        click_container container;
        auto            doc = document::createFromString(
            "<!doctype html><style>body{margin:0}table{border-collapse:collapse}td{padding:0}</style>"
            "<table><tr><td style='width:100px;height:50px;position:relative;opacity:.5'>"
            "<div style='position:absolute;left:10px;top:10px;width:40px;height:20px;background:#ff0000'></div>"
            "</td></tr></table>",
            &container);
        doc->render(800);
        container.fills.clear();
        container.opacity_pushes.clear();
        doc->draw(0, 0, 0, nullptr);

        ok &= check(std::find(container.fills.begin(), container.fills.end(), web_color(255, 0, 0)) !=
                        container.fills.end(),
                    "positioned descendant of an opacity table cell is still painted");
        ok &= check(container.opacity_pushes.empty(), "opacity on a table cell does not create a layer");
    }

    {
        click_container container;
        auto            doc = document::createFromString(
            "<style>body{margin:0}#parent{width:80px;height:48px;transform:translate(24px,8px)}"
            "a{display:block;width:40px;height:20px;transform:translate(50%,50%)}"
            "#fixed{position:fixed;left:32px;top:4px;width:20px;height:16px;transform:none}"
            "#clip{overflow:hidden;width:60px;height:36px;transform:translate(24px,8px)}"
            "#clipped{transform:translate(40px,24px)}</style>"
            "<div id=parent><a id=child href=/child></a><a id=fixed href=/fixed></a></div>"
            "<div id=clip><a id=clipped href=/clipped></a></div>",
            &container);
        const auto child = doc->root()->select_one("#child");
        const auto fixed = doc->root()->select_one("#fixed");
        for(const auto mode : {render_all, render_fixed_only, render_all, render_no_fixed, render_fixed_only})
        {
            doc->render(800, mode);
            ok &= check(child->get_placement().x == 44_px && child->get_placement().y == 18_px,
                        "translations use final box sizes and do not accumulate across render modes");
            ok &= check(hover_id(doc, 46, 20) == "child", "translated descendants are hover targets");
            if(mode != render_no_fixed)
            {
                ok &= check(fixed->get_placement().x == 56_px && fixed->get_placement().y == 12_px &&
                                hover_id(doc, 58, 14) == "fixed",
                            "transform-contained fixed boxes retain their translated coordinates");
                click(doc, 58, 14);
                ok &= check(container.clicked == "/fixed", "clicks use the translated fixed containing block");
            }
            ok &= check(hover_id(doc, 66, 82) == "clipped" && hover_id(doc, 90, 82) != "clipped",
                        "translated hit targets respect their transformed ancestor's clipping");
        }
    }

    {
        click_container container;
        auto            doc = document::createFromString(
            "<style>body{margin:0}#parent{width:80px;height:48px;transform:translate(24px,8px)}"
            "#parent:hover{transform:translate(32px,12px)}"
            "#child{display:block;width:40px;height:20px;transform:translate(50%,50%)}</style>"
            "<div id=parent><a id=child href=/child></a></div>",
            &container);
        doc->render(800);
        const auto child = doc->root()->select_one("#child");
        hover_id(doc, 46, 20);
        ok &= check(child->get_placement().x == 52_px && child->get_placement().y == 22_px,
                    "hover changes recompute translations without reusing the previous visual offset");
        doc->on_mouse_leave([](const position&) {});
        ok &= check(child->get_placement().x == 44_px && child->get_placement().y == 18_px,
                    "removing hover restores the original translated geometry");
    }

    {
        click_container container;
        auto            doc = document::createFromString(
            "<style>body{margin:0}#parent{width:80px;height:48px;transform:translate(24px,8px)}"
            "#narrow{position:relative;overflow:hidden;width:8px;height:8px}"
            "#fixed{position:fixed;left:32px;top:4px;width:20px;height:16px;background:#ff0000}</style>"
            "<div id=parent><div id=narrow><a id=fixed href=/fixed></a></div></div>",
            &container);
        doc->render(800);
        doc->draw(0, 0, 0, nullptr);
        ok &= check(container.fills == std::vector<web_color>{web_color(255, 0, 0)} &&
                        container.fill_clips.front().empty() && hover_id(doc, 58, 14) == "fixed",
                    "fixed descendants ignore clipping between themselves and their transformed containing block");
    }

    for(const bool nested : {false, true})
    {
        click_container   container;
        const std::string child = "<div style='width:200px;height:20px;transform:translateX(-50px)'></div>";
        auto              doc   = document::createFromString(
            "<style>body{margin:0}#scroll{width:100px;height:40px;overflow:auto}</style><div id=scroll>" +
                (nested ? "<div style='width:80px;transform:translateX(0)'>" + child + "</div>" : child) + "</div>",
            &container);
        doc->render(800);
        doc->root()->select_one("#scroll")->run_on_renderers([&](const std::shared_ptr<render_item>& item) {
            ok &= check(item->h_scroll(1000_px) == (nested ? 50_px : 100_px),
                        "scroll overflow retains the boundary's layout box and nested visual overflow");
            return true;
        });
    }

    {
        click_container container;
        auto            doc = document::createFromString(
            "<style>body{margin:0}"
            "#section{border-bottom:1px solid #e6e8ea;text-align:center;overflow:hidden;line-height:0}"
            "#wrap{display:inline-block;overflow-x:hidden;white-space:nowrap;margin-bottom:-1px}"
            "#item{position:relative;width:200px;height:42px}"
            "#item::before{content:'';position:absolute;left:0;top:50%;width:1px;height:30px;"
            "transform:translateY(-50%)}</style>"
            "<section id=section><div id=wrap><div id=item></div></div></section>",
            &container);
        doc->render(800);
        const auto wrap = doc->root()->select_one("#wrap");
        ok &= check(wrap && wrap->get_render_item() && wrap->v_scroll(1000_px) == 0_px &&
                        !wrap->get_render_item()->can_scroll_vertically(),
                    "a contained absolute transformed box should not extend a scroll container's vertical range");
    }

    {
        click_container container;
        auto            doc = document::createFromString(
            "<style>body{margin:0}"
            "#scroll{position:relative;width:200px;height:40px;overflow-x:hidden}"
            "#box{position:absolute;left:0;top:0;width:20px;height:20px;transform:translateY(30px)}</style>"
            "<div id=scroll><div id=box></div></div>",
            &container);
        doc->render(800);
        const auto scroll = doc->root()->select_one("#scroll");
        ok &= check(scroll && scroll->v_scroll(1000_px) == 10_px &&
                        scroll->get_render_item()->can_scroll_vertically(),
                    "an out-of-flow transformed box still contributes its post-transform overflow");
    }

    for(const auto* layout : {"flex", "grid"})
    {
        click_container container;
        const auto      doc = document::createFromString(
            std::string("<style>body{margin:0}#scroll{display:") + layout +
                ";direction:rtl;width:100px;height:20px;overflow:auto;grid-template-columns:70px 70px;"
                "grid-template-rows:20px;justify-content:start}"
                "a{display:block;flex:none;width:70px;height:20px}</style>"
                "<div id=scroll><a id=first href=/first></a><a id=second href=/second></a></div>",
            &container);
        doc->render(800);
        const auto first  = doc->root()->select_one("#first");
        const auto second = doc->root()->select_one("#second");
        ok &= check(first && second && first->get_placement().x == 30_px && second->get_placement().x == -40_px,
                    std::string("RTL ") + layout + " overflows to the left");
        ok &= check(hover_id(doc, 35, 5) == "first", std::string("initial RTL ") + layout + " hit testing");
        const auto moved     = doc->on_scroll(-1000_px, 0_px, 5_px, 5_px, 5_px, 5_px);
        ok                  &= check(moved.dx == -40_px && hover_id(doc, 35, 5) == "second",
                                     std::string("RTL ") + layout + " scrolls left and updates hit testing");
        const auto returned  = doc->on_scroll(1000_px, 0_px, 5_px, 5_px, 5_px, 5_px);
        ok                  &= check(returned.dx == 40_px && hover_id(doc, 35, 5) == "first",
                                     std::string("RTL ") + layout + " scrolls back to its initial position");
    }

    struct horizontal_scroll_case
    {
        const char* name;
        const char* container_style;
        const char* item_style;
        pixel_t     request;
        pixel_t     expected;
        bool        clipped_content;
    };
    const horizontal_scroll_case horizontal_scroll_cases[] = {
        {"RTL row-reverse",          "direction:rtl;flex-direction:row-reverse",                   "",                            1000_px,  40_px,  false},
        {"LTR row-reverse",          "direction:ltr;flex-direction:row-reverse",                   "",                            -1000_px, -40_px, false},
        {"RTL column wrap",          "direction:rtl;flex-direction:column;flex-wrap:wrap",         "",                            -1000_px, -40_px, false},
        {"RTL column wrap-reverse",  "direction:rtl;flex-direction:column;flex-wrap:wrap-reverse", "",                            1000_px,  40_px,
         false                                                                                                                                           },
        {"RTL item margins",         "direction:rtl",                                              "margin-left:10px",            -1000_px, -60_px, false},
        {"RTL translated overflow",  "direction:rtl",                                              "transform:translateX(-20px)", -1000_px, -60_px, false},
        {"RTL clipped descendants",  "direction:rtl",                                              "overflow:hidden",             -1000_px, -40_px, true },
        {"RTL unreachable overflow", "direction:rtl;justify-content:left",                         "",                            -1000_px, 0_px,   false},
    };
    for(const auto& test : horizontal_scroll_cases)
    {
        click_container   container;
        const std::string nested  = test.clipped_content ? "<div style='width:200px;height:10px'></div>" : "";
        std::string       markup  = "<style>body{margin:0}#scroll{display:flex;width:100px;height:20px;overflow:auto;";
        markup                   += test.container_style;
        markup                   += "}a{display:block;flex:none;width:70px;height:20px;";
        markup                   += test.item_style;
        markup                   += "}</style><div id=scroll><a>";
        markup                   += nested;
        markup                   += "</a><a>";
        markup                   += nested;
        markup                   += "</a></div>";
        const auto doc            = document::createFromString(markup, &container);
        doc->render(800);
        const auto scroll  = doc->root()->select_one("#scroll");
        ok                &= check(scroll && scroll->h_scroll(test.request) == test.expected,
                                   std::string(test.name) + " reaches the browser-matching scroll limit");
        ok                &= check(scroll && scroll->h_scroll(-test.request) == -test.expected,
                                   std::string(test.name) + " returns to the initial scroll position");
    }

    for(const auto* margin : {"margin-left:auto", "margin-right:auto", "margin:auto"})
    {
        for(const auto* direction : {"rtl", "ltr"})
        {
            click_container container;
            const auto      doc = document::createFromString(
                std::string("<style>body{margin:0}#scroll{display:flex;flex-direction:column;width:100px;height:20px;"
                            "overflow:auto;direction:") +
                    direction + "}#item{width:120px;height:10px;" + margin +
                    "}</style><div id=scroll><div id=item></div></div>",
                &container);
            doc->render(800);
            const auto scroll    = doc->root()->select_one("#scroll");
            const bool rtl       = std::string(direction) == "rtl";
            const auto expected  = rtl ? -20_px : 20_px;
            ok                  &= check(scroll && scroll->h_scroll(rtl ? -1000_px : 1000_px) == expected,
                                         std::string(direction) + " flex overflow remains scrollable with " + margin);
        }
    }

    {
        click_container container;
        const auto      doc = document::createFromString(
            "<style>body{margin:0}#scroll{display:flex;direction:rtl;width:50%;height:20px;overflow:auto}"
            ".item{flex:none;width:70px;height:20px}</style>"
            "<div id=scroll><div class=item></div><div class=item></div></div>",
            &container);
        doc->render(200);
        const auto scroll = doc->root()->select_one("#scroll");
        ok &= check(scroll && scroll->h_scroll(-1000_px) == -40_px, "RTL scroll starts with left overflow");
        doc->render(400);
        ok &= check(scroll && scroll->get_render_item() && scroll->get_render_item()->get_scroll_left() == 0_px,
                    "widening an RTL scroller clamps its previous offset");
        doc->render(200);
        ok &= check(scroll && scroll->h_scroll(-1000_px) == -40_px,
                    "RTL overflow remains scrollable after narrowing again");
    }

    for(const bool clip_x : {false, true})
    {
        click_container container;
        const auto      doc = document::createFromString(
            std::string("<!doctype html><style>body{margin:0}#clip{width:40px;height:40px;padding:8px;"
                        "border:4px solid transparent;position:relative;overflow:") +
                (clip_x ? "clip visible" : "visible clip") +
                "}a{position:absolute;top:0;left:0;width:90px;height:80px}</style>"
                "<div id=clip><a id=link href=/link></a></div>",
            &container);
        doc->render(64);
        ok &= check(doc->width() == (clip_x ? 64_px : 94_px) && doc->height() == (clip_x ? 84_px : 64_px),
                    "only the visible axis contributes descendant overflow to the document size");
        ok &= check(hover_id(doc, 59, 59) == "link" && hover_id(doc, 60, 60) != "link",
                    "overflow clips the positioned descendant at the end of the padding box");
        ok &= check((hover_id(doc, 70, 10) == "link") == !clip_x && (hover_id(doc, 10, 70) == "link") == clip_x,
                    "a positioned descendant remains a hit target only in the open axis");
        const auto box  = doc->root()->select_one("#clip");
        ok             &= check(box && box->h_scroll(20_px) == 0_px && box->v_scroll(20_px) == 0_px,
                                "clip and visible cannot be scrolled programmatically");
    }

    for(const bool horizontal : {false, true})
    {
        click_container container;
        const auto      doc = document::createFromString(
            std::string("<!doctype html><style>body{margin:0}#scroll{width:50px;height:50px;overflow:") +
                (horizontal ? "overlay clip" : "clip auto") +
                "}#child{width:90px;height:100px;overflow:inherit}</style><div id=scroll><div id=child></div></div>",
            &container);
        doc->render(800);
        const auto scroll = doc->root()->select_one("#scroll");
        const auto child  = doc->root()->select_one("#child");
        const auto wheel  = doc->on_scroll(100, 100, 5, 5, 5, 5);
        ok &= check(child && child->css().get_overflow_x() == (horizontal ? overflow_auto : overflow_clip) &&
                        child->css().get_overflow_y() == (horizontal ? overflow_clip : overflow_auto),
                    "the inherited scrollable axis computes to auto and the other axis stays clip");
        ok &= check(wheel.dx == (horizontal ? 40_px : 0_px) && wheel.dy == (horizontal ? 0_px : 50_px),
                    "the wheel only scrolls the auto axis");
        ok &= check(scroll && (horizontal ? scroll->v_scroll(100_px) : scroll->h_scroll(100_px)) == 0_px,
                    "the clip axis cannot scroll programmatically even when the other axis scrolls");
    }

    {
        click_container container;
        const auto      doc = document::createFromString(
            "<!doctype html><style>body{margin:0}#scroll{width:50px;height:50px;overflow:auto hidden}"
            "#scroll:hover{overflow-y:clip}#child{width:90px;height:100px}</style>"
            "<div id=scroll><div id=child></div></div>",
            &container);
        doc->render(800);
        const auto scroll = doc->root()->select_one("#scroll");
        const auto wheel  = doc->on_scroll(10, 100, 5, 5, 5, 5);
        ok &= check(wheel.dx == 10_px && wheel.dy == 0_px, "the hidden axis cannot be scrolled with the wheel");
        if(scroll)
        {
            ok &= check(scroll->v_scroll(100_px) == 50_px, "the hidden axis is programmatically scrollable");
            hover_id(doc, 5, 5);
            const auto render = scroll->get_render_item();
            ok &= check(render && render->get_scroll_left() == 10_px && render->get_scroll_top() == 0_px &&
                            scroll->v_scroll(20_px) == 0_px,
                        "changing one axis from hidden to clip clears only that axis's scroll offset");
        } else
        {
            ok &= check(false, "the mixed auto/hidden scroller exists");
        }
    }

    for(const auto& delta : {size(0_px, 20_px), size(20_px, 0_px), size(20_px, 20_px)})
    {
        for(const bool padded : {false, true})
        {
            click_container container;
            const auto      doc = document::createFromString(
                std::string("<!doctype html><style>body{margin:0}#scroll{position:absolute;left:40px;top:50px;"
                            "width:100px;height:80px;border:3px solid black;overflow:auto;padding:") +
                    (padded ? "11px 13px 17px 19px" : "0") +
                    "}#child{width:300px;height:300px;background:blue}</style>"
                    "<div id=scroll><div id=child></div></div>",
                &container);
            doc->render(800);
            for(const int sign : {1, -1})
            {
                const auto  wheel = doc->on_scroll(delta.width * sign, delta.height * sign, 70, 80, 70, 80);
                const auto& box   = wheel.scroll_box;
                ok &= check(box.x == 43_px && box.y == 53_px && box.width == (padded ? 132_px : 100_px) &&
                                box.height == (padded ? 108_px : 80_px),
                            "scroll damage covers the padding box, excludes borders, and stays put on reverse scroll");
                ok &= check(wheel.dx == delta.width * sign && wheel.dy == delta.height * sign,
                            "padding-box damage does not change the requested scroll increments");
            }
        }
    }

    {
        click_container container;
        const auto      doc = document::createFromString(
            "<!doctype html><style>body{margin:0}#scroll{position:absolute;left:40.75px;top:50.25px;"
            "width:100.5px;height:80.5px;padding:16px;border:1px solid black;overflow:auto}"
            "#child{width:300px;height:300px}</style><div id=scroll><div id=child></div></div>",
            &container);
        doc->render(800);
        const auto wheel = doc->on_scroll(0, 20, 70, 80, 70, 80);
        ok &= check(wheel.scroll_box.x == pixel_t(41.75f) && wheel.scroll_box.y == pixel_t(51.25f) &&
                        wheel.scroll_box.width == pixel_t(132.5f) && wheel.scroll_box.height == pixel_t(112.5f),
                    "scroll damage preserves fractional padding-box edges for outward rounding by the host");
    }

    {
        click_container container;
        const auto      doc = document::createFromString(
            "<!doctype html><style>body{margin:0}#outer{width:300px;height:200px;overflow:auto}"
            "#scroll{margin:20px 0 0 30px;width:100px;height:80px;padding:11px 13px 17px 19px;"
            "border:3px solid black;overflow:auto}#child{width:300px;height:300px}</style>"
            "<div id=outer><div id=scroll><div id=child></div></div><div style='height:500px'></div></div>",
            &container);
        doc->render(800);
        const auto outer  = doc->root()->select_one("#outer");
        ok               &= check(outer && outer->v_scroll(40_px) == 40_px, "the nested scroller's ancestor scrolls");
        const auto wheel  = doc->on_scroll(0, 20, 60, 40, 60, 40);
        ok &= check(wheel.scroll_box.x == 33_px && wheel.scroll_box.y == -17_px && wheel.scroll_box.width == 132_px &&
                        wheel.scroll_box.height == 108_px,
                    "nested scroll damage includes padding and applies ancestor scroll offsets");
    }

    {
        class offset_container : public click_container
        {
            void get_viewport(position& viewport) const override
            {
                viewport = {120, 160, 800, 600};
            }
        } container;
        const auto doc = document::createFromString(
            "<!doctype html><style>body{margin:0}#scroll{position:fixed;left:40px;top:50px;width:100px;"
            "height:80px;padding:11px 13px 17px 19px;border:3px solid black;overflow:auto}"
            "#child{width:300px;height:300px}</style><div id=scroll><div id=child></div></div>",
            &container);
        doc->render(800);
        const auto wheel = doc->on_scroll(20, 20, 190, 240, 70, 80);
        ok &= check(wheel.scroll_box.x == 163_px && wheel.scroll_box.y == 213_px && wheel.scroll_box.width == 132_px &&
                        wheel.scroll_box.height == 108_px,
                    "fixed scroll damage reports the padding box in document coordinates");
    }

    {
        click_container container;
        auto            doc = document::createFromString(
            "<style>body{margin:0}#clip{overflow:hidden;width:100px;height:60px;border-radius:10px}"
            "#kid{width:80px;height:40px;transform:scale(2);background:#ff0000}</style>"
            "<div id=clip><div id=kid></div></div>",
            &container);
        doc->render(800);
        doc->draw(0, 0, 0, nullptr);
        ok &= check(container.transform_pushes.size() == 1 && container.transform_depth == 0,
                    "a scaled element is drawn through one balanced push_transform/pop_transform pair");
        ok &= check(container.fill_clip_depths.size() == 1 && container.fill_clip_depths.front().size() == 1 &&
                        container.fill_clip_depths.front().front() == 0 &&
                        container.fill_clips.front().front() == position(0, 0, 100, 60),
                    "an ancestor overflow clip keeps depth 0 and document coordinates inside the transform");
    }

    {
        click_container container;
        auto            doc = document::createFromString(
            "<style>body{margin:0}#outer{width:100px;height:60px;transform:rotate(10deg);overflow:hidden}"
            "#kid{width:200px;height:40px;background:#ff0000}</style>"
            "<div id=outer><div id=kid></div></div>",
            &container);
        doc->render(800);
        doc->draw(0, 0, 0, nullptr);
        ok &= check(container.transform_pushes.size() == 1,
                    "a rotated overflow container draws through one transform pair");
        ok &= check(container.fill_clip_depths.size() == 1 && container.fill_clip_depths.front().size() == 1 &&
                        container.fill_clip_depths.front().front() == 1,
                    "the overflow clip of a transformed element is established inside its transform");
    }

    {
        click_container container;
        auto            doc =
            document::createFromString("<style>body{margin:0}#clip{overflow:hidden;width:120px;height:80px}"
                                       "#a{width:100px;height:60px;transform:rotate(5deg);overflow:hidden}"
                                       "#b{width:80px;height:40px;transform:scale(1.5);background:#ff0000}</style>"
                                       "<div id=clip><div id=a><div id=b></div></div></div>",
                                       &container);
        doc->render(800);
        doc->draw(0, 0, 0, nullptr);
        ok &= check(container.transform_pushes.size() == 2 && container.transform_depth == 0,
                    "nested transforms push and pop in balance");
        ok &= check(container.fill_clip_depths.size() == 1 &&
                        container.fill_clip_depths.front() == std::vector<int>{1, 0},
                    "nested clipping chains carry depths 1 and 0, innermost region first");
    }

    {
        click_container container;
        auto doc = document::createFromString("<style>body{margin:0}#clip{overflow:hidden;width:100px;height:60px}"
                                              "#kid{width:80px;height:40px;background:#ff0000}</style>"
                                              "<div id=clip><div id=kid></div></div>",
                                              &container);
        doc->render(800);
        doc->draw(0, 0, 0, nullptr);
        ok &=
            check(container.transform_pushes.empty() && container.fill_clip_depths.size() == 1 &&
                      container.fill_clip_depths.front().size() == 1 && container.fill_clip_depths.front().front() == 0,
                  "without transforms every clip region keeps depth 0");
    }

    // CSS 2.1 E.2 step 7.3: an in-flow block outline paints after in-flow blocks, floats and inline
    // content, but before positioned descendants.
    {
        click_container container;
        auto            doc = document::createFromString(
            "<!doctype html><style>body{margin:0}"
            "#page{position:relative;width:120px;height:120px}"
            "#under{position:absolute;left:0;top:0;width:120px;height:120px;background:#0000ff;z-index:-1}"
            "#box{outline:5px solid #ff0000;width:60px;height:60px;background:#00aa00}"
            "#flt{float:left;width:60px;height:60px;background:#00ffff}"
            "#pos{position:absolute;left:30px;top:30px;width:60px;height:60px;background:#ffff00}</style>"
            "<div id=page><div id=under></div><div id=box></div><div id=flt></div><div id=pos></div></div>",
            &container);
        doc->render(800);
        container.paint_events.clear();
        doc->draw(0, 0, 0, nullptr);
        ok &= check(container.paint_events == std::vector<std::string>{"fill", "fill", "fill", "border", "fill"},
                    "an in-flow block outline paints above floats and in-flow content before positioned "
                    "descendants");
    }

    // CSS UI 4 / CSS 2.1 E.2 outline stage: an inline outline paints after later inline sibling
    // content, and before positioned descendants.
    {
        click_container container;
        auto            doc = document::createFromString(
            "<!doctype html><style>body{margin:0}"
            "#outlined{outline:20px solid #ff0000}#later{color:#00ff00}"
            "#pos{position:absolute;left:0;top:0;width:10px;height:10px;background:#0000ff}</style>"
            "<div><span id=outlined>Filler</span><span id=later>FAIL</span></div><div id=pos></div>",
            &container);
        doc->render(800);
        container.paint_events.clear();
        doc->draw(0, 0, 0, nullptr);
        int last_text = -1;
        int border    = -1;
        int fill      = -1;
        for(size_t i = 0; i < container.paint_events.size(); i++)
        {
            if(container.paint_events[i] == "text")
            {
                last_text = static_cast<int>(i);
            } else if(container.paint_events[i] == "border" && border < 0)
            {
                border = static_cast<int>(i);
            } else if(container.paint_events[i] == "fill" && fill < 0)
            {
                fill = static_cast<int>(i);
            }
        }
        ok &= check(border >= 0, "the inline span outline was not painted");
        ok &= check(last_text >= 0 && border > last_text,
                    "an inline outline must paint after later inline sibling text");
        ok &= check(fill >= 0 && border < fill,
                    "an inline outline must paint before positioned descendants");
    }

    // CSS 2.1 11.2: a descendant of a hidden element restores visibility and is painted and hit-tested.
    {
        click_container container;
        auto            doc =
            document::createFromString("<!doctype html><style>body{margin:0}"
                                       "#hidden{width:60px;height:60px;background:#ff0000;visibility:hidden}"
                                       "#shown{width:20px;height:20px;background:#0000ff;visibility:visible}</style>"
                                       "<div id=hidden><div id=shown></div></div>",
                                       &container);
        doc->render(800);
        doc->draw(0, 0, 0, nullptr);
        ok &= check(container.fills == std::vector<web_color>{web_color(0, 0, 255)},
                    "only the visible descendant of a hidden block may paint");
        ok &= check(hover_id(doc, 5, 5) == "shown", "a visible descendant of a hidden block must be hit-testable");
        ok &= check(hover_id(doc, 50, 50) != "hidden", "a hidden block must not be hit-tested itself");
    }

    // The visibility override also works inside an inline formatting context.
    {
        click_container container;
        auto            doc = document::createFromString("<!doctype html><style>body{margin:0}"
                                                         "#hidden{background:#ff0000;visibility:hidden}"
                                                         "#shown{background:#00ff00;visibility:visible}</style>"
                                                         "<div id=hidden><span id=shown>X</span></div>",
                                                         &container);
        doc->render(800);
        doc->draw(0, 0, 0, nullptr);
        ok &= check(container.fills == std::vector<web_color>{web_color(0, 255, 0)},
                    "a visible inline descendant of a hidden inline parent may paint its background");
        ok &= check(hover_id(doc, 2, 2) == "shown",
                    "a visible inline descendant of a hidden inline parent must be hit-testable");
    }

    // A hidden stacking context still paints visible descendants inside its opacity layer.
    {
        click_container container;
        auto            doc = document::createFromString(
            "<!doctype html><style>body{margin:0}#page{position:relative;width:100px;height:100px}"
            "#hidden{position:absolute;left:10px;top:10px;width:50px;height:50px;background:#ff0000;"
            "visibility:hidden;opacity:0.5}"
            "#shown{width:20px;height:20px;background:#0000ff;visibility:visible}</style>"
            "<div id=page><div id=hidden><div id=shown></div></div></div>",
            &container);
        doc->render(800);
        doc->draw(0, 0, 0, nullptr);
        ok &= check(container.fills == std::vector<web_color>{web_color(0, 0, 255)} &&
                        container.opacity_pushes == std::vector<float>{0.5f} &&
                        container.fill_depths == std::vector<int>{1},
                    "a visible descendant of a hidden opacity element paints inside the element's layer");
        ok &= check(hover_id(doc, 15, 15) == "shown",
                    "a visible descendant of a hidden positioned element must be hit-testable");
        ok &= check(hover_id(doc, 55, 55) != "hidden", "a hidden positioned element must not be hit-tested itself");
    }

    // visibility:collapse removes table columns from painting (CSS 2.1 17.5.5).
    {
        click_container container;
        auto            doc =
            document::createFromString("<!doctype html><style>body{margin:0}"
                                       "#table{display:table;table-layout:fixed;border-spacing:0}"
                                       "#col{display:table-column;visibility:collapse}"
                                       "#row{display:table-row}"
                                       "#cell{display:table-cell;width:50px;height:40px;background:#ff0000}</style>"
                                       "<div id=table><div id=col></div><div id=row><div id=cell></div></div></div>",
                                       &container);
        doc->render(800);
        doc->draw(0, 0, 0, nullptr);
        ok              &= check(container.fills.empty(), "a cell in a collapsed column must not be painted");
        const auto cell  = doc->root()->select_one("#cell");
        ok              &= check(cell && cell->get_placement().width == 0_px && cell->get_placement().height == 40_px,
                                 "a collapsed column takes no width while the row keeps the cell's height");
        ok              &= check(hover_id(doc, 5, 5) != "cell", "a cell in a collapsed column must not be hit-tested");
    }

    // A hidden row or cell still paints its visibility:visible descendants.
    {
        click_container container;
        auto            doc = document::createFromString(
            "<!doctype html><style>body{margin:0}table{border-spacing:0}"
            "td{padding:0;width:20px;height:20px}"
            "tr.hidden{visibility:hidden}"
            "td.visible{visibility:visible;background:#00ff00}"
            "td.hidden{visibility:hidden;background:#ff0000}"
            "span.mark{display:inline-block;width:10px;height:10px;background:#0000ff;visibility:visible}</style>"
            "<table><tr class=hidden><td class=visible id=v></td>"
            "<td class=hidden id=h><span class=mark id=s></span></td></tr></table>",
            &container);
        doc->render(800);
        doc->draw(0, 0, 0, nullptr);
        ok &= check(container.fills == std::vector<web_color>{web_color(0, 255, 0), web_color(0, 0, 255)},
                    "a hidden row and cell must paint visible-override cells and descendants");
        ok &= check(hover_id(doc, 5, 5) == "v", "a visible cell in a hidden row must be hit-testable");
        ok &= check(hover_id(doc, 25, 12) == "s", "a visible descendant of a hidden cell must be hit-testable");
        ok &= check(hover_id(doc, 35, 15) != "h", "a hidden cell must not be hit-tested itself");
    }

    // A viewport-fixed subtree is fixed to the viewport and does not extend scrollable overflow.
    {
        click_container container;
        auto            doc = document::createFromString(
            "<!doctype html><style>html,body{margin:0}body{width:800px;height:100px}"
            "#drawer{position:fixed;right:0;top:0;width:200px;height:80px;transform:translateX(100%)}"
            "#panel{width:300px;height:400px}</style>"
            "<div id=drawer><div id=panel></div></div>",
            &container);
        doc->render(800);
        ok                &= check(doc->width() == 800_px && doc->height() == 100_px,
                                   "a fixed subtree must not extend the document's scrollable overflow");
        const auto drawer  = doc->root()->select_one("#drawer");
        ok &=
            check(drawer && drawer->get_placement().x == 800_px, "fixed subtree translations still move the fixed box");
    }

    {
        click_container container;
        auto            doc = document::createFromString(
            "<!doctype html><style>html,body{margin:0}body{width:800px;height:100px}"
            "#drawer{position:fixed;right:0;top:0;width:200px;transform:translateX(100%);white-space:nowrap}</style>"
            "<div id=drawer>" +
                std::string(400, 'x') + "</div>",
            &container);
        doc->render(800);
        ok &= check(doc->width() == 800_px && doc->height() == 100_px,
                    "inline boxes in a fixed subtree must not extend document scrollable overflow");
    }

    {
        click_container container;
        auto            doc =
            document::createFromString("<!doctype html><style>html,body{margin:0}body{width:800px;height:100px}"
                                       "#scroll{width:100px;height:100px;overflow:auto}"
                                       "#fixed{position:fixed;left:300px;top:0;width:200px;height:50px}"
                                       "#fixed div{width:500px;height:50px}#tall{width:50px;height:200px}</style>"
                                       "<div id=scroll><div id=fixed><div></div></div><div id=tall></div></div>",
                                       &container);
        doc->render(800);
        const auto scroll  = doc->root()->select_one("#scroll");
        ok                &= check(scroll && scroll->get_render_item() && scroll->h_scroll(1000_px) == 0_px &&
                                       scroll->v_scroll(1000_px) == 100_px,
                                   "a fixed subtree must not extend a scroll container's scrollable overflow");
        ok                &= check(doc->width() == 800_px && doc->height() == 100_px,
                                   "a fixed subtree inside a scroll container must not extend document overflow");
    }

    {
        click_container container;
        auto doc = document::createFromString("<!doctype html><style>html,body{margin:0}body{width:800px;height:100px}"
                                              "#wrap{transform:translateX(0)}"
                                              "#fixed{position:fixed;left:800px;top:0;width:100px;height:50px}</style>"
                                              "<div id=wrap><div id=fixed></div></div>",
                                              &container);
        doc->render(800);
        ok &= check(doc->width() == 900_px && doc->height() == 100_px,
                    "a fixed box contained by a transformed ancestor still contributes to document overflow");
    }

    {
        click_container container;
        auto doc = document::createFromString("<!doctype html><style>html,body{margin:0}body{width:800px;height:100px}"
                                              "#box{width:100px;height:50px;transform:translateX(800px)}</style>"
                                              "<div id=box></div>",
                                              &container);
        doc->render(800);
        ok &= check(doc->width() == 900_px && doc->height() == 100_px,
                    "an in-flow translated box still contributes to document overflow");
    }

    return ok ? 0 : 1;
}
