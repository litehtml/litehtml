// Regression tests for the render state that document::render() caches between calls:
// the intrinsic sizes, the layout feature flags used by the post-layout passes, and
// document::render_if_needed().

#include "grid_test_container.h"
#include "litehtml/document.h"
#include "litehtml/render_item.h"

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

    // Test container with media features the test can change, like a browser window resize.
    class cache_test_container : public grid_test_container
    {
      public:
        litehtml::media_features media;

        cache_test_container()
        {
            media.type        = litehtml::media_type_screen;
            media.width       = 800;
            media.height      = 600;
            media.resolution  = 96;
            media.hover       = litehtml::media_hover_hover;
            media.any_hover   = litehtml::media_hover_hover;
            media.pointer     = litehtml::media_pointer_fine;
            media.any_pointer = litehtml::media_pointer_fine;
        }

        void get_media_features(litehtml::media_features& features) const override
        {
            features = media;
        }

        void get_viewport(litehtml::position& viewport) const override
        {
            viewport = litehtml::position(0, 0, media.width, media.height);
        }

        const std::function<void(const litehtml::position&)> redraw = [](const litehtml::position&) {};
    };

    litehtml::pixel_t box_width(litehtml::document& doc, const char* selector)
    {
        const auto el = doc.root()->select_one(selector);
        return el ? el->get_placement().width : litehtml::pixel_t(0);
    }

    class image_flag_container : public cache_test_container
    {
      public:
        bool redraw_on_ready = false;
        int  loads           = 0;

        litehtml::uint_ptr load_image(const std::string&, const std::string&, bool redraw) override
        {
            ++loads;
            redraw_on_ready = redraw;
            return 1;
        }
    };
} // namespace

