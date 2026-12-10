#include "litehtml/document.h"
#include "grid_test_container.h"
#include <iostream>
#include <optional>
#include <string>
#include <utility>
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

    class svg_container : public grid_test_container
    {
      public:
        struct draw_record
        {
            litehtml::svg_paint fill;
            litehtml::web_color current_color;
        };

        std::vector<std::string> sources;
        std::vector<draw_record> draws;

        litehtml::uint_ptr svg_load(const char* svg_code) override
        {
            sources.emplace_back(svg_code);
            return static_cast<litehtml::uint_ptr>(sources.size());
        }
        litehtml::size svg_size(litehtml::uint_ptr) override
        {
            return {16, 16};
        }
        void svg_draw(litehtml::uint_ptr, litehtml::uint_ptr, const litehtml::position&,
                      const litehtml::web_color& current_color, const litehtml::svg_paint& fill,
                      const litehtml::clipping*) override
        {
            draws.push_back({fill, current_color});
        }
    };

    // Renders one page and returns the fill and color received by svg_draw().
    std::optional<svg_container::draw_record> drawn_fill(svg_container& container, const std::string& style,
                                                         const std::string& body)
    {
        const auto doc = litehtml::document::createFromString(
            "<!doctype html><style>body{margin:0}" + style + "</style>" + body, &container);
        doc->render(800);
        doc->draw(0, 0, 0, nullptr);
        if(container.draws.size() != 1)
        {
            return std::nullopt;
        }
        return container.draws.back();
    }

    bool fill_property_tests()
    {
        using namespace litehtml;
        bool ok = true;

        {
            svg_container container;
            const auto    draw  = drawn_fill(container, "svg{display:block;fill:red}",
                                             "<svg width='16' height='16' fill='currentColor'></svg>");
            ok                 &= check(draw && draw->fill == svg_paint(web_color(255, 0, 0)),
                                        "a stylesheet fill should override the fill presentation attribute");
            ok                 &= check(container.sources.size() == 1, "the svg element should be loaded once");
        }
        {
            svg_container container;
            const auto    draw =
                drawn_fill(container, "svg{display:block}", "<svg width='16' height='16' fill='lime'></svg>");
            ok &= check(draw && draw->fill == svg_paint(web_color(0, 255, 0)),
                        "an attribute-only fill should use the presentation attribute");
        }
        {
            svg_container container;
            const auto    draw =
                drawn_fill(container, "svg{display:block}",
                           "<svg width='16' height='16' fill='currentColor' style='color:#123456'></svg>");
            ok &= check(draw && draw->fill == svg_paint(web_color(0x12, 0x34, 0x56)) &&
                            draw->current_color == web_color(0x12, 0x34, 0x56),
                        "fill currentColor should be resolved against the computed color before svg_draw");
        }
        {
            svg_container container;
            const auto    draw =
                drawn_fill(container, "div{color:#123456}svg{display:block;fill:currentColor}",
                           "<div><svg width='16' height='16'></svg></div>");
            ok &= check(draw && draw->fill == svg_paint(web_color(0x12, 0x34, 0x56)),
                        "a stylesheet fill currentColor should resolve against the inherited color");
        }
        {
            svg_container container;
            const auto    draw =
                drawn_fill(container, "svg{display:block;fill:currentColor}", "<svg width='16' height='16'></svg>");
            ok &= check(draw && draw->fill == svg_paint(web_color::black),
                        "fill currentColor should resolve to the initial black color");
        }
        {
            svg_container container;
            const auto    draw  = drawn_fill(container, "div{fill:teal}svg{display:block}",
                                             "<div><svg width='16' height='16'></svg></div>");
            ok                 &= check(draw && draw->fill == svg_paint(web_color(0, 128, 128)),
                                        "fill should be inherited from an ancestor");
        }
        {
            svg_container container;
            const auto    draw =
                drawn_fill(container, "svg{display:block;fill:none}", "<svg width='16' height='16'></svg>");
            ok &= check(draw && draw->fill.type == svg_paint::paint_none, "fill none should be passed to svg_draw");
        }
        {
            svg_container container;
            const auto draw  = drawn_fill(container, "svg{display:block;fill:url(#grad)}",
                                          "<svg width='16' height='16'><defs><linearGradient id='grad'/></defs></svg>");
            ok              &= check(draw && draw->fill.type == svg_paint::paint_url && draw->fill.url == "#grad",
                                     "fill url() should be passed to svg_draw");
        }
        {
            svg_container container;
            const auto    draw  = drawn_fill(container, "svg{display:block;fill:red}",
                                             "<svg width='16' height='16' style='fill:blue'></svg>");
            ok                 &= check(draw && draw->fill == svg_paint(web_color(0, 0, 255)),
                                        "an inline style should override a stylesheet fill");
        }
        {
            svg_container container;
            const auto    draw = drawn_fill(container, "svg{display:block;fill:notacolor}",
                                            "<svg width='16' height='16' fill='lime'></svg>");
            ok &= check(draw && draw->fill == svg_paint(web_color(0, 255, 0)),
                        "an invalid stylesheet fill should be dropped and the presentation attribute kept");
        }
        {
            svg_container container;
            const auto    draw  = drawn_fill(container, "svg{display:block;fill:rgba(0,0,255,0.5)}",
                                             "<svg width='16' height='16'></svg>");
            ok                 &= check(draw && draw->fill.type == svg_paint::paint_color &&
                                            draw->fill.color == web_color(0, 0, 255, 128),
                                        "fill should keep the color alpha for the container");
        }
        {
            svg_container container;
            const auto    draw  = drawn_fill(container, "svg{display:block}", "<svg width='16' height='16'></svg>");
            ok                 &= check(draw && draw->fill == svg_paint(web_color::black),
                                        "fill should start at the initial black value");
        }
        return ok;
    }
} // namespace

int main()
{
    const bool ok = fill_property_tests();
    return ok ? 0 : 1;
}
