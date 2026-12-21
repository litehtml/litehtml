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
        litehtml::scrollbar_type type;
        litehtml::position       pos;
        litehtml::position       thumb;
    };

    class scrollbar_container : public grid_test_container
    {
      public:
        std::vector<drawn_bar> bars;
        const std::function<void(const litehtml::position&)> redraw = [](const litehtml::position&) {};

        void draw_scrollbar(litehtml::uint_ptr /*hdc*/, litehtml::scrollbar_type type, const litehtml::position& pos,
                            const litehtml::position& thumb_pos, const litehtml::web_color& /*color_track*/,
                            const litehtml::web_color& /*color_thumb*/, const litehtml::clipping* /*clip*/) override
        {
            bars.push_back({type, pos, thumb_pos});
        }

        void draw(const litehtml::document::ptr& doc)
        {
            bars.clear();
            doc->draw(0, 0, 0, nullptr);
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
    const auto* content_hthin = container.find(scrollbar_horizontal_thin);
    ok &= check(container.bars.size() == 2 && content_vthin && content_hthin,
                "hovering the content should show both bars as thin");
    if(content_vthin && content_hthin)
    {
        ok &= check(content_vthin->pos.width == 4_px && content_hthin->pos.height == 4_px,
                    "thin bars should use the thin width on their own axis");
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

    return ok ? 0 : 1;
}
