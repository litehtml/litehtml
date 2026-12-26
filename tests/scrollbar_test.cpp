#include "grid_test_container.h"
#include "litehtml/document.h"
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

    struct drawn_bar
    {
        litehtml::scrollbar_type        type;
        litehtml::position              pos;
        litehtml::position              thumb;
        std::vector<litehtml::position> clips;
    };

    class scrollbar_container : public grid_test_container
    {
      public:
        std::vector<drawn_bar>                               bars;
        const std::function<void(const litehtml::position&)> redraw = [](const litehtml::position&) {};

        void draw_scrollbar(litehtml::uint_ptr /*hdc*/, litehtml::scrollbar_type type, const litehtml::position& pos,
                            const litehtml::position& thumb_pos, const litehtml::web_color& /*color_track*/,
                            const litehtml::web_color& /*color_thumb*/, const litehtml::clipping* clip) override
        {
            bars.push_back({type, pos, thumb_pos, {}});
            litehtml::clipping::apply(
                clip, [this](const litehtml::clipping& region) { bars.back().clips.push_back(region.pos()); });
        }

        void draw(const litehtml::document::ptr& doc, const litehtml::position* clip = nullptr)
        {
            bars.clear();
            doc->draw(0, 0, 0, clip);
        }

        const drawn_bar* find(litehtml::scrollbar_type type) const
        {
            for(const auto& bar : bars)
            {
                if(bar.type == type)
                {
                    return &bar;
                }
            }
            return nullptr;
        }
    };
} // namespace