int main()
{
    using namespace litehtml;
    bool ok = true;

    // Repeated renders of an unchanged document produce the same layout.
    {
        cache_test_container container;
        const auto doc = document::createFromString("<style>body{margin:0;font-size:16px}#box{width:100px;height:20px}"
                                                    "#inner{display:inline-block;width:50px;height:10px}</style>"
                                                    "<div id=box><span id=inner>x</span></div>",
                                                    &container);

        doc->render(800);
        const auto first_size  = doc->root()->get_placement();
        const auto first_inner = doc->root()->select_one("#inner")->get_placement();

        doc->render(800);
        ok &= check(doc->root()->get_placement().width == first_size.width &&
                        doc->root()->get_placement().height == first_size.height,
                    "a repeated render must keep the document size");
        ok &= check(doc->root()->select_one("#inner")->get_placement().y == first_inner.y,
                    "a repeated render must keep the element placements");
    }

    // A width change re-lays out content whose intrinsic size depends on the containing block, and
    // rendering the original width again restores the original layout.
    {
        cache_test_container container;
        const auto           doc = document::createFromString(
            "<style>body{margin:0;font-size:16px}"
            "#box{display:inline-block;width:50%;height:20px}"
            "#min{width:min-content} #min span{display:inline-block;width:40px;height:10px}</style>"
            "<div id=box></div><div id=min><span></span></div>",
            &container);

        doc->render(800);
        const auto wide_box      = box_width(*doc, "#box");
        const auto wide_document = doc->height();

        doc->render(300);
        ok &= check(box_width(*doc, "#box") < wide_box, "a narrower render width must resize a percentage box");
        ok &= check(doc->height() >= wide_document, "a narrower render width must not lose content");

        doc->render(800);
        ok &= check(box_width(*doc, "#box") == wide_box, "rendering the original width must restore the box size");
        ok &= check(doc->height() == wide_document, "rendering the original width must restore the document height");
    }

    // A style change applied by :hover is picked up by the next full render.
    {
        cache_test_container container;
        const auto           doc =
            document::createFromString("<style>body{margin:0;font-size:16px}"
                                       "#box{width:100px;height:20px;background:#eee}#box:hover{width:150px}</style>"
                                       "<div id=box></div><div style=\"height:10px\"></div>",
                                       &container);

        doc->render(800);
        ok &= check(box_width(*doc, "#box") == 100_px, "the box starts with its base width");

        ok &= check(doc->on_mouse_over(10, 10, 10, 10, container.redraw), "hovering the box changes its style");
        ok &= check(box_width(*doc, "#box") == 150_px, "the hovered box is re-laid out in place");

        doc->render(800);
        ok &= check(box_width(*doc, "#box") == 150_px, "a full render after the hover must keep the hovered width");

        doc->on_mouse_leave(container.redraw);
        doc->render(800);
        ok &= check(box_width(*doc, "#box") == 100_px, "leaving the hover and rendering again restores the width");
    }

    // A media change is picked up by the next render: media queries are part of the cached styles.
    {
        cache_test_container container;
        const auto           doc = document::createFromString("<style>body{margin:0;font-size:16px}"
                                                              "#box{width:100px;height:20px}"
                                                              "@media (min-width:600px){#box{width:300px}}"
                                                              "@media (max-width:599px){#box{width:50px}}</style>"
                                                              "<div id=box></div>",
                                                              &container);

        doc->render(800);
        ok &= check(box_width(*doc, "#box") == 300_px, "the wide media query applies first");

        container.media.width  = 500;
        ok                    &= check(doc->media_changed(), "the media change must be detected");
        doc->render(800);
        ok &= check(box_width(*doc, "#box") == 50_px, "the media change must re-apply the styles before the render");

        container.media.width = 800;
        doc->media_changed();
        doc->render(800);
        ok &= check(box_width(*doc, "#box") == 300_px, "switching the media back must restore the wide layout");
    }

    // render_if_needed() skips the layout when nothing changed and runs it after a change.
    {
        cache_test_container container;
        const auto doc = document::createFromString("<style>body{margin:0;font-size:16px}"
                                                    "#box{width:100px;height:20px}#box:hover{width:150px}</style>"
                                                    "<div id=box></div><div style=\"height:10px\"></div>",
                                                    &container);

        const auto first_result = doc->render_if_needed(800);
        const auto first_gen    = doc->layout_generation();
        ok &= check(box_width(*doc, "#box") == 100_px, "render_if_needed must lay out an unrendered document");

        const auto second_result = doc->render_if_needed(800);
        ok &= check(second_result == first_result, "an unchanged render_if_needed must return the previous result");
        ok &= check(doc->layout_generation() == first_gen, "an unchanged render_if_needed must not lay out again");

        doc->render(800);
        ok &= check(doc->layout_generation() == first_gen + 1, "render must always lay out");

        doc->on_mouse_over(10, 10, 10, 10, container.redraw);
        doc->render_if_needed(800);
        ok &= check(box_width(*doc, "#box") == 150_px, "render_if_needed must lay out after a style change");

        // A viewport height change invalidates the cached state as well.
        container.media.height = 700;
        doc->render_if_needed(800);
        ok &= check(box_width(*doc, "#box") == 150_px, "render_if_needed must keep the current style state");
    }

    // An image load is redraw-only only when its box cannot depend on the decoded image dimensions.
    // Percentage sizes resolve against their containing block, while intrinsic limits or a
    // percentage max-height can make layout read the decoded image dimensions.
    {
        const auto redraw_only = [&ok](const char* markup) {
            image_flag_container container;
            document::createFromString(markup, &container);
            ok &= check(container.loads == 1, "the image source must request a load");
            return container.redraw_on_ready;
        };

        ok &= check(!redraw_only("<!doctype html><img src=x style='width:100%;height:100%'>"),
                    "a percentage-sized image must request layout when decoded");
        ok &= check(!redraw_only("<!doctype html><img src=x style='width:50%;height:50px'>"),
                    "a percentage width can still contribute its intrinsic size to layout");
        ok &= check(!redraw_only("<!doctype html><img src=x style='width:100px;height:50px;max-height:10%'>"),
                    "a percentage max-height can resolve against the image height");
        ok &= check(!redraw_only("<!doctype html><img src=x style='width:100px;height:50px;min-width:min-content'>"),
                    "an intrinsic minimum width makes layout depend on the image");
        ok &= check(redraw_only("<!doctype html><img src=x style='width:100px;height:50px'>"),
                    "an image with fixed absolute dimensions only needs a redraw");
        ok &= check(redraw_only("<!doctype html><img src=x style='width:100px;height:50px;max-width:100%'>"),
                    "a percentage max-width with fixed dimensions only needs a redraw");
        ok &= check(redraw_only("<!doctype html><img src=x width=100 height=50>"),
                    "HTML width and height attributes still make an image redraw-only");
        ok &= check(!redraw_only("<!doctype html><input type=image src=x style='width:100%;height:100%'>"),
                    "a percentage-sized image input must request layout when decoded");
        ok &= check(redraw_only("<!doctype html><input type=image src=x style='width:100px;height:50px'>"),
                    "a fixed-size image input only needs a redraw");
    }

    // A middle aligned table cell whose laid out content is kept stays where its alignment puts it
    // when the table is laid out again: a floated table in a cell is measured, then laid out, and
    // the second pass moved the already aligned content down a second time.
    {
        cache_test_container container;
        const auto           doc =
            document::createFromString("<style>body{margin:0}table{border-spacing:0}td{padding:0;vertical-align:middle}"
                                       "p{margin:16px 0;border-top:1px solid #000}</style>"
                                       "<table><tr><td><div><table align=left><tr><td id=cell><p id=para></p></td></tr>"
                                       "<tr><td style='width:600px'></td></tr></table></div></td></tr></table>",
                                       &container);
        doc->render(800);

        const auto cell = doc->root()->select_one("#cell")->get_placement();
        const auto para = doc->root()->select_one("#para")->get_placement();
        ok &= check(cell.y == 0_px && cell.height == 33_px, "the cell is as tall as its paragraph and margins");
        // The paragraph's content box: below its 16px margin and 1px border
        ok &= check(para.y - cell.y == 17_px, "content that fills its cell must not be moved by middle alignment");

        doc->render(800);
        ok &= check(doc->root()->select_one("#para")->get_placement().y == para.y,
                    "a repeated render must not move the aligned cell content");
    }

    if(ok)
    {
        std::cout << "render cache tests passed\n";
    }
    return ok ? 0 : 1;
}