int main()
{
    using namespace litehtml;
    bool ok = true;

    scrollbar_container container;
    const auto          doc = document::createFromString(
        "<style>body{margin:0}#scroller{width:200px;height:100px;overflow:auto}"
        "#content{width:400px;height:400px}</style>"
        "<div id=scroller><div id=content></div></div>",
        &container);
    doc->render(800);

    container.draw(doc);
    ok &= check(container.bars.empty(), "no scrollbars should be drawn without a pointer over the scroller");

    // The pointer over the scrollable content shows the thin thumb-only bars on both axes.
    doc->on_mouse_over(50, 40, 50, 40, container.redraw);
    container.draw(doc);
    const auto* content_vthin = container.find(scrollbar_vertical_thin);
    const auto* content_hthin  = container.find(scrollbar_horizontal_thin);
    ok                        &= check(container.bars.size() == 2 && content_vthin && content_hthin,
                                       "hovering the content should show both bars as thin");
    if(content_vthin && content_hthin)
    {
        const std::vector<position> scrollport_only{position(0, 0, 200, 100)};
        ok &= check(content_vthin->pos.width == 4_px && content_hthin->pos.height == 4_px,
                    "thin bars should use the thin width on their own axis");
        ok &= check(content_vthin->clips == scrollport_only && content_hthin->clips == scrollport_only,
                    "hovered scrollbars should be clipped to the scrollport padding box");
    }

    // The pointer on the vertical strip makes only the vertical bar default.
    doc->on_mouse_over(194, 40, 194, 40, container.redraw);
    container.draw(doc);
    const auto* strip_vdefault = container.find(scrollbar_vertical);
    const auto* strip_hthin    = container.find(scrollbar_horizontal_thin);
    ok &= check(strip_vdefault && strip_hthin && !container.find(scrollbar_horizontal),
                "hovering the vertical strip should make only the vertical bar default");
    if(strip_vdefault && strip_hthin)
    {
        ok &= check(strip_vdefault->pos.width == 12_px && strip_hthin->pos.height == 4_px,
                    "the vertical bar should be default width while the horizontal bar stays thin");
    }

    // Moving to the horizontal strip flips the default bar to that axis.
    doc->on_mouse_over(50, 94, 50, 94, container.redraw);
    container.draw(doc);
    const auto* strip2_vthin    = container.find(scrollbar_vertical_thin);
    const auto* strip2_hdefault = container.find(scrollbar_horizontal);
    ok &= check(strip2_vthin && strip2_hdefault && !container.find(scrollbar_vertical),
                "hovering the horizontal strip should make only the horizontal bar default");
    if(strip2_vthin && strip2_hdefault)
    {
        ok &= check(strip2_vthin->pos.width == 4_px && strip2_hdefault->pos.height == 12_px,
                    "the horizontal bar should be default width while the vertical bar stays thin");
    }

    // Dragging the vertical thumb keeps the other axis thin while the pointer leaves the strip.
    doc->on_lbutton_down(194, 10, 194, 10, container.redraw);
    doc->on_mouse_over(194, 50, 194, 50, container.redraw);
    container.draw(doc);
    ok &= check(container.find(scrollbar_vertical) && container.find(scrollbar_horizontal_thin) &&
                    !container.find(scrollbar_horizontal),
                "dragging the vertical thumb should keep the horizontal bar thin");
    doc->on_lbutton_up(194, 50, 194, 50, container.redraw);
    container.draw(doc);
    ok &= check(container.find(scrollbar_vertical) && container.find(scrollbar_horizontal_thin) &&
                    !container.find(scrollbar_horizontal),
                "releasing the vertical thumb over its strip should keep the horizontal bar thin");

    // Leaving the document clears both bars.
    doc->on_mouse_leave(container.redraw);
    container.draw(doc);
    ok &= check(container.bars.empty(), "leaving the document should hide both bars");

    {
        scrollbar_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}#outer{width:200px;height:100px;overflow:auto}"
            "#spacer{height:60px}#inner{width:150px;height:150px;overflow:auto}"
            "#content{width:300px;height:400px}</style>"
            "<div id=outer><div id=spacer></div><div id=inner><div id=content></div></div></div>",
            &container);
        doc->render(800);
        doc->on_mouse_over(20, 70, 20, 70, container.redraw);
        container.draw(doc);
        const auto* vertical = container.find(scrollbar_vertical_thin);
        ok &= check(vertical &&
                        vertical->clips == std::vector<position>{position(0, 60, 150, 150), position(0, 0, 200, 100)},
                    "a nested scrollbar should be clipped by the scrollport and ancestor overflow");

        const position doc_clip(0, 0, 300, 150);
        container.draw(doc, &doc_clip);
        vertical  = container.find(scrollbar_vertical_thin);
        ok       &= check(vertical && vertical->clips == std::vector<position>{position(0, 60, 150, 150),
                                                                               position(0, 0, 200, 100), doc_clip},
                          "the document clip should remain outermost in the scrollbar clipping chain");
    }

    {
        scrollbar_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}#outer{position:relative;width:200px;height:100px;overflow:hidden}"
            "#between{width:180px;height:90px;overflow:hidden}"
            "#scroller{position:absolute;left:10px;top:10px;width:100px;height:80px;overflow:auto}"
            "#content{width:200px;height:200px}</style>"
            "<div id=outer><div id=between><div id=scroller><div id=content></div></div></div></div>",
            &container);
        doc->render(800);
        doc->on_mouse_over(20, 20, 20, 20, container.redraw);
        container.draw(doc);
        const auto* vertical = container.find(scrollbar_vertical_thin);
        ok &= check(vertical &&
                        vertical->clips == std::vector<position>{position(10, 10, 100, 80), position(0, 0, 200, 100)},
                    "an absolute scroll container should skip clips below its containing block");
    }

    {
        scrollbar_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}#outer{width:200px;height:100px;overflow:hidden}"
            "#scroller{position:fixed;left:10px;top:10px;width:100px;height:80px;overflow:auto}"
            "#content{width:200px;height:200px}</style>"
            "<div id=outer><div id=scroller><div id=content></div></div></div>",
            &container);
        doc->render(800);
        doc->on_mouse_over(20, 20, 20, 20, container.redraw);
        container.draw(doc);
        const auto* vertical  = container.find(scrollbar_vertical_thin);
        ok                   &= check(vertical && vertical->clips == std::vector<position>{position(10, 10, 100, 80)},
                                      "a viewport-fixed scroll container should ignore ancestor overflow clips");
    }

    {
        scrollbar_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}"
            "#section{border-bottom:1px solid #e6e8ea;text-align:center;overflow:hidden;line-height:0}"
            "#wrap{display:inline-block;overflow-x:hidden;white-space:nowrap;margin-bottom:-1px}"
            "#item{position:relative;width:200px;height:42px}"
            "#item::before{content:'';position:absolute;left:0;top:50%;width:1px;height:30px;"
            "transform:translateY(-50%)}</style>"
            "<section id=section><div id=wrap><div id=item></div></div></section>",
            &container);
        doc->render(800);
        doc->on_mouse_over(400, 20, 400, 20, container.redraw);
        container.draw(doc);
        ok &= check(container.bars.empty(),
                    "hovering an item with a contained absolute transformed box should show no scrollbar");
    }

    return ok ? 0 : 1;
}
