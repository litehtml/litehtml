#include "litehtml/css_parser.h"
#include "litehtml/document.h"
#include "litehtml/html_tag.h"
#include "litehtml/render_item.h"
#include "litehtml/style.h"
#include "grid_test_container.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <map>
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

    bool near(float actual, float expected)
    {
        const bool match = std::abs(actual - expected) < 0.01f;
        if(!match)
        {
            std::cerr << "actual " << actual << ", expected " << expected << '\n';
        }
        return match;
    }

    bool parse(const std::string& text, litehtml::css_length& result, int options = litehtml::f_length_percentage)
    {
        auto tokens = litehtml::normalize(text, litehtml::f_componentize | litehtml::f_remove_whitespace);
        return tokens.size() == 1 && result.from_token(tokens[0], options);
    }

    class math_container : public grid_test_container
    {
      public:
        int                                                  viewport_width   = 800;
        int                                                  image_size_calls = 0;
        mutable int                                          viewport_calls   = 0;
        litehtml::position                                   image_box;
        std::vector<litehtml::background_layer::color_point> stops;
        litehtml::uint_ptr create_font(const litehtml::font_description& description, const litehtml::document* doc,
                                       litehtml::font_metrics* metrics) override
        {
            const auto font   = grid_test_container::create_font(description, doc, metrics);
            metrics->x_height = description.size / 2;
            metrics->ch_width = description.size / 4;
            return font;
        }
        void get_media_features(litehtml::media_features& media) const override
        {
            grid_test_container::get_media_features(media);
            media.width = viewport_width;
        }
        void get_viewport(litehtml::position& viewport) const override
        {
            ++viewport_calls;
            grid_test_container::get_viewport(viewport);
            viewport.width = viewport_width;
        }
        void get_image_size(litehtml::uint_ptr, litehtml::size& size) override
        {
            ++image_size_calls;
            size = {10, 10};
        }
        void draw_image(litehtml::uint_ptr, const litehtml::background_layer& layer, litehtml::uint_ptr,
                        const litehtml::clipping*) override
        {
            image_box = layer.origin_box;
        }
        void draw_linear_gradient(litehtml::uint_ptr, const litehtml::background_layer&,
                                  const litehtml::background_layer::linear_gradient& gradient,
                                  const litehtml::clipping*) override
        {
            stops = gradient.color_points;
        }
    };

    class image_container : public grid_test_container
    {
      public:
        std::map<std::pair<std::string, std::string>, litehtml::uint_ptr> images;
        std::vector<litehtml::uint_ptr>                                   sized;
        std::vector<litehtml::uint_ptr>                                   drawn;
        std::vector<litehtml::uint_ptr>                                   markers;
        std::vector<litehtml::uint_ptr>                                   masks;
        std::string                                                       base      = "original";
        int                                                               loads     = 0;
        int                                                               gradients = 0;
        litehtml::size                                                    image_size = {20, 10};

        litehtml::uint_ptr load_image(const std::string& src, const std::string& baseurl, bool) override
        {
            ++loads;
            return images.emplace(std::make_pair(baseurl.empty() ? base : baseurl, src), images.size()).first->second;
        }
        void get_image_size(litehtml::uint_ptr image_id, litehtml::size& size) override
        {
            sized.push_back(image_id);
            size = image_size;
        }
        void draw_image(litehtml::uint_ptr, const litehtml::background_layer&, litehtml::uint_ptr image_id,
                        const litehtml::clipping*) override
        {
            drawn.push_back(image_id);
        }
        void draw_list_marker(litehtml::uint_ptr, const litehtml::list_marker& marker,
                              const litehtml::clipping*) override
        {
            if(marker.image_id)
            {
                markers.push_back(*marker.image_id);
            }
        }
        void push_mask(litehtml::uint_ptr, const std::vector<litehtml::mask_layer>& layers) override
        {
            for(const auto& layer : layers)
            {
                if(layer.source.image_id)
                {
                    masks.push_back(*layer.source.image_id);
                }
            }
        }
        void draw_linear_gradient(litehtml::uint_ptr, const litehtml::background_layer&,
                                  const litehtml::background_layer::linear_gradient&,
                                  const litehtml::clipping*) override
        {
            ++gradients;
        }
    };

    class inherited_values : public litehtml::element
    {
      public:
        using element::element;
        bool get_custom_property(litehtml::string_id name, litehtml::css_token_vector& result) const override
        {
            if(name != litehtml::_id("--custom"))
            {
                return false;
            }
            result = {litehtml::css_token(litehtml::IDENT, "inherited")};
            return true;
        }
        litehtml::css_quotes get_quotes() const override
        {
            return litehtml::css_quotes::from_strings({"[", "]"});
        }
    };

    class custom_svg : public litehtml::html_tag
    {
      public:
        using html_tag::html_tag;
        std::string source;
        void        set_svg_source(std::string text) override
        {
            source = std::move(text);
        }
    };

    class svg_container : public grid_test_container
    {
      public:
        std::shared_ptr<custom_svg> svg;
        litehtml::element::ptr      create_element(const char*                    tag, const litehtml::string_map&,
                                                   const litehtml::document::ptr& doc) override
        {
            if(std::string(tag) == "svg")
            {
                svg = std::make_shared<custom_svg>(doc);
                return svg;
            }
            return nullptr;
        }
    };

    bool element_dispatch_tests()
    {
        using namespace litehtml;
        grid_test_container container;
        const auto          doc    = std::make_shared<document>(&container);
        const auto          source = std::make_shared<inherited_values>(doc);
        const auto          child  = std::make_shared<html_tag>(doc);
        child->parent(source);
        css_token_vector tokens;
        bool ok  = check(child->get_custom_property(_id("--custom"), tokens) && tokens.size() == 1 &&
                             tokens[0].str() == "inherited" && !child->get_custom_property(_id("--missing"), tokens),
                         "custom properties should inherit through virtual access on a non-html-tag parent");
        ok      &= check(child->get_quotes() == css_quotes::from_strings({"[", "]"}),
                         "quotes should inherit through virtual access on a non-html-tag parent");
        const auto plain = std::make_shared<element>(doc);
        child->parent(plain);
        ok &= check(!child->get_custom_property(_id("--custom"), tokens) && child->get_quotes() == css_quotes{},
                    "a plain element parent should retain missing-property and initial-quotes behavior");
        child->parent(nullptr);
        ok &= check(!child->get_custom_property(_id("--custom"), tokens) && child->get_quotes() == css_quotes{},
                    "a root tag should retain missing-property and initial-quotes behavior");

        svg_container     svg_host;
        const std::string markup  = "<svg viewBox='0 0 10 10'><rect width='10' height='10'/></svg>";
        const auto        svg_doc = document::createFromString(markup, &svg_host);
        ok &= check(svg_doc && svg_host.svg && svg_host.svg->source == markup,
                    "a container-provided SVG should receive its exact source through virtual dispatch");
        return ok;
    }

    bool image_id_tests()
    {
        using namespace litehtml;
        bool ok = true;
        for(const std::string markup :
            {"<img id=target src=shared>", "<input id=target type=image src=shared>",
             R"(<div id=target style='width:40px;height:30px;background-image:url(shared),linear-gradient(red,blue)'></div>)",
             "<ul style='list-style-image:url(shared)'><li id=target>item</li></ul>",
             "<div id=target style='width:40px;height:30px;mask-image:url(shared),linear-gradient(red,blue)'></div>"})
        {
            image_container container;
            const auto      doc =
                document::createFromString("<!doctype html><style>body{margin:0}</style>" + markup, &container);
            ok &= check(container.loads > 0 && container.images.size() == 1, "image sources load and deduplicate");
            const auto load_count = container.loads;
            container.base        = "changed-after-loading";
            doc->render(800);
            doc->draw(0, 0, 0, nullptr);
            ok &= check(!container.sized.empty(), "each image path sizes the saved ID");
            ok &= check(!container.drawn.empty() || !container.markers.empty() || !container.masks.empty(),
                        "each image path passes its saved ID to painting");
            for(const auto* ids : {&container.sized, &container.drawn, &container.markers, &container.masks})
            {
                ok &= check(std::all_of(ids->begin(), ids->end(), [](uint_ptr id) { return id == 0; }),
                            "ID zero is forwarded without interpretation");
            }
            doc->render(400);
            doc->draw(0, 0, 0, nullptr);
            ok &= check(container.loads == load_count, "layout and paint reuse IDs without loading or resolving again");
            if(markup.find("background-image") != std::string::npos)
            {
                ok &= check(container.gradients == 2, "image ID state preserves adjacent gradient layers");
            }
        }

        image_container container;
        const auto      doc    = document::createFromString("<img id=target src=first>", &container);
        const auto      target = doc->root()->select_one("#target");
        target->set_attr("src", "second");
        target->parse_attributes();
        target->compute_styles();
        size intrinsic;
        target->get_content_size(intrinsic, 800);
        ok &= check(container.sized.back() == 1, "changing an image source replaces its saved ID");
        target->set_attr("src", "");
        target->parse_attributes();
        target->compute_styles();
        container.sized.clear();
        target->get_content_size(intrinsic, 800);
        doc->render(800);
        doc->draw(0, 0, 0, nullptr);
        ok &= check(container.sized.empty() && container.drawn.empty() && intrinsic.width == 0_px &&
                        intrinsic.height == 0_px,
                    "removing a source clears the saved ID without treating zero as absence");

        const auto styled = document::createFromString(
            "<ul style='list-style-image:url(first)'><li id=item>item</li></ul>"
            "<div id=box style='width:30px;height:20px;background-image:url(first);mask-image:url(first)'></div>",
            &container);
        const auto  box         = styled->root()->select_one("#box");
        const auto  item        = styled->root()->select_one("#item");
        const char* replacement = "width:30px;height:20px;background-image:url(second);"
                                  "mask-image:url(second);list-style-image:url(second)";
        box->set_attr("style", replacement);
        item->set_attr("style", replacement);
        box->compute_styles();
        item->compute_styles();
        styled->render(800);
        styled->draw(0, 0, 0, nullptr);
        ok &= check(container.drawn.back() == 1 && container.markers.back() == 1 && container.masks.back() == 1,
                    "style changes replace background, inherited list and mask IDs");
        const char* removal = "background-image:none;mask-image:none;list-style-image:none";
        box->set_attr("style", removal);
        item->set_attr("style", removal);
        box->compute_styles();
        item->compute_styles();
        container.drawn.clear();
        container.markers.clear();
        container.masks.clear();
        styled->render(800);
        styled->draw(0, 0, 0, nullptr);
        ok &= check(container.drawn.empty() && container.markers.empty() && container.masks.empty(),
                    "removing image styles clears saved image IDs");
        return ok;
    }

    bool list_style_shorthand_tests()
    {
        using namespace litehtml;
        bool ok = true;

        style parsed;
        parsed.add("list-style: url(swatch.png) square outside;");
        const auto* image    = parsed.find_property(_list_style_image_);
        const auto* type     = parsed.find_property(_list_style_type_);
        const auto* position = parsed.find_property(_list_style_position_);
        ok &= check(image && image->is<std::string>() && image->get<std::string>() == "swatch.png",
                    "list-style shorthand keeps list-style-image when url() comes first");
        ok &= check(type && type->is<int>() && type->get<int>() == list_style_type_square,
                    "list-style shorthand keeps list-style-type after url()");
        ok &= check(position && position->is<int>() && position->get<int>() == list_style_position_outside,
                    "list-style shorthand keeps list-style-position after url()");

        style invalid_type;
        invalid_type.add("list-style-type: url(swatch.png);");
        ok &= check(!invalid_type.find_property(_list_style_type_),
                    "list-style-type rejects a non-keyword url() value");

        image_container container;
        const auto      doc = document::createFromString(
            "<style>body{margin:0}</style>"
            "<ul style='list-style:url(swatch.png) square outside'><li id=target>item</li></ul>",
            &container);
        const auto item = doc->root()->select_one("#target");
        ok &= check(item && item->css().get_list_style_image() == "swatch.png" &&
                        item->css().get_list_style_type() == list_style_type_square &&
                        item->css().get_list_style_position() == list_style_position_outside,
                    "the shorthand longhands inherit to the list item");
        doc->render(800);
        doc->draw(0, 0, 0, nullptr);
        ok &= check(!container.markers.empty() && container.markers.back() == 0,
                    "the shorthand image is painted as the list marker");
        return ok;
    }

    bool check_parser_inputs()
    {
        using namespace litehtml;
        const std::string text   = ".a{--Case:var(--fallback,(1px;2px));width:calc(1px + 2px) ! important;color:#1234}";
        auto              tokens = normalize(text);
        css_parser        owned(tokens);
        tokens.clear();
        auto rules = owned.consume_list_of_rules(true);
        bool ok    = check(rules.size() == 1 && get_repr(rules[0]->prelude) == ".a",
                           "the owning parser retains its input after the source is cleared");
        if(rules.size() != 1)
        {
            return false;
        }

        const auto original = get_repr(rules[0]->block.value);
        css_parser temporary(normalize(text));
        auto       temporary_rules = temporary.consume_list_of_rules(true);
        ok &= check(temporary_rules.size() == 1 && get_repr(temporary_rules[0]->block.value) == original,
                    "the owning parser retains tokens moved from a temporary normalization result");
        raw_declaration::vector decls;
        raw_rule::vector        nested;
        css_parser::borrow_tokens(rules[0]->block.value).consume_style_block_contents(decls, nested);
        ok &= check(decls.size() == 3 && !decls[0].value.empty() && nested.empty() &&
                        get_repr(rules[0]->block.value) == original,
                    "borrowed componentized input remains intact after declaration parsing");
        if(decls.size() != 3 || decls[0].value.empty())
        {
            return false;
        }
        ok &= check(decls[0].name == "--Case" && get_repr(decls[0].value) == "var(--fallback,(1px;2px))" &&
                        decls[1].important && get_repr(decls[1].value) == "calc(1px + 2px)" &&
                        decls[2].value.size() == 1 && decls[2].value[0].type == HASH &&
                        decls[2].value[0].hash_type == css_hash_unrestricted,
                    "borrowed declaration parsing preserves nested semicolons, importance and hash tokens");
        css_length length;
        ok &= check(decls[1].value.size() == 1 && length.from_token(decls[1].value[0], f_length_percentage) &&
                        near(length.calc_percent(0).value(), 3),
                    "moved nested numeric tokens retain units and operator whitespace");
        decls[0].value[0].name()  = "changed";
        ok                       &= check(get_repr(rules[0]->block.value) == original,
                                          "declaration output owns its tokens independently of borrowed input");

        auto incomplete = normalize("@layer base{.a{width:calc(1px + 2px");
        auto recovered  = css_parser::borrow_tokens(incomplete).consume_list_of_rules(true);
        ok &= check(recovered.size() == 1 && recovered[0]->name == "layer" && recovered[0]->block.type == CURLY_BLOCK,
                    "borrowed parsing recovers nested blocks and functions at EOF");

        {
            auto nested_document  = normalize("#nav{color:red;.title{color:blue}ul{color:gray}a:hover{color:green}"
                                             "background:#fff;> .child{color:black}}");
            auto outer_rules      = css_parser::borrow_tokens(nested_document).consume_list_of_rules(true);
            ok                   &= check(outer_rules.size() == 1, "the nested style block test document parses");
            if(outer_rules.size() == 1)
            {
                const auto              block_repr = get_repr(outer_rules[0]->block.value);
                raw_declaration::vector nested_decls;
                raw_rule::vector        nested_rules;
                css_parser::borrow_tokens(outer_rules[0]->block.value)
                    .consume_style_block_contents(nested_decls, nested_rules);
                ok &= check(nested_decls.size() == 2 && nested_rules.size() == 4,
                            "nested qualified rules are extracted alongside declarations without swallowing them");
                ok &= check(nested_decls[0].name == "color" && nested_decls[1].name == "background",
                            "declarations before and after nested rules remain declarations");
                ok &= check(
                    nested_rules.size() == 4 && get_repr(nested_rules[0]->prelude) == ".title" &&
                        get_repr(nested_rules[1]->prelude) == "ul" && get_repr(nested_rules[2]->prelude) == "a:hover" &&
                        get_repr(nested_rules[3]->prelude) == "> .child",
                    "nested rules may start with a class, type selector, type selector pseudo-class or combinator");
                ok &= check(get_repr(outer_rules[0]->block.value) == block_repr,
                            "nested declaration extraction leaves borrowed componentized input intact");
            }
        }
        return ok;
    }

    class stylesheet_container : public grid_test_container
    {
      public:
        std::map<std::string, std::string> sheets;

        void import_css(std::string& text, const std::string& url, std::string& baseurl) override
        {
            text    = sheets[url];
            baseurl = url;
        }
    };

    bool check_duplicate_stylesheets()
    {
        using namespace litehtml;
        stylesheet_container container;
        container.sheets["a.css"] = "@layer l{@media all{.a{color:red}}}.b{color:red}";
        container.sheets["b.css"] = ".a,.b{color:blue}";
        const std::string a       = "<link rel=stylesheet href=a.css>";
        const std::string b       = "<link rel=stylesheet href=b.css>";
        const auto doc = document::createFromString(a + b + a + "<div class=a></div><div class=b></div>", &container);
        // .b proves the repeated sheet is applied at its last position: its unlayered .b{red} beats the earlier blue.
        bool ok = check(doc->root()->select_one(".b")->css().get_color() == web_color(255, 0, 0),
                        "a repeated linked stylesheet keeps the cascade position of its last copy");
        // .a{red} is inside @layer l, so the unlayered .a{blue} of the sheet between the two copies wins.
        ok &= check(doc->root()->select_one(".a")->css().get_color() == web_color(0, 0, 255),
                    "a layered rule loses to the unlayered rule of the following stylesheet");

        // A skipped earlier copy must not move the layers it declares: x.css declares a and b before y.css
        // declares c, so c wins even though x.css is linked again afterwards.
        container.sheets["x.css"]     = "@layer a; @layer b; @layer a{.t{color:red}} @layer b{.t{color:blue}}";
        container.sheets["y.css"]     = "@layer c{.t{color:green}}";
        const std::string x           = "<link rel=stylesheet href=x.css>";
        const std::string y           = "<link rel=stylesheet href=y.css>";
        const auto        layered_doc = document::createFromString(x + y + x + "<div class=t></div>", &container);
        ok &= check(layered_doc->root()->select_one(".t")->css().get_color() == web_color(0, 128, 0),
                    "a repeated linked stylesheet keeps the layer order of its first copy");

        const std::string sa = "<style>.c{color:red}</style>";
        const std::string sb = "<style>.c{color:blue}</style>";
        const auto inline_doc = document::createFromString(sa + sb + sa + "<div class=c></div>", &container);
        ok &= check(inline_doc->root()->select_one(".c")->css().get_color() == web_color(255, 0, 0),
                    "repeated inline stylesheets keep the cascade position of their last copy");
        return ok;
    }
    bool flex_content_basis_tests()
    {
        using namespace litehtml;
        bool ok = true;

        {
            grid_test_container container;
            const auto          doc = document::createFromString(
                "<!doctype html><style>body{margin:0}.flex{display:flex;width:1px}"
                ".item{flex:0 0 content;min-width:0}.auto{flex:0 0 auto;min-width:0}"
                ".inner{width:30px;height:10px}</style>"
                "<div class=flex><div class=item id=content><div class=inner></div></div>"
                "<div class=auto id=auto><div class=inner></div></div></div>",
                &container);
            doc->render(800);
            const auto content   = doc->root()->select_one("#content");
            const auto automatic = doc->root()->select_one("#auto");
            ok &= check(content && automatic && content->get_placement().width == 30_px &&
                            automatic->get_placement().width == 30_px && automatic->get_placement().x == 30_px,
                        "row flex-basis content uses max-content instead of the container width");
        }
        {
            grid_test_container container;
            const auto          doc = document::createFromString(
                "<!doctype html><style>body{margin:0}"
                ".flex{display:flex;flex-direction:column;width:100px;height:100px}"
                ".item{flex:0 0 content;min-height:0;height:0}.inner{height:10px}</style>"
                "<div class=flex><div class=item id=item><div class=inner></div></div></div>",
                &container);
            doc->render(800);
            const auto item = doc->root()->select_one("#item");
            ok &= check(item && item->get_placement().height == 10_px,
                        "column flex-basis content ignores the specified height and uses the content height");
        }
        return ok;
    }

    bool flex_aspect_ratio_content_basis_tests()
    {
        using namespace litehtml;
        bool ok = true;

        // CSS Flexbox 9.2 / CSS Sizing 4 4.2: a flex item with a content-based flex basis and a
        // preferred aspect ratio transfers its definite cross size to the main size.
        {
            grid_test_container container;
            const auto          doc = document::createFromString(
                "<!doctype html><style>body{margin:0}"
                ".r{display:flex}.c{display:flex;flex-direction:column}"
                ".item{flex-basis:content;height:100px;aspect-ratio:1/1;min-width:0}"
                ".width{width:20px}"
                ".ratio2{aspect-ratio:2/1}"
                ".col{flex-basis:content;width:100px;aspect-ratio:1/1;min-height:0}"
                ".colheight{height:20px}"
                "</style>"
                "<div class=r><div class=item id=row></div></div>"
                "<div class=r><div class='item width' id=row-width></div></div>"
                "<div class=c><div class=col id=col></div></div>"
                "<div class=c><div class='col colheight' id=col-height></div></div>"
                "<div class=r><div class='item ratio2' id=row-ratio2></div></div>",
                &container);
            doc->render(800);
            const auto row       = doc->root()->select_one("#row");
            const auto row_width = doc->root()->select_one("#row-width");
            const auto col       = doc->root()->select_one("#col");
            const auto col_h     = doc->root()->select_one("#col-height");
            const auto ratio2    = doc->root()->select_one("#row-ratio2");
            ok &= check(row && row->get_placement().width == 100_px && row->get_placement().height == 100_px,
                        "row flex-basis content transfers a definite height through aspect-ratio");
            ok &= check(row_width && row_width->get_placement().width == 100_px &&
                            row_width->get_placement().height == 100_px,
                        "row flex-basis content ignores a specified width when transferring aspect-ratio");
            ok &= check(col && col->get_placement().width == 100_px && col->get_placement().height == 100_px,
                        "column flex-basis content transfers a definite width through aspect-ratio");
            ok &= check(col_h && col_h->get_placement().width == 100_px && col_h->get_placement().height == 100_px,
                        "column flex-basis content ignores a specified height when transferring aspect-ratio");
            ok &= check(ratio2 && ratio2->get_placement().width == 200_px && ratio2->get_placement().height == 100_px,
                        "row flex-basis content uses the aspect-ratio value for the transferred width");
        }
        // The transferred main size replaces the item's content width for every content-based
        // basis (including the used content of flex-basis: auto with auto width), and applies to
        // the stretched cross size of a single-line container with a definite height.
        {
            grid_test_container container;
            const auto          doc = document::createFromString(
                "<!doctype html><style>body{margin:0}"
                ".flex{display:flex;height:100px}"
                ".item{flex-basis:content;aspect-ratio:1/1;min-width:0}"
                ".inner{width:200px;height:10px}"
                ".auto{flex-basis:auto;width:auto}"
                ".max{flex-basis:max-content}.min{flex-basis:min-content}.fit{flex-basis:fit-content}"
                "</style>"
                "<div class=flex><div class=item id=content><div class=inner></div></div></div>"
                "<div class=flex><div class='item auto' id=auto></div></div>"
                "<div class=flex><div class='item max' id=max></div></div>"
                "<div class=flex><div class='item min' id=min></div></div>"
                "<div class=flex><div class='item fit' id=fit></div></div>",
                &container);
            doc->render(800);
            const auto content      = doc->root()->select_one("#content");
            const auto automatic    = doc->root()->select_one("#auto");
            const auto max_content  = doc->root()->select_one("#max");
            const auto min_content  = doc->root()->select_one("#min");
            const auto fit_content  = doc->root()->select_one("#fit");
            ok &= check(content && content->get_placement().width == 100_px &&
                            content->get_placement().height == 100_px,
                        "a stretched aspect-ratio item transfers its height over its content width");
            ok &= check(automatic && automatic->get_placement().width == 100_px &&
                            automatic->get_placement().height == 100_px,
                        "flex-basis auto with auto width transfers the stretched cross height");
            ok &= check(max_content && max_content->get_placement().width == 100_px && min_content &&
                            min_content->get_placement().width == 100_px && fit_content &&
                            fit_content->get_placement().width == 100_px,
                        "intrinsic flex-basis keywords transfer a stretched cross height through aspect-ratio");
        }
        // Definite min/max cross sizes clamp the transferred cross size before it is converted,
        // while main-axis min/max constraints clamp the transferred main size.
        {
            grid_test_container container;
            const auto          doc = document::createFromString(
                "<!doctype html><style>body{margin:0}"
                ".flex{display:flex}"
                ".item{flex-basis:content;height:100px;aspect-ratio:1/1;min-width:0}"
                ".max{max-height:50px}.min{min-height:150px}"
                ".ratio2{aspect-ratio:2/1;max-width:120px}"
                ".border{box-sizing:border-box;padding:10px;border:5px solid teal}"
                ".percent-wrap{height:100px}"
                "</style>"
                "<div class=flex><div class='item max' id=max></div></div>"
                "<div class=flex><div class='item min' id=min></div></div>"
                "<div class=flex><div class='item ratio2' id=maxw></div></div>"
                "<div class=flex><div class='item border' id=border></div></div>"
                "<div class='flex percent-wrap'><div class=item id=pct style='height:50%'></div></div>",
                &container);
            doc->render(800);
            const auto max_h  = doc->root()->select_one("#max");
            const auto min_h  = doc->root()->select_one("#min");
            const auto max_w  = doc->root()->select_one("#maxw");
            const auto border = doc->root()->select_one("#border");
            const auto pct    = doc->root()->select_one("#pct");
            ok &= check(max_h && max_h->get_placement().width == 50_px && max_h->get_placement().height == 50_px,
                        "max-height clamps the cross size transferred through aspect-ratio");
            ok &= check(min_h && min_h->get_placement().width == 150_px && min_h->get_placement().height == 150_px,
                        "min-height clamps the cross size transferred through aspect-ratio");
            ok &= check(max_w && max_w->get_placement().width == 120_px && max_w->get_placement().height == 100_px,
                        "max-width clamps the main size transferred through aspect-ratio");
            ok &= check(border && border->get_placement().width == 70_px && border->get_placement().height == 70_px,
                        "a border-box aspect-ratio transfer uses the content box dimensions");
            ok &= check(pct && pct->get_placement().width == 50_px && pct->get_placement().height == 50_px,
                        "a percentage height transfers through aspect-ratio against a definite container");
        }
        // An automatic min-width keeps its content min-content size over the transferred size.
        {
            grid_test_container container;
            const auto          doc = document::createFromString(
                "<!doctype html><style>body{margin:0}"
                ".flex{display:flex}.item{flex-basis:content;height:100px;aspect-ratio:1/1}"
                ".inner{width:200px;height:10px}"
                "</style>"
                "<div class=flex><div class=item id=item><div class=inner></div></div></div>",
                &container);
            doc->render(800);
            const auto item = doc->root()->select_one("#item");
            ok &= check(item && item->get_placement().width == 200_px && item->get_placement().height == 100_px,
                        "an automatic min-width keeps its content min-content size over the transferred size");
        }
        return ok;
    }

    bool canvas_replaced_tests()
    {
        using namespace litehtml;
        bool ok = true;
        {
            grid_test_container container;
            const auto          doc = document::createFromString(
                "<!doctype html><style>body{margin:0}canvas{display:block}</style>"
                "<canvas id=default></canvas><canvas id=attrs width=25 height=10></canvas>"
                "<canvas id=ratio width=25 height=10 style='width:50px;height:auto'></canvas>",
                &container);
            doc->render(800);
            const auto default_canvas = doc->root()->select_one("#default");
            const auto attrs          = doc->root()->select_one("#attrs");
            const auto ratio          = doc->root()->select_one("#ratio");
            ok &= check(default_canvas && default_canvas->is_replaced() &&
                            default_canvas->get_placement().width == 300_px &&
                            default_canvas->get_placement().height == 150_px,
                        "canvas defaults to a 300x150 replaced box");
            ok &= check(attrs && attrs->get_placement().width == 25_px &&
                            attrs->get_placement().height == 10_px,
                        "canvas width and height attributes set the intrinsic size");
            ok &= check(ratio && ratio->get_placement().width == 50_px &&
                            ratio->get_placement().height == 20_px,
                        "a canvas CSS width keeps the intrinsic 25:10 aspect ratio");
        }
        {
            grid_test_container container;
            const auto          doc = document::createFromString(
                "<!doctype html><style>body{margin:0}.flex{display:flex;flex-direction:column;width:50px}"
                "canvas{flex:0 0 content;min-height:0}</style>"
                "<div class=flex><canvas id=stretched height=20></canvas></div>",
                &container);
            doc->render(800);
            const auto stretched = doc->root()->select_one("#stretched");
            ok &= check(stretched && near(stretched->get_placement().width.value(), 50) &&
                            near(stretched->get_placement().height.value(), 50.0f * 20.0f / 300.0f),
                        "column flex stretch applies the container width and the canvas aspect ratio");
        }
        {
            grid_test_container container;
            const auto          doc = document::createFromString(
                "<!doctype html><style>body{margin:0}"
                ".flex{display:flex;width:200px;height:50px;justify-content:flex-end}"
                "canvas{flex:0 0 content;min-width:0;border:2px solid teal}</style>"
                "<div class=flex><canvas id=stretched width=20></canvas>"
                "<canvas id=ignored width=20 style='width:8px'></canvas>"
                "<canvas id=fixed-height width=20 style='height:8px'></canvas></div>",
                &container);
            doc->render(800);
            const auto stretched   = doc->root()->select_one("#stretched");
            const auto ignored     = doc->root()->select_one("#ignored");
            const auto fixed_height = doc->root()->select_one("#fixed-height");
            const float expected_width = 46.0f * 20.0f / 150.0f;
            ok &= check(stretched && near(stretched->get_placement().width.value(), expected_width) &&
                            near(stretched->get_placement().height.value(), 46.0f),
                        "row flex stretch transfers the canvas cross height through its aspect ratio");
            ok &= check(ignored && near(ignored->get_placement().width.value(), expected_width) &&
                            near(ignored->get_placement().height.value(), 46.0f),
                        "row flex-basis content ignores a specified CSS width");
            ok &= check(fixed_height && near(fixed_height->get_placement().width.value(), 8.0f * 20.0f / 150.0f) &&
                            near(fixed_height->get_placement().height.value(), 8.0f),
                        "row flex-basis content honors a specified CSS height");
        }
        {
            grid_test_container container;
            const auto          doc = document::createFromString(
                "<!doctype html><style>body{margin:0}"
                ".flex{display:flex;width:200px;height:50px;align-items:flex-start}"
                ".auto-height{display:flex;width:200px}"
                "canvas{flex:0 0 content;min-width:0;border:2px solid teal}</style>"
                "<div class=flex><canvas id=not-stretched width=20></canvas></div>"
                "<div class=auto-height><canvas id=auto-height width=20></canvas></div>",
                &container);
            doc->render(800);
            const auto not_stretched = doc->root()->select_one("#not-stretched");
            const auto auto_height   = doc->root()->select_one("#auto-height");
            ok &= check(not_stretched && not_stretched->get_placement().width == 20_px &&
                            not_stretched->get_placement().height == 150_px,
                        "row flex content basis keeps the intrinsic canvas size without stretch");
            ok &= check(auto_height && auto_height->get_placement().width == 20_px &&
                            auto_height->get_placement().height == 150_px,
                        "row flex content basis keeps the intrinsic canvas size in an auto-height container");
        }
        {
            grid_test_container container;
            const auto          doc = document::createFromString(
                "<!doctype html><style>body{margin:0}"
                ".flex{display:flex;width:200px;height:50px}"
                "canvas{flex:0 0 content;min-width:0;box-sizing:border-box;padding:5px;border:2px solid teal}</style>"
                "<div class=flex><canvas id=padded width=20></canvas></div>",
                &container);
            doc->render(800);
            const auto padded = doc->root()->select_one("#padded");
            ok &= check(padded && near(padded->get_placement().width.value(), 36.0f * 20.0f / 150.0f) &&
                            near(padded->get_placement().height.value(), 36.0f),
                        "row flex content basis transfers the content height after box offsets");
        }
        return ok;
    }

    bool flex_whitespace_tests()
    {
        using namespace litehtml;
        bool ok = true;

        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0}"
            ".f{display:flex;width:200px;height:20px;white-space:pre;justify-content:flex-start}"
            ".sa{justify-content:space-around}"
            ".n{white-space:normal}.a,.b{flex:none;width:40px;height:10px}</style>"
            "<div class='f sa' id=trailing><div class=a id=only></div> \t</div>"
            "<div class='f sa' id=leading>  <div class=a id=first></div><div class=b id=second></div></div>"
            "<div class='f sa' id=between><div class=a id=left></div>\n  <div class=b id=right></div></div>"
            "<div class=f id=pre>  abc   <div class=a id=afterpre></div></div>"
            "<div class='f n' id=normal>  abc   <div class=a id=afternormal></div></div>",
            &container);
        doc->render(800);

        const auto only        = doc->root()->select_one("#only");
        const auto first       = doc->root()->select_one("#first");
        const auto second      = doc->root()->select_one("#second");
        const auto left        = doc->root()->select_one("#left");
        const auto right       = doc->root()->select_one("#right");
        const auto after_pre   = doc->root()->select_one("#afterpre");
        const auto after_norm  = doc->root()->select_one("#afternormal");
        ok &= check(only && only->get_placement().x == 80_px,
                    "whitespace-only flex run after an item does not create an anonymous flex item");
        ok &= check(first && second && first->get_placement().x == 30_px &&
                        second->get_placement().x == 130_px,
                    "whitespace-only flex run before items does not create an anonymous flex item");
        ok &= check(left && right && left->get_placement().x == 30_px && right->get_placement().x == 130_px,
                    "whitespace-only flex run between items does not create an anonymous flex item");
        ok &= check(after_pre && after_pre->get_placement().x == 64_px,
                    "white-space pre keeps leading and trailing spaces in an anonymous flex item");
        ok &= check(after_norm && after_norm->get_placement().x == 24_px,
                    "collapsing white-space trims leading and trailing spaces in an anonymous flex item");
        return ok;
    }

    bool flex_replaced_stretch_tests()
    {
        using namespace litehtml;
        bool ok = true;

        image_container container;
        const auto      doc = document::createFromString(
            "<!doctype html><style>body{margin:0}"
            ".row{display:flex;width:300px;height:100px}</style>"
            "<div class=row>"
            "<img id=row-width src=x style='width:40px'>"
            "<img id=row-auto src=x>"
            "<img id=row-start src=x style='width:40px;align-self:flex-start'>"
            "</div>",
            &container);
        doc->render(800);

        const auto row_width = doc->root()->select_one("#row-width");
        const auto row_auto  = doc->root()->select_one("#row-auto");
        const auto row_start = doc->root()->select_one("#row-start");
        ok &= check(row_width && row_width->get_placement().width == 40_px &&
                        row_width->get_placement().height == 100_px,
                    "row flex stretches a default-basis replaced item's auto height");
        ok &= check(row_auto && row_auto->get_placement().width == 200_px &&
                        row_auto->get_placement().height == 100_px,
                    "row flex transfers a stretched replaced item's cross height through its ratio");
        ok &= check(row_start && row_start->get_placement().width == 40_px &&
                        row_start->get_placement().height == 20_px,
                    "row flex does not stretch a replaced item with align-self flex-start");

        image_container column_container;
        const auto      column_doc = document::createFromString(
            "<!doctype html><style>body{margin:0}"
            ".column{display:flex;flex-direction:column;width:50px;margin-bottom:2px}</style>"
            "<div class=column><img id=column-auto src=x></div>"
            "<div class=column><img id=column-basis src=x style='flex:0 0 20px'></div>"
            "<div class=column><img id=column-start src=x style='align-self:flex-start'></div>",
            &column_container);
        column_doc->render(800);

        const auto column_auto  = column_doc->root()->select_one("#column-auto");
        const auto column_basis = column_doc->root()->select_one("#column-basis");
        const auto column_start = column_doc->root()->select_one("#column-start");
        ok &= check(column_auto && column_auto->get_placement().width == 50_px &&
                        column_auto->get_placement().height == 25_px,
                    "column flex stretches a default-basis replaced item and transfers its width through the ratio");
        ok &= check(column_basis && column_basis->get_placement().width == 50_px &&
                        column_basis->get_placement().height == 25_px,
                    "column flex uses the automatic minimum size for a non-auto flex basis");
        ok &= check(column_start && column_start->get_placement().width == 20_px &&
                        column_start->get_placement().height == 10_px,
                    "column flex does not stretch a replaced item with align-self flex-start");

        image_container bordered_container;
        bordered_container.image_size = {1, 1};
        const auto bordered_doc       = document::createFromString(
            "<!doctype html><style>body{margin:0}</style>"
            "<div style='height:100px;overflow:hidden'>"
            "<div style='display:flex;flex-direction:column;height:0;width:100px'>"
            "<img id=bordered img src=x style='border-bottom:99px solid green'>"
            "<div id=below style='background:red;min-height:100px'></div>"
            "</div></div>",
            &bordered_container);
        bordered_doc->render(800);

        const auto bordered_img = bordered_doc->root()->select_one("#bordered");
        const auto below        = bordered_doc->root()->select_one("#below");
        ok &= check(bordered_img && bordered_img->get_placement().width == 100_px &&
                        bordered_img->get_placement().height == 100_px &&
                        below && below->get_placement().y == 199_px &&
                        below->get_placement().height == 100_px,
                    "a bordered replaced flex item includes its border in the stretched automatic minimum height");
        return ok;
    }

    bool flex_single_line_cross_size_tests()
    {
        using namespace litehtml;
        bool ok = true;

        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0}"
            ".row{display:flex;align-content:flex-start;width:200px}"
            ".min{min-height:80px}.h80{height:80px}.max{max-height:80px}"
            ".minmax{min-height:80px;max-height:40px}"
            ".panel{width:50px}.ten{width:10px;height:10px}.tall{width:10px;height:120px}"
            ".col{display:flex;flex-direction:column;align-content:flex-start;height:20px}"
            ".colitem{height:10px}.colwidth{width:100px}"
            ".colmin{width:10px;min-width:100px}.colmax{width:120px;max-width:100px}"
            ".wrap{display:flex;flex-wrap:wrap;align-content:center;min-height:100px;width:100px}"
            ".wrap>div{width:100%;height:20px}"
            "</style>"
            "<div class='row min' id=min><div class=panel id=min-item><div class=ten></div></div></div>"
            "<div class='row h80' id=height><div class=panel id=height-item><div class=ten></div></div></div>"
            "<div class='row max' id=max><div class=panel id=max-item><div class=ten></div></div></div>"
            "<div class='row max' id=max-tall><div class=panel id=max-tall-item><div class=tall></div></div></div>"
            "<div class='row minmax' id=minmax><div class=panel id=minmax-item><div class=ten></div></div></div>"
            "<div class='col colwidth' id=col-width><div class=colitem id=col-width-item></div></div>"
            "<div class='col colmin' id=col-min><div class=colitem id=col-min-item></div></div>"
            "<div class='col colmax' id=col-max><div class=colitem id=col-max-item></div></div>"
            "<div class=col id=col-auto><div class=colitem id=col-auto-item></div></div>"
            "<div class=wrap id=wrap><div id=wrap-first></div><div id=wrap-second></div></div>",
            &container);
        doc->render(800);

        const auto min             = doc->root()->select_one("#min");
        const auto min_item        = doc->root()->select_one("#min-item");
        const auto height          = doc->root()->select_one("#height");
        const auto height_item     = doc->root()->select_one("#height-item");
        const auto max             = doc->root()->select_one("#max");
        const auto max_item        = doc->root()->select_one("#max-item");
        const auto max_tall        = doc->root()->select_one("#max-tall");
        const auto max_tall_item   = doc->root()->select_one("#max-tall-item");
        const auto minmax          = doc->root()->select_one("#minmax");
        const auto minmax_item     = doc->root()->select_one("#minmax-item");
        const auto col_width       = doc->root()->select_one("#col-width");
        const auto col_width_item  = doc->root()->select_one("#col-width-item");
        const auto col_min         = doc->root()->select_one("#col-min");
        const auto col_min_item    = doc->root()->select_one("#col-min-item");
        const auto col_max         = doc->root()->select_one("#col-max");
        const auto col_max_item    = doc->root()->select_one("#col-max-item");
        const auto col_auto        = doc->root()->select_one("#col-auto");
        const auto col_auto_item   = doc->root()->select_one("#col-auto-item");
        const auto wrap            = doc->root()->select_one("#wrap");
        const auto wrap_first      = doc->root()->select_one("#wrap-first");
        const auto wrap_second     = doc->root()->select_one("#wrap-second");

        ok &= check(min && min_item && min->get_placement().height == 80_px &&
                        min_item->get_placement().height == 80_px,
                    "a single-line row min-height clamps the flex line before align-content");
        ok &= check(height && height_item && height->get_placement().height == 80_px &&
                        height_item->get_placement().height == 80_px,
                    "a definite single-line row cross size fills the flex line with align-content:flex-start");
        ok &= check(max && max_item && max->get_placement().height == 10_px &&
                        max_item->get_placement().height == 10_px,
                    "max-height alone does not raise a single-line flex line");
        ok &= check(max_tall && max_tall_item && max_tall->get_placement().height == 80_px &&
                        max_tall_item->get_placement().height == 80_px,
                    "max-height caps a tall single-line flex line");
        ok &= check(minmax && minmax_item && minmax->get_placement().height == 80_px &&
                        minmax_item->get_placement().height == 80_px,
                    "min-height wins over max-height when clamping a single-line flex line");
        ok &= check(col_width && col_width_item && col_width->get_placement().width == 100_px &&
                        col_width_item->get_placement().width == 100_px,
                    "a single-line column uses the container width as its cross size");
        ok &= check(col_min && col_min_item && col_min->get_placement().width == 100_px &&
                        col_min_item->get_placement().width == 100_px,
                    "a single-line column min-width clamps its line width");
        ok &= check(col_auto && col_auto_item && col_auto->get_placement().width == 800_px &&
                        col_auto_item->get_placement().width == 800_px,
                    "a block-level single-line column stretches to its used width");
        ok &= check(col_max && col_max_item && col_max->get_placement().width == 100_px &&
                        col_max_item->get_placement().width == 100_px,
                    "a single-line column max-width clamps its line width");
        ok &= check(wrap && wrap_first && wrap_second && wrap->get_placement().height == 100_px &&
                        wrap_first->get_placement().height == 20_px &&
                        wrap_first->get_placement().y - wrap->get_placement().y == 30_px &&
                        wrap_second->get_placement().height == 20_px &&
                        wrap_second->get_placement().y - wrap->get_placement().y == 50_px,
                    "multi-line min-height still distributes free space instead of clamping each line");
        return ok;
    }

    bool flex_multiline_column_cross_size_tests()
    {
        using namespace litehtml;
        bool ok = true;

        const std::string items = "<div style='width:100px;height:20px'></div>"
                                  "<div style='width:100px;height:10px'></div>"
                                  "<div class=c3 style='width:100px;height:10px'></div>"
                                  "<div style='width:100px;height:20px'></div>";

        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0}"
            ".flexbox{display:flex;flex-wrap:wrap;flex-direction:column;float:left;align-content:flex-start}"
            ".flexbox>*{flex:none}</style>"
            "<div class=flexbox id=auto>" +
                items +
                "</div><div style='clear:left'></div>"
                "<div class=flexbox id=h30 style='height:30px'>" +
                items +
                "</div><div style='clear:left'></div>"
                "<div style='width:150px'><div class=flexbox id=w150auto>" +
                items +
                "</div></div><div style='clear:left'></div>"
                "<div style='width:150px'><div class=flexbox id=w150h35 style='height:35px'>" +
                items +
                "</div></div><div style='clear:left'></div>"
                "<div class=flexbox id=nowrap style='height:30px;flex-wrap:nowrap'>" +
                items +
                "</div><div style='clear:left'></div>"
                "<div class=flexbox id=maxh style='max-height:30px'>" +
                items +
                "</div><div style='clear:left'></div>"
                "<div class=flexbox id=gap style='height:35px;column-gap:10px'>"
                "<div id=gap-1 style='width:40px;height:20px'></div>"
                "<div id=gap-2 style='width:100px;height:10px'></div>"
                "<div id=gap-3 style='width:60px;height:10px'></div>"
                "<div id=gap-4 style='width:80px;height:20px'></div>"
                "</div><div style='clear:left'></div>"
                "<div style='width:50px'><div class=flexbox id=narrow style='height:35px'>" +
                items + "</div></div>",
            &container);
        doc->render(800);

        const auto auto_box  = doc->root()->select_one("#auto");
        const auto h30       = doc->root()->select_one("#h30");
        const auto h30_3     = doc->root()->select_one("#h30 .c3");
        const auto w150auto  = doc->root()->select_one("#w150auto");
        const auto w150h35   = doc->root()->select_one("#w150h35");
        const auto w150h35_3 = doc->root()->select_one("#w150h35 .c3");
        const auto nowrap    = doc->root()->select_one("#nowrap");
        const auto maxh      = doc->root()->select_one("#maxh");
        const auto maxh_3    = doc->root()->select_one("#maxh .c3");
        const auto gap       = doc->root()->select_one("#gap");
        const auto narrow    = doc->root()->select_one("#narrow");

        ok &= check(auto_box && auto_box->get_placement().width == 100_px && auto_box->get_placement().height == 60_px,
                    "an auto-height wrapping column flexbox uses its widest item");
        ok &= check(h30 && h30->get_placement().width == 200_px && h30->get_placement().height == 30_px && h30_3 &&
                        h30_3->get_placement().x == 100_px,
                    "wrapping column lines sum their max-content cross sizes for shrink-to-fit width");
        ok &= check(w150auto && w150auto->get_placement().width == 100_px,
                    "an auto-height column flexbox inside a 150px parent stays one line wide");
        ok &= check(w150h35 && w150h35->get_placement().width == 150_px && w150h35->get_placement().height == 35_px &&
                        w150h35_3 && w150h35_3->get_placement().x == 100_px,
                    "a wrapped column flexbox is fit-content clamped to the 150px containing block");
        ok &= check(nowrap && nowrap->get_placement().width == 100_px,
                    "flex-wrap: nowrap does not add column lines to the intrinsic width");
        ok &= check(maxh && maxh->get_placement().width == 200_px && maxh_3 && maxh_3->get_placement().x == 100_px,
                    "max-height wraps the column and contributes both line widths");
        ok &= check(gap && gap->get_placement().width == 190_px,
                    "column-gap separates wrapped column lines in the intrinsic width");
        ok &= check(narrow && narrow->get_placement().width == 100_px,
                    "the min-content cross size floors shrink-to-fit width when the available width is narrower");
        return ok;
    }

    bool flex_nested_intrinsic_transfer_tests()
    {
        using namespace litehtml;
        bool ok = true;

        {
            image_container container;
            container.image_size = {20, 10};
            const auto doc       = document::createFromString(
                "<!doctype html><style>body{margin:0}.outer{display:flex}.inner{display:flex;height:50px}</style>"
                "<div class=outer><div class=inner id=inner><img id=img src=x></div></div>",
                &container);
            doc->render(800);
            const auto inner = doc->root()->select_one("#inner");
            const auto img   = doc->root()->select_one("#img");
            ok &= check(inner && inner->get_placement().width == 100_px &&
                            inner->get_placement().height == 50_px,
                        "a nested row flex container transfers its definite height through a stretched image's ratio");
            ok &= check(img && img->get_placement().width == 100_px && img->get_placement().height == 50_px,
                        "the stretched image fills the nested flex container's transferred main size");
        }
        {
            image_container container;
            container.image_size = {20, 20};
            const auto doc       = document::createFromString(
                "<!doctype html><style>body{margin:0}"
                ".outer{display:flex;width:100px;border:1px solid black}.inner{display:flex;height:100px}</style>"
                "<div class=outer><div class=inner id=inner><img id=img src=x></div></div>",
                &container);
            doc->render(800);
            const auto inner = doc->root()->select_one("#inner");
            const auto img   = doc->root()->select_one("#img");
            ok &= check(inner && inner->get_placement().width == 100_px &&
                            inner->get_placement().height == 100_px,
                        "a constrained outer flex container keeps the nested item at its transferred width");
            ok &= check(img && img->get_placement().width == 100_px && img->get_placement().height == 100_px,
                        "a square image stretches to the nested container's 100x100 box");
        }
        {
            image_container container;
            container.image_size = {20, 10};
            const auto doc       = document::createFromString(
                "<!doctype html><style>body{margin:0}"
                ".outer{display:flex}.inner{display:flex;height:50px}"
                ".inner.start{align-items:flex-start}.inner.auto{height:auto}</style>"
                "<div class=outer><div class=inner id=inner-self><img id=img-self src=x "
                "style='align-self:flex-start'></div></div>"
                "<div class=outer><div class='inner start' id=inner-start><img id=img-start src=x></div></div>"
                "<div class=outer><div class='inner auto' id=inner-auto><img id=img-auto src=x></div></div>"
                "<div class=outer><div class=inner id=inner-explicit><img id=img-explicit src=x "
                "style='width:30px'></div></div>",
                &container);
            doc->render(800);
            const auto inner_self     = doc->root()->select_one("#inner-self");
            const auto img_self       = doc->root()->select_one("#img-self");
            const auto inner_start    = doc->root()->select_one("#inner-start");
            const auto img_start      = doc->root()->select_one("#img-start");
            const auto inner_auto     = doc->root()->select_one("#inner-auto");
            const auto inner_explicit = doc->root()->select_one("#inner-explicit");
            ok &= check(inner_self && inner_self->get_placement().width == 20_px && img_self &&
                            img_self->get_placement().width == 20_px && img_self->get_placement().height == 10_px,
                        "a flex-start image does not transfer the container's definite cross height");
            ok &= check(inner_start && inner_start->get_placement().width == 20_px && img_start &&
                            img_start->get_placement().width == 20_px && img_start->get_placement().height == 10_px,
                        "align-items:flex-start disables the nested cross-height transfer");
            ok &= check(inner_auto && inner_auto->get_placement().width == 20_px &&
                            inner_auto->get_placement().height == 10_px,
                        "an auto-height nested flex container keeps its intrinsic image size");
            ok &= check(inner_explicit && inner_explicit->get_placement().width == 30_px,
                        "an explicit image width is not replaced by the stretched cross height");
        }
        {
            image_container container;
            container.image_size = {20, 10};
            const auto doc       = document::createFromString(
                "<!doctype html><style>body{margin:0}.outer{display:flex}"
                ".inner{display:flex;height:50px}"
                ".border{box-sizing:border-box;height:100px;padding:10px;border:5px solid teal}"
                ".max{max-height:50px}.min{height:100px;min-height:150px}"
                ".clamp{box-sizing:border-box;height:100px;max-height:50px;padding:10px;border:5px solid teal}"
                "</style>"
                "<div class=outer><div class='inner border' id=border><img id=img-border src=x></div></div>"
                "<div class=outer><div class='inner max' id=max><img id=img-max src=x></div></div>"
                "<div class=outer><div class='inner min' id=min><img id=img-min src=x></div></div>"
                "<div class=outer><div class='inner clamp' id=clamp><img id=img-clamp src=x></div></div>"
                "<div class=outer><div class=inner id=child-max><img id=img-child-max src=x "
                "style='max-width:80px'></div></div>",
                &container);
            doc->render(800);
            const auto border        = doc->root()->select_one("#border");
            const auto img_border    = doc->root()->select_one("#img-border");
            const auto max_h         = doc->root()->select_one("#max");
            const auto img_max       = doc->root()->select_one("#img-max");
            const auto min_h         = doc->root()->select_one("#min");
            const auto img_min       = doc->root()->select_one("#img-min");
            const auto clamped       = doc->root()->select_one("#clamp");
            const auto child_max     = doc->root()->select_one("#child-max");
            const auto img_child_max = doc->root()->select_one("#img-child-max");
            ok &= check(border && border->get_placement().width == 140_px && border->get_placement().height == 70_px &&
                            img_border && img_border->get_placement().width == 140_px &&
                            img_border->get_placement().height == 70_px,
                        "nested cross-height transfer uses the border-box content height");
            ok &= check(max_h && max_h->get_placement().width == 100_px && max_h->get_placement().height == 50_px &&
                            img_max && img_max->get_placement().width == 100_px,
                        "max-height clamps the nested cross-height transfer");
            ok &= check(min_h && min_h->get_placement().width == 300_px && min_h->get_placement().height == 150_px &&
                            img_min && img_min->get_placement().width == 300_px,
                        "min-height clamps the nested cross-height transfer");
            ok &= check(clamped && clamped->get_placement().width == 40_px &&
                            clamped->get_placement().height == 20_px,
                        "a border-box max-height caps the content height before transfer");
            ok &= check(child_max && child_max->get_placement().width == 80_px && img_child_max &&
                            img_child_max->get_placement().width == 80_px,
                        "a child max-width caps the transferred nested main size");
        }
        return ok;
    }

    bool flex_percentage_outlines_tests()
    {
        using namespace litehtml;
        bool ok = true;

        const auto near_px = [](pixel_t actual, float expected) { return near(actual.value(), expected); };

        {
            grid_test_container container;
            const auto          doc = document::createFromString(
                "<!doctype html><style>body{margin:0}"
                ".row{display:flex;width:200px}"
                ".item{flex:none;width:10px;height:10px}"
                ".paddingA{padding:8% 6% 4% 2%}.paddingB{padding:6% 8% 10% 12%}"
                ".marginA{margin:10% 8% 6% 4%}.marginB{margin:8% 10% 12% 14%}"
                "</style><div class=row id=row>"
                "<div class='item paddingA' id=paddingA></div>"
                "<div class='item paddingB' id=paddingB></div>"
                "<div class='item marginA' id=marginA></div>"
                "<div class='item marginB' id=marginB></div></div>",
                &container);
            doc->render(800);
            const auto row      = doc->root()->select_one("#row");
            const auto paddingA = doc->root()->select_one("#paddingA");
            const auto paddingB = doc->root()->select_one("#paddingB");
            const auto marginA  = doc->root()->select_one("#marginA");
            const auto marginB  = doc->root()->select_one("#marginB");
            const auto paddingA_ri = paddingA ? paddingA->get_render_item() : nullptr;
            const auto paddingB_ri = paddingB ? paddingB->get_render_item() : nullptr;
            const auto marginA_ri  = marginA ? marginA->get_render_item() : nullptr;
            const auto marginB_ri  = marginB ? marginB->get_render_item() : nullptr;
            ok &= check(row && near(row->get_placement().height.value(), 50) &&
                            paddingA_ri && near_px(paddingA_ri->get_paddings().left, 4) &&
                            near_px(paddingA_ri->get_paddings().right, 12) &&
                            near_px(paddingA_ri->get_paddings().top, 16) &&
                            near_px(paddingA_ri->get_paddings().bottom, 8) &&
                            near_px(paddingA_ri->width(), 26) && near_px(paddingA_ri->height(), 34) &&
                            paddingA && near(paddingA->get_placement().x.value(), 4) &&
                            near(paddingA->get_placement().y.value(), 16) &&
                            paddingB_ri && near_px(paddingB_ri->get_paddings().left, 24) &&
                            near_px(paddingB_ri->get_paddings().right, 16) &&
                            near_px(paddingB_ri->get_paddings().top, 12) &&
                            near_px(paddingB_ri->get_paddings().bottom, 20) &&
                            near_px(paddingB_ri->width(), 50) && near_px(paddingB_ri->height(), 42) &&
                            paddingB && near(paddingB->get_placement().x.value(), 50) &&
                            near(paddingB->get_placement().y.value(), 12),
                        "row flex item percentage padding resolves against the flex container inline size");
            ok &= check(marginA_ri && near_px(marginA_ri->get_margins().left, 8) &&
                            near_px(marginA_ri->get_margins().right, 16) &&
                            near_px(marginA_ri->get_margins().top, 20) &&
                            near_px(marginA_ri->get_margins().bottom, 12) &&
                            near_px(marginA_ri->width(), 34) && near_px(marginA_ri->height(), 42) &&
                            marginA && near(marginA->get_placement().x.value(), 84) &&
                            near(marginA->get_placement().y.value(), 20) &&
                            marginB_ri && near_px(marginB_ri->get_margins().left, 28) &&
                            near_px(marginB_ri->get_margins().right, 20) &&
                            near_px(marginB_ri->get_margins().top, 16) &&
                            near_px(marginB_ri->get_margins().bottom, 24) &&
                            near_px(marginB_ri->width(), 58) && near_px(marginB_ri->height(), 50) &&
                            marginB && near(marginB->get_placement().x.value(), 138) &&
                            near(marginB->get_placement().y.value(), 16),
                        "row flex item percentage margins resolve against the flex container inline size");
        }
        {
            grid_test_container container;
            const auto          doc = document::createFromString(
                "<!doctype html><style>body{margin:0}"
                ".row{display:flex;width:200px;height:50px;align-items:flex-end}"
                ".item{flex:none;width:10px;height:10px}"
                ".paddingA{padding:8% 6% 4% 2%}.paddingB{padding:6% 8% 10% 12%}"
                ".marginA{margin:10% 8% 6% 4%}.marginB{margin:8% 10% 12% 14%}"
                "</style><div class=row id=row>"
                "<div class='item paddingA' id=paddingA></div>"
                "<div class='item paddingB' id=paddingB></div>"
                "<div class='item marginA' id=marginA></div>"
                "<div class='item marginB' id=marginB></div></div>",
                &container);
            doc->render(800);
            const auto paddingA = doc->root()->select_one("#paddingA");
            const auto paddingB = doc->root()->select_one("#paddingB");
            const auto marginA  = doc->root()->select_one("#marginA");
            const auto marginB  = doc->root()->select_one("#marginB");
            ok &= check(paddingA && paddingB && marginA && marginB &&
                            near(paddingA->get_placement().y.value(), 32) &&
                            near(paddingB->get_placement().y.value(), 20) &&
                            near(marginA->get_placement().y.value(), 28) &&
                            near(marginB->get_placement().y.value(), 16),
                        "align-items:flex-end positions percentage-padded and margined flex items by their outer sizes");
        }
        {
            grid_test_container container;
            const auto          doc = document::createFromString(
                "<!doctype html><style>body{margin:0}"
                ".row{display:flex;width:200px}"
                ".item{flex:none;width:10px;height:10px}"
                ".paddingA{padding:8% 6% 4% 2%}.marginA{margin:10% 8% 6% 4%}"
                ".paddingB{padding:6% 8% 10% 12%}.marginB{margin:8% 10% 12% 14%}"
                "</style><div class=row id=row>"
                "<div class='item paddingA marginA' id=combinedA></div>"
                "<div class='item paddingB marginB' id=combinedB></div></div>",
                &container);
            doc->render(800);
            const auto row       = doc->root()->select_one("#row");
            const auto combinedA = doc->root()->select_one("#combinedA");
            const auto combinedB = doc->root()->select_one("#combinedB");
            const auto a_ri      = combinedA ? combinedA->get_render_item() : nullptr;
            const auto b_ri      = combinedB ? combinedB->get_render_item() : nullptr;
            ok &= check(row && near(row->get_placement().height.value(), 82) && a_ri && b_ri &&
                            near_px(a_ri->width(), 50) && near_px(a_ri->height(), 66) &&
                            near_px(b_ri->width(), 98) && near_px(b_ri->height(), 82) &&
                            combinedA && near(combinedA->get_placement().x.value(), 12) &&
                            near(combinedA->get_placement().y.value(), 36) &&
                            combinedB && near(combinedB->get_placement().x.value(), 102) &&
                            near(combinedB->get_placement().y.value(), 28),
                        "flex item percentage padding and margins combine in the margin box");
        }
        {
            grid_test_container container;
            const auto          doc = document::createFromString(
                "<!doctype html><style>body{margin:0}"
                ".col{display:flex;flex-direction:column;width:200px}"
                ".item{flex:none;width:10px;height:10px}"
                ".padding{padding:8% 6% 4% 2%}.margin{margin:10% 8% 6% 4%}"
                "</style><div class=col id=col>"
                "<div class='item padding' id=padded></div>"
                "<div class='item margin' id=margined></div></div>",
                &container);
            doc->render(800);
            const auto col      = doc->root()->select_one("#col");
            const auto padded   = doc->root()->select_one("#padded");
            const auto margined = doc->root()->select_one("#margined");
            const auto padded_ri   = padded ? padded->get_render_item() : nullptr;
            const auto margined_ri = margined ? margined->get_render_item() : nullptr;
            ok &= check(col && near(col->get_placement().height.value(), 76) && padded_ri &&
                            near_px(padded_ri->get_paddings().left, 4) &&
                            near_px(padded_ri->get_paddings().right, 12) &&
                            near_px(padded_ri->get_paddings().top, 16) &&
                            near_px(padded_ri->get_paddings().bottom, 8) &&
                            near_px(padded_ri->width(), 26) && near_px(padded_ri->height(), 34) &&
                            padded && near(padded->get_placement().x.value(), 4) &&
                            near(padded->get_placement().y.value(), 16) && margined_ri &&
                            near_px(margined_ri->get_margins().left, 8) &&
                            near_px(margined_ri->get_margins().right, 16) &&
                            near_px(margined_ri->get_margins().top, 20) &&
                            near_px(margined_ri->get_margins().bottom, 12) &&
                            near_px(margined_ri->width(), 34) && near_px(margined_ri->height(), 42) &&
                            margined && near(margined->get_placement().x.value(), 8) &&
                            near(margined->get_placement().y.value(), 54),
                        "column flex item percentage padding and margins resolve against the container inline size");
        }
        {
            grid_test_container container;
            const auto          doc = document::createFromString(
                "<!doctype html><style>body{margin:0}"
                ".row{display:flex;width:50%}"
                ".item{flex:none;width:10px;height:10px;padding:8% 6% 4% 2%}"
                "</style><div class=row><div class=item id=item></div></div>",
                &container);
            const auto item = doc->root()->select_one("#item");
            doc->render(800);
            auto ri = item ? item->get_render_item() : nullptr;
            ok &= check(ri && near_px(ri->get_paddings().top, 32) && near_px(ri->get_paddings().left, 8) &&
                            near_px(ri->width(), 42) && near_px(ri->height(), 58),
                        "flex item percentage padding uses the flex container width on first render");
            doc->render(400);
            ri = item ? item->get_render_item() : nullptr;
            ok &= check(ri && near_px(ri->get_paddings().top, 16) && near_px(ri->get_paddings().left, 4) &&
                            near_px(ri->width(), 26) && near_px(ri->height(), 34),
                        "flex item percentage padding follows a resized flex container");
            doc->render(800);
            ri = item ? item->get_render_item() : nullptr;
            ok &= check(ri && near_px(ri->get_paddings().top, 32) && near_px(ri->get_paddings().left, 8) &&
                            near_px(ri->width(), 42) && near_px(ri->height(), 58),
                        "flex item percentage padding is restored when the flex container grows again");
        }
        {
            grid_test_container container;
            const auto          doc = document::createFromString(
                "<!doctype html><style>body{margin:0}"
                ".row{display:flex;width:200px}"
                ".item{flex:none;width:100px}"
                ".inner{height:10px;padding-left:10%}"
                "</style><div class=row><div class=item><div class=inner id=inner></div></div></div>",
                &container);
            doc->render(800);
            const auto inner = doc->root()->select_one("#inner");
            const auto ri    = inner ? inner->get_render_item() : nullptr;
            ok &= check(ri && near_px(ri->get_paddings().left, 10),
                        "flex item descendants resolve percentage outlines against the item content box");
        }
        return ok;
    }

    bool flex_item_blockification_tests()
    {
        using namespace litehtml;
        bool ok = true;

        {
            grid_test_container container;
            const auto          doc = document::createFromString(
                "<!doctype html><style>body{margin:0}"
                ".flex{display:flex;width:100px;height:40px;align-items:flex-end;justify-content:space-between}"
                ".flex::before{content:'';display:table-row;width:10px;height:10px;order:1;align-self:center}"
                ".flex::after{content:'';display:table-cell;width:10px;height:10px;order:-1;align-self:center}"
                "</style><div class=flex id=flex></div>",
                &container);
            doc->render(800);
            const auto  flex = doc->root()->select_one("#flex");
            element::ptr before;
            element::ptr after;
            if(flex)
            {
                for(const auto& child : flex->children())
                {
                    if(child->tag() == __tag_before_)
                    {
                        before = child;
                    } else if(child->tag() == __tag_after_)
                    {
                        after = child;
                    }
                }
            }
            ok &= check(flex && before && after && before->css().get_display() == display_block &&
                            after->css().get_display() == display_block &&
                            before->get_placement().x == 90_px && before->get_placement().y == 15_px &&
                            after->get_placement().x == 0_px && after->get_placement().y == 15_px,
                        "flex pseudo-elements with table-internal displays should blockify and honor order and "
                        "align-self");
        }
        return ok;
    }

    bool min_max_precedence_tests()
    {
        using namespace litehtml;
        bool ok = true;

        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0}"
            ".row{display:flex}.row>div{height:10px}"
            ".ra{flex:1 1 20px;max-width:60px}"
            ".rb{flex:1 1 20px;min-width:40px;max-width:60px}"
            ".rc{flex:1 1 40px;min-width:10px;max-width:60px}"
            "#w58{min-width:58px;max-width:20px}"
            "#w140{min-width:140px;max-width:20px}"
            ".col{display:flex;flex-direction:column;float:left;width:10px}"
            ".ca{flex:1 1 20px;max-height:60px}"
            ".cb{flex:1 1 20px;min-height:40px;max-height:60px}"
            ".cc{flex:1 1 40px;min-height:10px;max-height:60px}"
            "#h58{min-height:58px;max-height:20px}"
            "#h140{min-height:140px;max-height:20px}"
            "#rowh{display:flex;width:100px;min-height:30px;max-height:5px}"
            ".floatw{display:flex;flex-direction:column;float:left;min-width:30px;max-width:5px}"
            ".blockw{min-width:30px;max-width:5px;height:10px}"
            ".blockh{min-height:30px;max-height:5px}"
            ".fixedh{height:10px;min-height:30px;max-height:5px}"
            ".absflex{display:flex;width:100px;min-height:30px;max-height:5px;align-items:flex-end}"
            ".absflex>div{position:absolute;width:10px;height:10px}"
            "</style>"
            "<div class='row' id='w58'><div class='ra' id='w58a'></div><div class='rb' id='w58b'></div>"
            "<div class='rc' id='w58c'></div></div>"
            "<div class='row' id='w140'><div class='ra' id='w140a'></div><div class='rb' id='w140b'></div>"
            "<div class='rc' id='w140c'></div></div>"
            "<div class='col' id='h58'><div class='ca' id='h58a'></div><div class='cb' id='h58b'></div>"
            "<div class='cc' id='h58c'></div></div>"
            "<div class='col' id='h140'><div class='ca' id='h140a'></div><div class='cb' id='h140b'></div>"
            "<div class='cc' id='h140c'></div></div>"
            "<div id='rowh'><div style='height:10px'></div></div>"
            "<div class='floatw' id='floatw'><div style='width:14px;height:100px'></div></div>"
            "<div class='blockw' id='blockw'></div>"
            "<div class='blockh' id='blockh'></div>"
            "<div class='fixedh' id='fixedh'><div id='fixedhchild' style='height:50%'></div></div>"
            "<div class='absflex' id='absflex'><div id='absflexchild'></div></div>",
            &container);
        doc->render(800);

        const auto w58       = doc->root()->select_one("#w58");
        const auto w58a      = doc->root()->select_one("#w58a");
        const auto w58b      = doc->root()->select_one("#w58b");
        const auto w58c      = doc->root()->select_one("#w58c");
        const auto w140      = doc->root()->select_one("#w140");
        const auto w140a     = doc->root()->select_one("#w140a");
        const auto w140b     = doc->root()->select_one("#w140b");
        const auto w140c     = doc->root()->select_one("#w140c");
        const auto h58       = doc->root()->select_one("#h58");
        const auto h58a      = doc->root()->select_one("#h58a");
        const auto h58b      = doc->root()->select_one("#h58b");
        const auto h58c      = doc->root()->select_one("#h58c");
        const auto h140      = doc->root()->select_one("#h140");
        const auto h140a     = doc->root()->select_one("#h140a");
        const auto h140b     = doc->root()->select_one("#h140b");
        const auto h140c     = doc->root()->select_one("#h140c");
        const auto rowh      = doc->root()->select_one("#rowh");
        const auto floatw    = doc->root()->select_one("#floatw");
        const auto blockw    = doc->root()->select_one("#blockw");
        const auto blockh    = doc->root()->select_one("#blockh");
        const auto fixedh    = doc->root()->select_one("#fixedh");
        const auto fixedhchild = doc->root()->select_one("#fixedhchild");
        const auto absflex   = doc->root()->select_one("#absflex");
        const auto absflexchild = doc->root()->select_one("#absflexchild");

        ok &= check(w58 && w58->get_placement().width == 58_px, "row flex min-width wins over max-width");
        ok &= check(w58a && w58b && w58c && w58a->get_placement().width == 6_px &&
                        w58b->get_placement().width == 40_px && w58c->get_placement().width == 12_px,
                    "row flex items distribute against the min-width-clamped container");
        ok &= check(w140 && w140->get_placement().width == 140_px,
                    "row flex larger min-width wins over max-width");
        ok &= check(w140a && w140b && w140c && w140a->get_placement().width == 40_px &&
                        w140b->get_placement().width == 40_px && w140c->get_placement().width == 60_px,
                    "row flex items grow inside the min-width-clamped container");
        ok &= check(rowh && rowh->get_placement().height == 30_px,
                    "row flex min-height wins over max-height");
        ok &= check(h58 && h58->get_placement().height == 58_px,
                    "column flex min-height wins over max-height");
        ok &= check(h58a && h58b && h58c && h58a->get_placement().height == 6_px &&
                        h58b->get_placement().height == 40_px && h58c->get_placement().height == 12_px,
                    "column flex items shrink inside the min-height-clamped container");
        ok &= check(h140 && h140->get_placement().height == 140_px,
                    "column flex larger min-height wins over max-height");
        ok &= check(h140a && h140b && h140c && h140a->get_placement().height == 40_px &&
                        h140b->get_placement().height == 40_px && h140c->get_placement().height == 60_px,
                    "column flex items grow inside the min-height-clamped container");
        ok &= check(floatw && floatw->get_placement().width == 30_px,
                    "floated column flex min-width wins over max-width");
        ok &= check(blockw && blockw->get_placement().width == 30_px,
                    "block min-width wins over max-width");
        ok &= check(blockh && blockh->get_placement().height == 30_px,
                    "block min-height wins over max-height");
        ok &= check(fixedh && fixedh->get_placement().height == 30_px,
                    "definite block height is clamped to min-height over max-height");
        ok &= check(fixedhchild && fixedhchild->get_placement().height == 15_px,
                    "children resolve percentages against the min-height-clamped definite height");
        ok &= check(absflex && absflex->get_placement().height == 30_px,
                    "flex min-height wins over max-height for out-of-flow alignment");
        ok &= check(absflexchild && absflexchild->get_placement().y - absflex->get_placement().y == 20_px,
                    "out-of-flow flex alignment uses the min-height-clamped container height");
        return ok;
    }
} // namespace

int main()
{
    using namespace litehtml;
    bool           ok = check_parser_inputs();
    ok &= check_duplicate_stylesheets();
    math_container container;
    const auto     context = document::createFromString("<style>html{font-size:16px}</style>", &container);
    font_metrics   metrics;
    metrics.font_size   = 20;
    metrics.line_height = 30;
    metrics.x_height    = 10;
    metrics.ch_width    = 8;
    css_length length;
    struct example
    {
        const char* css;
        float       basis;
        float       expected;
    };
    const example valid[] = {
        {"calc(100% - 20px)",                        300, 280        },
        {"calc(10px + 2 * (3px - 1px))",             0,   14         },
        {"calc(1em + 2rem + 3ex + 4ch)",             0,   114        },
        {"1lh",                                      0,   30         },
        {"calc(1lh + 2px)",                          0,   32         },
        {"calc(1lh / 1px * 4px)",                    0,   120        },
        {"calc(1rlh + 2px)",                         0,   18         },
        {"calc(1in - 72pt + 2.54cm - 25.4mm + 1pc)", 0,   16         },
        {"calc(10vw + 10vh + 1vmin + 1vmax)",        0,   154        },
        {"calc((100vw / 20px) * 1px)",               0,   40         },
        {"calc((1in / 24px) * 2em)",                 0,   160        },
        {"calc(2px * 3px / 1px)",                    0,   6          },
        {"calc(1 / 2px * 4px * 3px)",                0,   6          },
        {"calc((100% / 50%) * 10px)",                200, 20         },
        {"min(50%, 150px)",                          200, 100        },
        {"min(50%, 150px)",                          400, 150        },
        {"max(calc(50% - 20px), 40px)",              100, 40         },
        {"clamp(40px, 50%, 120px)",                  200, 100        },
        {"clamp(120px, 50%, 40px)",                  200, 120        },
        {"clamp(none, 50%, 40px)",                   200, 40         },
        {"clamp(40px, 50%, none)",                   200, 100        },
        {"CALC(MAX(1px, 2px) + calc(3px))",          0,   5          },
        {"calc(-10px + +5px)",                       0,   -5         },
        {"calc((1px / 0) * 0)",                      0,   0          },
        {"min(calc(0px / 0), 10px)",                 0,   0          },
        {"calc(pi * 1px)",                           0,   3.14159265f}
    };
    for(const auto& value : valid)
    {
        ok &= check(parse(value.css, length), std::string("parse: ") + value.css);
        ok &= check(near(context->to_pixels(length, metrics, pixel_t(value.basis)).value(), value.expected),
                    std::string("evaluate: ") + value.css);
    }
    const char* invalid[] = {"calc()",
                             "calc(1px +)",
                             "calc(1px, 2px)",
                             "calc(1px + 1)",
                             "calc(0)",
                             "calc(2px * 3px)",
                             "calc(1px / 2px)",
                             "calc(1px +2px)",
                             "calc(1px+ 2px)",
                             "calc(1px/**/+/**/2px)",
                             "calc(1px + 1fr)",
                             "min()",
                             "min(1px,)",
                             "max(1px, 2)",
                             "clamp(1px, 2px)",
                             "clamp(1px, 2px, 3px, 4px)",
                             "clamp(1px, none, 3px)",
                             "calc(sin(1px))",
                             "calc(auto)"};
    for(const auto* css : invalid)
    {
        length.set_value(37, css_units_px);
        ok &= check(!parse(css, length) && near(length.val(), 37), std::string("reject atomically: ") + css);
    }
    style sizing;
    sizing.add("width:min-content; height:max-content; min-width:fit-content; "
               "min-height:fit-content(calc(10px + 50%)); max-width:fit-content(2em); max-height:fit-content(20px)");
    ok                  &= check(sizing.get_property(_width_).is<css_length>() &&
                                     sizing.get_property(_width_).get<css_length>().predef() == sizing_min_content &&
                                     sizing.get_property(_height_).get<css_length>().predef() == sizing_max_content &&
                                     sizing.get_property(_min_width_).get<css_length>().predef() == sizing_fit_content,
                                 "parse intrinsic sizing keywords");
    auto calculated_fit  = sizing.get_property(_min_height_).get<css_length>();
    auto relative_fit    = sizing.get_property(_max_width_).get<css_length>();
    context->cvt_units(calculated_fit, metrics, 0_px);
    context->cvt_units(relative_fit, metrics, 0_px);
    ok &= check(calculated_fit.fit_content_argument() && calculated_fit.has_percentage() &&
                    near(calculated_fit.fit_content_argument()->calc_percent(100_px).value(), 60) &&
                    relative_fit.fit_content_argument() &&
                    near(relative_fit.fit_content_argument()->calc_percent(0_px).value(), 40) &&
                    sizing.get_property(_max_height_).get<css_length>().fit_content_argument(),
                "preserve and resolve fit-content arguments");
    style invalid_sizing;
    invalid_sizing.add("width:17px; width:fit-content(-1px); width:fit-content(10px,20px); "
                       "padding-left:3px; padding-left:fit-content(10px)");
    ok                   &= check(near(invalid_sizing.get_property(_width_).get<css_length>().val(), 17) &&
                                      near(invalid_sizing.get_property(_padding_left_).get<css_length>().val(), 3),
                                  "reject invalid fit-content and keep it out of unrelated properties");
    std::string long_sum  = "calc(1px";
    for(int i = 1; i < 32; i++)
    {
        long_sum += " + 1px";
    }
    long_sum += ')';
    ok       &= check(parse(long_sum, length) && near(length.calc_percent(0).value(), 32),
                      "operator whitespace survives the large-token normalization path");
    long_sum.erase(8, 1);
    ok &= check(!parse(long_sum, length), "large-token normalization does not manufacture missing operator whitespace");
    ok &= check(parse("calc(-20px)", length, f_length | f_positive) &&
                    near(context->to_pixels(length, metrics, 0).value(), 0),
                "negative calculated lengths clamp at the consuming property");
    ok &= check(parse("calc(100% / 50% * 10px)", length, f_length) &&
                    near(context->to_pixels(length, metrics, 0).value(), 20),
                "unhinted percentage ratios cancel without a containing-block basis");
    ok &= check(parse("calc(100% - 100% + 10px)", length) && length.has_percentage(),
                "cancelled percentages retain computed-value dependency");
    ok &=
        check(parse("calc(infinity * 1px)", length) && std::isfinite(context->to_pixels(length, metrics, 0).value()) &&
                  context->to_pixels(length, metrics, 0) > 1000000_px,
              "infinity is censored to the supported finite pixel range");
    ok        &= check(parse("min(50%, 150px)", length), "parse shared expression");
    auto copy  = length;
    copy.resolve_units(
        [&](float value, css_units unit) { return context->to_pixels(css_length(value, unit), metrics, 0).value(); });
    ok &= check(near(copy.calc_percent(200).value(), 100) && near(copy.calc_percent(400).value(), 150) &&
                    near(context->to_pixels(length, metrics, 200).value(), 100),
                "copying and repeated evaluation retain independent percentage bases");
    css_length roundtrip;
    ok &= check(parse(copy.to_string(), roundtrip) && near(context->to_pixels(roundtrip, metrics, 400).value(), 150),
                "math diagnostics retain the expression rather than freezing an arbitrary percentage basis");

    const auto doc = document::createFromString(
        "<!doctype html><style>body{margin:0}#host{width:100%;height:200px;font-size:20px}"
        "#box{--size:20px;width:calc(100% - var(--size));height:clamp(20px,50%,120px);"
        "padding:calc(2px + 1%);margin-left:calc(-10px + 5px);border:calc(1px + 1px) solid}"
        "#font{font-size:calc(50% + 2px);line-height:calc(100% + 3px)}"
        "#metrics{font-size:calc(1ex + 2ch + 1px)}"
        "#ex{font-size:1ex}#ch{font-size:8ch}#lhhost{font-size:20px;line-height:30px}#lh{font-size:1lh}"
        "#number{line-height:calc(1em / 10px)}"
        "#number span{font-size:10px}"
        "#bad{width:77px;width:calc(1px + 1)}"
        "#vars{--a:10px;--sum:10px + 20px;width:calc(var(--a) + var(--a) + var(--sum))}"
        "#fallback{width:calc(var(--missing, 20px + 10px) + 5px)}"
        "#cycle{--loop:var(--loop,11px);width:calc(var(--loop,19px) + 1px)}"
        "#invalidvar{--bad:1px + 1;width:77px;width:calc(var(--bad))}"
        "#background{width:200px;height:100px;background:url(test) no-repeat;"
        "background-size:calc(50% - 10px) max(10px,20%);background-position:calc(50% + 5px) 0}"
        "#gradient{width:200px;height:20px;background:linear-gradient(to right,red calc(50% - 10px),blue 100%)}"
        "</style><div id=host><div id=box></div><div id=font>x</div><div id=metrics></div>"
        "<div id=ex></div><div id=ch></div>"
        "<div id=number><span>x</span></div>"
        "<div id=bad></div><div id=vars></div><div id=fallback></div><div id=cycle></div><div "
        "id=invalidvar></div></div>"
        "<div id=background></div><div id=gradient></div><div id=lhhost><div id=lh></div></div>",
        &container);
    const auto box = doc->root()->select_one("#box");
    doc->render(300);
    ok &= check(box && near(box->get_placement().width.value(), 280) &&
                    near(box->get_placement().height.value(), 100) && near(box->get_placement().x.value(), 2),
                "content dimensions and padding/border/margin offsets");
    doc->render(400);
    ok &= check(box && near(box->get_placement().width.value(), 380) && near(box->get_placement().x.value(), 3),
                "percentage calculations re-evaluate on render");
    const auto font  = doc->root()->select_one("#font");
    ok              &= check(font && near(font->css().get_font_size().value(), 12) &&
                                 near(font->css().line_height().computed_value.value(), 15),
                             "font percentages use inherited font size; line height uses current font size");
    const auto font_metrics_probe = doc->root()->select_one("#metrics");
    ok &= check(font_metrics_probe && near(font_metrics_probe->css().get_font_size().value(), 21),
                "font-size calculations use parent x-height and character metrics, not just its font size");
    const auto ex_probe = doc->root()->select_one("#ex");
    const auto ch_probe = doc->root()->select_one("#ch");
    const auto lh_probe = doc->root()->select_one("#lh");
    ok &= check(ex_probe && ch_probe && lh_probe && near(ex_probe->css().get_font_size().value(), 10) &&
                    near(ch_probe->css().get_font_size().value(), 40) &&
                    near(lh_probe->css().get_font_size().value(), 30),
                "non-expression font-size ex/ch/lh use parent font metrics");
    const auto number  = doc->root()->select_one("#number span");
    ok                &= check(number && near(number->css().line_height().computed_value.value(), 20),
                               "calculated unitless line height inherits as a multiplier");
    const auto bad     = doc->root()->select_one("#bad");
    ok &= check(bad && near(bad->get_placement().width.value(), 77), "invalid calculations preserve the cascade");
    const auto vars     = doc->root()->select_one("#vars");
    const auto fallback = doc->root()->select_one("#fallback");
    ok &=
        check(vars && near(vars->get_placement().width.value(), 50), "repeated variables and expression substitution");
    ok &= check(fallback && near(fallback->get_placement().width.value(), 35), "math in variable fallbacks");
    const auto cycle      = doc->root()->select_one("#cycle");
    const auto invalidvar = doc->root()->select_one("#invalidvar");
    ok &= check(cycle && near(cycle->get_placement().width.value(), 20), "cyclic variables use the consuming fallback");
    ok &= check(invalidvar && near(invalidvar->get_placement().width.value(), 400),
                "invalid-at-computed-value math uses the property's initial value, not an earlier declaration");

    struct nested_layout
    {
        const char* display;
        int         depth;
    };
    const nested_layout nested_layouts[] = {
        {"block",                      12},
        {"flex;flex-direction:column", 7 },
        {"grid",                       7 },
    };
    for(const auto& layout : nested_layouts)
    {
        const auto measure_nested = [&](const char* property) {
            std::string markup  = "<!doctype html><style>body{margin:0}div{display:";
            markup             += layout.display;
            if(property)
            {
                markup += ';';
                markup += property;
                markup += ":max-content";
            }
            markup += "}img{display:block}</style><div id=outer>";
            for(int i = 0; i < layout.depth; ++i)
            {
                markup += "<div>";
            }
            markup += "<img src=test>";
            for(int i = 0; i < layout.depth; ++i)
            {
                markup += "</div>";
            }
            markup                     += "</div>";
            const auto nested_doc       = document::createFromString(markup.c_str(), &container);
            container.image_size_calls  = 0;
            nested_doc->render(100);
            const auto nested = nested_doc->root()->select_one("#outer");
            return std::make_pair(container.image_size_calls, nested ? nested->get_placement().height.value() : -1.0f);
        };
        const auto control = measure_nested(nullptr);
        for(const auto* property : {"min-height", "max-height"})
        {
            const auto feature = measure_nested(property);
            const auto limit   = std::max(64, control.first * 4);
            if(feature.first > limit)
            {
                std::cerr << "image measurements: " << feature.first << ", limit: " << limit << '\n';
            }
            ok &= check(control.second >= 0 && near(feature.second, control.second) && feature.first <= limit,
                        std::string("nested intrinsic ") + property + " measurement: " + layout.display);
        }
    }

    doc->draw(0, 0, 0, nullptr);
    ok &= check(near(container.image_box.width.value(), 90) && near(container.image_box.height.value(), 20),
                "background size uses the background positioning area");
    ok &= check(container.stops.size() == 3 && near(container.stops[1].offset, 0.45f),
                "gradient stops resolve mixed percentages against the gradient line");

    const auto layouts = document::createFromString(
        "<!doctype html><style>body{margin:0}.flex{display:flex;width:300px}.flex div{height:10px}"
        "#flexitem{flex:0 0 calc(50% - 10px)}"
        ".grid{display:grid;width:300px;grid-template-columns:calc(50% - 10px) 1fr;column-gap:calc(5% + 5px)}"
        ".grid div{height:10px}"
        ".repeat{display:grid;width:300px;grid-template-columns:repeat(auto-fit,calc(25% - 5px));gap:10px}"
        ".repeat div{height:10px}"
        ".floor{display:grid;width:100px;grid-template-columns:"
        "repeat(auto-fit,minmax(calc(100% - 10px),calc(100% - 100px)))}.floor div{height:50px}"
        "#indefinite{height:calc(50% + 10px)}#indefinite div{height:30px}"
        "table{border-spacing:0;width:300px}td{padding:0;height:10px}"
        "#cell{width:calc(50% - 10px)}"
        "#rowgap{display:grid;width:100px;row-gap:calc(10px + 0%)}#rowgap div{height:10px}"
        "#shorthand{--g:20px;margin:0 var(--g) 5px;height:10px}"
        "</style><div class=flex><div id=flexitem></div></div>"
        "<div class=grid><div id=grid1></div><div id=grid2></div></div>"
        "<div class=repeat><div id=repeat1></div><div id=repeat2></div><div></div><div></div></div>"
        "<div class=floor><div></div><div id=floor2></div></div>"
        "<div id=indefinite><div></div></div>"
        "<table><tr><td id=cell></td><td></td></tr></table>"
        "<div id=rowgap><div></div><div></div></div><div id=shorthand></div>",
        &container);
    layouts->render(800);
    const auto flexitem    = layouts->root()->select_one("#flexitem");
    const auto grid1       = layouts->root()->select_one("#grid1");
    const auto grid2       = layouts->root()->select_one("#grid2");
    const auto repeat2     = layouts->root()->select_one("#repeat2");
    const auto indefinite  = layouts->root()->select_one("#indefinite");
    const auto cell        = layouts->root()->select_one("#cell");
    const auto floor2      = layouts->root()->select_one("#floor2");
    ok                    &= check(flexitem && near(flexitem->get_placement().width.value(), 140), "mixed flex basis");
    ok &= check(grid1 && grid2 && near(grid1->get_placement().width.value(), 140) &&
                    near(grid2->get_placement().x.value(), 160) && near(grid2->get_placement().width.value(), 140),
                "grid tracks and mixed percentage gaps");
    ok &= check(repeat2 && near(repeat2->get_placement().x.value(), 80), "calc tracks in grid auto-repeat");
    const auto floor      = layouts->root()->select_one(".floor");
    ok                   &= check(floor2 && floor && near(floor2->get_placement().x.value(), 0) &&
                                      near((floor2->get_placement().y - floor->get_placement().y).value(), 50),
                                  "auto-repeat floors its definite maximum by its definite minimum");
    ok                   &= check(indefinite && near(indefinite->get_placement().height.value(), 30),
                                  "percentage-dependent height stays auto in an indefinite containing block");
    ok                   &= check(cell && near(cell->get_placement().width.value(), 140), "mixed table cell sizing");
    const auto rowgap     = layouts->root()->select_one("#rowgap");
    const auto shorthand  = layouts->root()->select_one("#shorthand");
    ok                   &= check(rowgap && near(rowgap->get_placement().height.value(), 30),
                                  "indefinite row gaps keep the fixed part of a mixed percentage calculation");
    ok                   &= check(shorthand && near(shorthand->get_placement().x.value(), 20) &&
                                      near(shorthand->get_placement().width.value(), 760),
                                  "variables in non-grid shorthands expand into their longhands");

    const auto root_font = document::createFromString("<style>html{font-size:calc(1rem + 4px)}</style>", &container);
    ok &= check(near(root_font->root()->css().get_font_size().value(), 20), "root font rem uses the initial font size");
    const auto initial_metrics =
        document::createFromString("<style>html{font-size:calc(1ex + 1ch + 4px)}</style>", &container);
    ok &= check(near(initial_metrics->root()->css().get_font_size().value(), 16),
                "root font calculations use the initial font's actual x-height and character metrics");
    const auto plain_root = document::createFromString("<style>html{font-size:1ex}</style>", &container);
    ok &= check(near(plain_root->root()->css().get_font_size().value(), 8),
                "root plain ex font-size uses the initial font's x-height");
    const auto plain_root_rem = document::createFromString("<style>html{font-size:1rem}</style>", &container);
    ok &= check(near(plain_root_rem->root()->css().get_font_size().value(), 16),
                "root plain rem font-size uses the initial font size");
    const auto scaled_root_rem = document::createFromString("<style>html{font-size:2rem}</style>", &container);
    ok &= check(near(scaled_root_rem->root()->css().get_font_size().value(), 32),
                "root plain rem font-size scales the initial font size");
    const auto var_root_rem = document::createFromString(
        "<style>:root{--font-size-base:1rem}body,html{font-size:1rem;font-size:var(--font-size-base)}"
        "input{font-size:1rem;font-size:var(--font-size-base)}</style><input id=email>",
        &container);
    const auto email = var_root_rem->root()->select_one("#email");
    ok &= check(near(var_root_rem->root()->css().get_font_size().value(), 16) && email &&
                    near(email->css().get_font_size().value(), 16) && email->css().get_font() != 0,
                "root rem through custom properties gives controls a non-null font");
    const auto descendant_rem = document::createFromString(
        "<style>html{font-size:20px}body,div{font-size:2rem}</style><div id=child></div>", &container);
    const auto child = descendant_rem->root()->select_one("#child");
    ok &= check(child && near(child->css().get_font_size().value(), 40),
                "descendant rem font-size still uses the computed root font size");
    container.viewport_width = 400;
    const auto viewport_doc  = document::createFromString(
        "<style>body{margin:0}div{width:calc(100vw / 20px * 1em)}</style><div id=viewport></div>", &container);
    viewport_doc->render(400);
    const auto viewport  = viewport_doc->root()->select_one("#viewport");
    ok                  &= check(viewport && near(viewport->get_placement().width.value(), 320),
                                 "typed viewport ratios resolve before length multiplication");
    const auto overflow  = document::createFromString(
        "<style>div{line-height:calc(infinity)}span{font-size:10px}</style><div><span id=huge></span></div>",
        &container);
    const auto huge  = overflow->root()->select_one("#huge");
    ok              &= check(huge && std::isfinite(huge->css().line_height().computed_value.value()) &&
                                 huge->css().line_height().computed_value > 1000000_px,
                             "inherited non-finite calculated number values cannot overflow line-height geometry");

    std::string nested_flex =
        "<!doctype html><style>body{margin:0}.row{display:flex}.column{display:flex;flex-direction:column}"
        "img{display:block;width:10px;height:10px}</style>";
    for(int depth = 0; depth < 10; ++depth)
    {
        nested_flex += depth % 2 == 0 ? "<div class=row>" : "<div class=column>";
    }
    nested_flex += "<img id=nested-image src=test>";
    for(int depth = 0; depth < 10; ++depth)
    {
        nested_flex += "</div>";
    }
    const auto nested          = document::createFromString(nested_flex, &container);
    container.image_size_calls = 0;
    nested->render(800);
    ok &= check(container.image_size_calls < 128, "nested flex does not repeatedly measure the same image subtree");
    const auto nested_image  = nested->root()->select_one("#nested-image");
    ok                      &= check(nested_image && near(nested_image->get_placement().height.value(), 10),
                                     "reusing nested flex measurements preserves image height");

    const auto stretch = document::createFromString(
        "<!doctype html><style>body{margin:0}.row{display:flex;width:300px}"
        ".item{flex:1}.peer{width:20px;height:80px}.percent{height:50%}"
        ".column{display:flex;flex-direction:column;width:150px}"
        ".definite-column{display:flex;flex-direction:column;width:150px;height:100px}"
        ".natural{height:30px}.relative{position:relative;top:3px}"
        "#bounded{display:flex;flex-direction:column;min-height:100px}"
        "#growing{flex-grow:1;height:10px}"
        "</style><div class=row><div class=item id=stretched><div class=percent id=percent></div></div>"
        "<div class=peer></div></div><div class=column><div id=column-item>"
        "<div class=natural></div><div class=percent id=column-percent></div></div></div>"
        "<div class=definite-column><div id=definite-column-item>"
        "<div class=natural></div><div class=percent id=definite-column-percent></div></div></div>"
        "<div class=row><div id=bounded><div id=growing></div></div></div>"
        "<div style='width:120px;line-height:20px'><span class=relative id=relative>"
        "one <span style='vertical-align:top'>two three four five</span> six seven eight</span></div>",
        &container);
    stretch->render(800);
    const auto stretched               = stretch->root()->select_one("#stretched");
    const auto percent                 = stretch->root()->select_one("#percent");
    const auto column_percent          = stretch->root()->select_one("#column-percent");
    const auto definite_column_percent = stretch->root()->select_one("#definite-column-percent");
    const auto relative                = stretch->root()->select_one("#relative");
    const auto growing                 = stretch->root()->select_one("#growing");
    ok &= check(stretched && percent && near(stretched->get_placement().height.value(), 80) &&
                    near(percent->get_placement().height.value(), 40),
                "stretch still establishes a definite percentage height");
    ok &= check(column_percent && near(column_percent->get_placement().height.value(), 0),
                "auto-height column flex item resolves percentage descendants against an indefinite main size");
    ok &= check(definite_column_percent && near(definite_column_percent->get_placement().height.value(), 15),
                "column final layout still resolves percentage descendants");
    ok &= check(growing && near(growing->get_placement().height.value(), 100),
                "stretch still redistributes space inside a min-height-clamped column");
    const auto relative_position  = relative->get_placement();
    stretch->render(400);
    stretch->render(800);
    ok &= check(near(percent->get_placement().height.value(), 40) &&
                    near(column_percent->get_placement().height.value(), 0) &&
                    near(definite_column_percent->get_placement().height.value(), 15) &&
                    near(relative->get_placement().x.value(), relative_position.x.value()) &&
                    near(relative->get_placement().y.value(), relative_position.y.value()) &&
                    near(relative->get_placement().height.value(), relative_position.height.value()),
                "repeated layout and resizing preserve percentage heights and relative inline positions");

    // A nested column flex item whose flex basis is content-based has an indefinite main size even
    // when the outer column flex container auto-sizes to its content (WPT percentage-heights-008).
    const auto nested_column = document::createFromString(
        "<!doctype html><style>body{margin:0}.column{display:flex;flex-direction:column;width:200px}"
        ".fixed{width:100px;height:100px}.half{height:50%}"
        "</style><div class=column id=outer><div class=column id=inner>"
        "<div class=fixed id=fixed></div><div class=half id=half></div>"
        "</div></div>",
        &container);
    nested_column->render(800);
    const auto nested_outer = nested_column->root()->select_one("#outer");
    const auto nested_inner = nested_column->root()->select_one("#inner");
    const auto nested_fixed = nested_column->root()->select_one("#fixed");
    const auto nested_half  = nested_column->root()->select_one("#half");
    ok &= check(nested_outer && nested_inner && nested_fixed && nested_half &&
                    near(nested_outer->get_placement().height.value(), 100) &&
                    near(nested_inner->get_placement().height.value(), 100) &&
                    near(nested_fixed->get_placement().height.value(), 100) &&
                    near(nested_half->get_placement().height.value(), 0),
                "nested column flex items resolve percentage heights against an indefinite main size");

    // Flex measures items several times; descendants of reused layouts must end up at the final layout.
    const auto reused = document::createFromString(
        "<!doctype html><style>body{margin:0}.row{display:flex}.column{display:flex;flex-direction:column}"
        "table{border-spacing:0}td{padding:0;vertical-align:middle}"
        ".tall{width:10px;height:40px}.box{width:10px;height:10px}.abs{position:absolute;left:5px;bottom:7px}"
        "</style><div class=row><div class=column><div class=row><div style='flex:1'><table><tr>"
        "<td><div class=tall></div></td><td><div class=box id=middle></div></td><td style='vertical-align:bottom'><div "
        "class=box id=bottom></div></td>"
        "</tr></table></div><div class=box></div></div></div></div>"
        "<div class=row><div class=column><div class=row><div style='flex:1;position:relative;height:50px'>"
        "<div class='box abs' id=absolute></div></div></div></div></div>",
        &container);
    const auto reused_middle   = reused->root()->select_one("#middle");
    const auto reused_bottom   = reused->root()->select_one("#bottom");
    const auto reused_absolute = reused->root()->select_one("#absolute");
    for(const int width : {800, 200, 800})
    {
        reused->render(width);
        ok &= check(reused_middle && near(reused_middle->get_placement().y.value(), 15) && reused_bottom &&
                        near(reused_bottom->get_placement().y.value(), 30),
                    "table cell vertical alignment survives reused flex layouts");
        ok &= check(reused_absolute && near(reused_absolute->get_placement().x.value(), 5) &&
                        near(reused_absolute->get_placement().y.value(), 73),
                    "absolute descendants of reused flex layouts use the final containing block");
    }

    {
        math_container positioned_container;
        const auto     positioned =
            document::createFromString("<!doctype html><style>body{margin:0}"
                                       "#relative{position:relative;left:20px;top:30px;width:300px;height:120px}"
                                       "#absolute{position:absolute;left:10px;top:15px;width:100px;height:80px}"
                                       "#fixed{position:fixed;left:50%;top:7px;width:40px;height:20px}"
                                       "#inside{position:absolute;left:50%;top:0;width:10px;height:10px}"
                                       "</style><div id=relative><div><div id=absolute><div><div id=fixed>"
                                       "<div><div id=inside></div></div></div></div></div></div></div>",
                                       &positioned_container);
        const auto absolute  = positioned->root()->select_one("#absolute");
        const auto fixed     = positioned->root()->select_one("#fixed");
        const auto inside    = positioned->root()->select_one("#inside");
        ok                  &= check(absolute && fixed && inside, "positioned test elements exist");
        if(absolute && fixed && inside)
        {
            const auto absolute_render = absolute->get_render_item();
            const auto fixed_render    = fixed->get_render_item();
            const auto inside_render   = inside->get_render_item();
            for(const int width : {800, 400, 800})
            {
                positioned_container.viewport_width = width;
                positioned->render(width);
                ok &= check(near(absolute->get_placement().x.value(), 30) &&
                                near(absolute->get_placement().y.value(), 45) &&
                                near(fixed->get_placement().x.value(), width / 2.0f) &&
                                near(inside->get_placement().x.value(), width / 2.0f + 20),
                            "nested positioned elements retain their containing blocks across resizing");
            }
            ok &= check(absolute_render && fixed_render && inside_render, "positioned test renderers exist");
            if(absolute_render && fixed_render && inside_render)
            {
                // Sentinel positions reveal whether each nested element was processed.
                absolute_render->pos().x            = 77_px;
                inside_render->pos().x              = 88_px;
                positioned_container.viewport_width = 600;
                positioned->render(600, render_fixed_only);
                position::vector fixed_boxes;
                positioned->get_fixed_boxes(fixed_boxes);
                ok &= check(absolute_render->pos().x == 77_px && inside_render->pos().x == 88_px &&
                                near(fixed->get_placement().x.value(), 300) && fixed_boxes.size() == 1,
                            "fixed-only layout traverses excluded ancestors without relaying out nested absolutes");

                fixed_render->pos().x = 123_px;
                positioned->root_render()->render_positioned(render_no_fixed);
                ok &= check(absolute_render->pos().x == 10_px && fixed_render->pos().x == 123_px &&
                                inside_render->pos().x == 20_px,
                            "no-fixed layout skips nested fixed boxes but reaches their absolute descendants");
                positioned->render(600, render_no_fixed);
                positioned->get_fixed_boxes(fixed_boxes);
                ok &= check(fixed_boxes.empty(), "no-fixed document layout clears fixed-box bookkeeping");
            }
        }
    }
    {
        math_container changing_container;
        const auto     changing = document::createFromString(
            "<style>body{margin:0}#fixed{position:fixed;left:1px;top:2px;width:10px;height:10px}"
            "@media(max-width:500px){#fixed{display:none}}</style><div id=fixed></div>",
            &changing_container);
        position::vector fixed_boxes;
        changing->render(800);
        changing->get_fixed_boxes(fixed_boxes);
        ok                                &= check(fixed_boxes.size() == 1, "fixed layout registers its redraw bounds");
        changing_container.viewport_width  = 400;
        changing->media_changed();
        changing->render(400);
        changing->get_fixed_boxes(fixed_boxes);
        ok &= check(fixed_boxes.empty(), "removing the last fixed box clears stale redraw bounds");

        const auto relatives = document::createFromString(
            "<style>div{position:relative}</style><div><div><div></div></div></div>", &changing_container);
        relatives->render(400);
        changing_container.viewport_calls = 0;
        relatives->root_render()->render_positioned();
        ok &= check(changing_container.viewport_calls == 1, "positioned traversal reads the viewport once");
    }
    {
        grid_test_container direction_container;
        const auto          directional = document::createFromString(
            "<!doctype html><style>body{margin:0}.row{display:flex;width:100px;height:20px}"
            ".row>i{display:block;width:20px;height:10px;flex:none}"
            "#group{direction:rtl;--pair:5px 13px;--dir:RTL;--border:4px solid red}"
            "#probe{margin-left:2px;margin-inline:var(--pair);margin-right:7px;"
            "padding-left:1px;padding-inline-start:8px;border-inline-start:4px solid #123456;"
            "inset-inline-start:3px}"
            "#important{padding-right:3px!important;padding-inline-start:8px}"
            "#logical-important{margin-inline-start:5px!important;margin-right:9px}"
            "#variable-border{border-inline-start:var(--border);border-right-color:blue}"
            "#invalid-border{border-right:6px solid red;border-inline-start:var(--missing)}"
            "#source{direction:rtl;margin-left:3px;margin-right:11px}"
            "#inherit{direction:ltr;margin-inline:inherit}</style>"
            "<div id=group><div id=probe></div><div id=important></div><div id=logical-important></div>"
            "<div id=variable-border></div><div id=invalid-border></div>"
            "<div class=row><i id=inherited></i></div>"
            "<div class=row style='direction:initial'><i id=initial></i></div>"
            "<div class=row style='direction:unset'><i id=unset></i></div>"
            "<div class=row dir=LTR><i id=attr></i></div>"
            "<div class=row dir=RTL style='direction:ltr'><i id=override></i></div>"
            "<div class=row style='direction:ltr;direction:invalid'><i id=invalid></i></div>"
            "<div class=row style='direction:var(--dir)'><i id=variable></i></div>"
            "<div class=row style='direction:var(--missing)'><i id=invalid-variable></i></div>"
            "<div class=row dir=auto><i id=auto></i></div>"
            "</div><div id=source><div id=inherit></div></div><img id=direction-image dir=RTL>",
            &direction_container);
        directional->render(800);
        const auto probe             = directional->root()->select_one("#probe");
        const auto important         = directional->root()->select_one("#important");
        const auto logical_important = directional->root()->select_one("#logical-important");
        const auto variable_border   = directional->root()->select_one("#variable-border");
        const auto invalid_border    = directional->root()->select_one("#invalid-border");
        const auto inherit           = directional->root()->select_one("#inherit");
        const auto inherited         = directional->root()->select_one("#inherited");
        const auto initial           = directional->root()->select_one("#initial");
        const auto unset             = directional->root()->select_one("#unset");
        const auto attr              = directional->root()->select_one("#attr");
        const auto override          = directional->root()->select_one("#override");
        const auto invalid           = directional->root()->select_one("#invalid");
        const auto variable          = directional->root()->select_one("#variable");
        const auto invalid_variable  = directional->root()->select_one("#invalid-variable");
        const auto automatic         = directional->root()->select_one("#auto");
        const auto image             = directional->root()->select_one("#direction-image");
        ok &= check(probe && important && logical_important && variable_border && invalid_border && inherit &&
                        inherited && initial && unset && attr && override && invalid && variable && invalid_variable &&
                        automatic && image,
                    "direction test elements exist");
        if(probe && important && logical_important && variable_border && invalid_border && inherit && inherited &&
           initial && unset && attr && override && invalid && variable && invalid_variable && automatic && image)
        {
            const auto& css = probe->css();
            ok &= check(near(css.get_margins().left.val(), 13) && near(css.get_margins().right.val(), 7) &&
                            near(css.get_padding().left.val(), 1) && near(css.get_padding().right.val(), 8) &&
                            near(css.get_borders().right.width.val(), 4) && near(css.get_offsets().right.val(), 3),
                        "RTL logical properties preserve variable shorthand and physical cascade order");
            ok &= check(near(important->css().get_padding().right.val(), 3),
                        "an important physical property wins over a later logical property");
            ok &= check(near(logical_important->css().get_margins().right.val(), 5),
                        "an important logical property wins over a later physical property");
            ok &= check(near(variable_border->css().get_borders().right.width.val(), 4) &&
                            variable_border->css().get_borders().right.style == border_style_solid &&
                            variable_border->css().get_borders().right.color == web_color(0, 0, 255),
                        "a logical border variable preserves a later physical longhand");
            ok &= check(invalid_border->css().get_borders().right.style == border_style_none,
                        "an invalid logical border variable resets every side longhand");
            ok &= check(near(inherit->css().get_margins().left.val(), 3) &&
                            near(inherit->css().get_margins().right.val(), 11),
                        "logical inheritance uses the parent's corresponding physical sides");
            ok &= check(inherited->css().get_direction() == css_direction_rtl &&
                            initial->css().get_direction() == css_direction_ltr &&
                            unset->css().get_direction() == css_direction_rtl &&
                            attr->css().get_direction() == css_direction_ltr &&
                            override->css().get_direction() == css_direction_ltr &&
                            invalid->css().get_direction() == css_direction_ltr &&
                            variable->css().get_direction() == css_direction_rtl &&
                            invalid_variable->css().get_direction() == css_direction_rtl &&
                            automatic->css().get_direction() == css_direction_rtl &&
                            image->css().get_direction() == css_direction_rtl,
                        "direction inherits, resets, and respects HTML attributes and CSS precedence");
            const auto relative_x = [](const element::ptr& item) {
                return item->get_placement().x - item->parent()->get_placement().x;
            };
            ok &= check(relative_x(inherited) == 80_px && relative_x(initial) == 0_px &&
                            relative_x(unset) == 80_px && relative_x(attr) == 0_px &&
                            relative_x(override) == 0_px && relative_x(invalid) == 0_px &&
                            relative_x(variable) == 80_px && relative_x(invalid_variable) == 80_px &&
                            relative_x(automatic) == 80_px,
                        "inherited and overridden direction controls flex item placement");
        }

        const auto axes =
            document::createFromString("<style>body{margin:0}.flex{display:flex;direction:rtl;width:100px;height:20px}"
                                       ".reverse{flex-direction:row-reverse}.column{flex-direction:column}"
                                       "i{display:block;flex:none;width:20px;height:10px}"
                                       "#row-start{justify-content:start}#row-end{justify-content:end}"
                                       "#column-start{align-items:start}#column-self{align-items:self-start}"
                                       "#column-self i{direction:ltr}#positioned{position:relative}"
                                       "#relative{position:relative;inset-inline:3px 7px}"
                                       "#absolute{position:absolute;left:5px;right:7px}</style>"
                                       "<div class='flex reverse' id=row-start><i id=a></i></div>"
                                       "<div class='flex reverse' id=row-end><i id=b></i></div>"
                                       "<div class='flex column' id=column-start><i id=c></i></div>"
                                       "<div class='flex column' id=column-self><i id=d></i></div>"
                                       "<div class='flex column'><i id=e></i></div>"
                                       "<div class=flex id=positioned><i id=relative></i><i id=absolute></i></div>",
                                       &direction_container);
        axes->render(800);
        const auto a        = axes->root()->select_one("#a");
        const auto b        = axes->root()->select_one("#b");
        const auto c        = axes->root()->select_one("#c");
        const auto d        = axes->root()->select_one("#d");
        const auto e        = axes->root()->select_one("#e");
        const auto relative = axes->root()->select_one("#relative");
        const auto absolute = axes->root()->select_one("#absolute");
        ok &= check(a && b && c && d && e && a->get_placement().x == 80_px && b->get_placement().x == 0_px &&
                        c->get_placement().x == 80_px && d->get_placement().x == 0_px && e->get_placement().x == 80_px,
                    "flex logical alignment follows container and item direction independently of axis reversal");
        ok &= check(relative && relative->get_placement().x == 77_px,
                    "over-constrained RTL relative insets honor the right side");
        ok &= check(absolute && absolute->get_placement().x == 73_px,
                    "over-constrained RTL absolute insets honor the right side");

        const auto flex_margins = document::createFromString(
            "<style>body{margin:0}.flex{display:flex;flex-direction:column;direction:rtl;width:100px;height:20px}"
            ".item{width:120px;height:10px}#left{margin-left:auto}#right{margin-right:auto}"
            "#both{margin:auto}#fits{width:20px;margin:auto;align-self:flex-end}#fit-left{width:20px;margin-left:auto}"
            "#fit-right{width:20px;margin-right:auto}#auto-width{width:auto;margin:auto}"
            "#ltr,#reverse{margin:auto}.line{width:20px;height:20px;margin:auto}</style>"
            "<div class=flex><div class=item id=left></div></div>"
            "<div class=flex><div class=item id=right></div></div>"
            "<div class=flex><div class=item id=both></div></div>"
            "<div class=flex><div class=item id=fits></div></div>"
            "<div class=flex><div class=item id=fit-left></div></div>"
            "<div class=flex><div class=item id=fit-right></div></div>"
            "<div class=flex><div class=item id=auto-width><div style='width:20px;height:10px'></div></div></div>"
            "<div class=flex style='direction:ltr'><div class=item id=ltr></div></div>"
            "<div class=flex style='flex-wrap:wrap-reverse'><div class=item id=reverse></div></div>"
            "<div class=flex style='width:200px;flex-wrap:wrap'><div class=line id=line1></div>"
            "<div class=line id=line2></div></div>",
            &direction_container);
        flex_margins->render(800);
        const auto left       = flex_margins->root()->select_one("#left");
        const auto right      = flex_margins->root()->select_one("#right");
        const auto both       = flex_margins->root()->select_one("#both");
        const auto fits       = flex_margins->root()->select_one("#fits");
        const auto fit_left   = flex_margins->root()->select_one("#fit-left");
        const auto fit_right  = flex_margins->root()->select_one("#fit-right");
        const auto auto_width = flex_margins->root()->select_one("#auto-width");
        const auto ltr        = flex_margins->root()->select_one("#ltr");
        const auto reverse    = flex_margins->root()->select_one("#reverse");
        const auto line1      = flex_margins->root()->select_one("#line1");
        const auto line2      = flex_margins->root()->select_one("#line2");
        ok &= check(left && right && both && fits && fit_left && fit_right && auto_width && ltr && reverse && line1 &&
                        line2 && left->get_placement().x == -20_px && right->get_placement().x == -20_px &&
                        both->get_placement().x == -20_px && fits->get_placement().x == 40_px &&
                        fit_left->get_placement().x == 80_px && fit_right->get_placement().x == 0_px &&
                        auto_width->get_placement().x == 40_px && ltr->get_placement().x == 0_px &&
                        reverse->get_placement().x == 0_px && line1->get_placement().x == 140_px &&
                        line2->get_placement().x == 40_px,
                    "RTL column flex cross-axis auto margins handle fitting and overflowing items");
        {
            const auto baseline_doc = document::createFromString(
                "<style>body{margin:0}.flex{display:flex;flex-direction:column;width:100px}"
                ".flex i{display:block;flex:none;height:10px;align-self:baseline}"
                "#rtl{direction:rtl}#rtl #a{width:20px}#rtl #b{width:50px}"
                "#rtl-margin{direction:rtl}#rtl-margin i{width:20px;margin:0 2px 0 4px;"
                "border:1px solid;padding:0 3px}#rtl-margin #m2{width:50px}"
                "#ltr #c{width:20px;margin-left:30px}#ltr #d{width:50px;margin-left:2px}"
                "#narrow{direction:rtl;width:4px}#narrow #e{width:20px}#narrow #f{width:50px}"
                "#ltr-last i{align-self:last baseline}#ltr-last #g{width:20px}#ltr-last #h{width:50px}</style>"
                "<div class=flex id=rtl><i id=a></i><i id=b></i></div>"
                "<div class=flex id=rtl-margin><i id=m1></i><i id=m2></i></div>"
                "<div class=flex id=ltr><i id=c></i><i id=d></i></div>"
                "<div class=flex id=narrow><i id=e></i><i id=f></i></div>"
                "<div class=flex id=ltr-last><i id=g></i><i id=h></i></div>",
                &direction_container);
            baseline_doc->render(800);
            const auto a  = baseline_doc->root()->select_one("#a");
            const auto b  = baseline_doc->root()->select_one("#b");
            const auto m1 = baseline_doc->root()->select_one("#m1");
            const auto m2 = baseline_doc->root()->select_one("#m2");
            const auto c  = baseline_doc->root()->select_one("#c");
            const auto d  = baseline_doc->root()->select_one("#d");
            const auto e  = baseline_doc->root()->select_one("#e");
            const auto f  = baseline_doc->root()->select_one("#f");
            const auto g  = baseline_doc->root()->select_one("#g");
            const auto h  = baseline_doc->root()->select_one("#h");
            ok &= check(a && b && m1 && m2 && c && d && e && f && g && h && a->get_placement().x == 50_px &&
                            b->get_placement().x == 50_px && m1->get_placement().x == 44_px &&
                            m2->get_placement().x == 44_px && c->get_placement().x == 30_px &&
                            d->get_placement().x == 30_px && e->get_placement().x == -46_px &&
                            f->get_placement().x == -46_px && g->get_placement().x == 50_px &&
                            h->get_placement().x == 50_px,
                        "column flex baseline items share the group's left border edge");
        }
    }
    {
        const auto lh_doc =
            document::createFromString("<style>body{margin:0}.row{font-size:16px;line-height:1.5}"
                                       "#margin{height:16px;margin-top:calc(8px + (1lh - 16px) / 2)}"
                                       "#padding{height:0;padding-top:calc(1lh / 2)}</style>"
                                       "<div class='row'><div id='margin'></div><div id='padding'></div></div>",
                                       &container);
        lh_doc->render(800);
        const auto margin  = lh_doc->root()->select_one("#margin");
        const auto padding = lh_doc->root()->select_one("#padding");
        ok &= check(margin && padding && margin->get_placement().y == 12_px && padding->get_placement().y == 40_px,
                    "line-height units should resolve against the element's computed line-height");
        const auto rlh_doc = document::createFromString(
            "<style>body{margin:0}html{font-size:16px}#root-line{height:16px;margin-top:calc(1rlh - 16px)}"
            "</style><div id='root-line'></div>",
            &container);
        rlh_doc->render(800);
        const auto root_line = rlh_doc->root()->select_one("#root-line");
        ok &= check(root_line && root_line->get_placement().y == 0_px,
                    "root line-height units should resolve against the root element's computed line-height");
    }
    {
        const auto shrink_doc = document::createFromString(
            "<style>body{margin:0;font-size:16px}.steps{display:inline-block}"
            ".page{display:inline-flex;height:32px;min-width:32px;padding:8px 6px;margin-right:4px;"
            "line-height:1}</style>"
            "<div class='steps' id='steps'><span class='page'>Previous</span>"
            "<span class='page' id='second'>1</span></div>",
            &container);
        shrink_doc->render(800);
        const auto steps  = shrink_doc->root()->select_one("#steps");
        const auto second = shrink_doc->root()->select_one("#second");
        ok &= check(steps && second && steps->get_placement().width == 128_px &&
                        steps->get_placement().height == 48_px && second->get_placement().x == 86_px,
                    "inline-flex min-width boxes should not shrink their inline-block container below the used width");
    }
    ok &= image_id_tests();
    ok &= list_style_shorthand_tests();
    ok &= element_dispatch_tests();
    ok &= flex_content_basis_tests();
    ok &= flex_aspect_ratio_content_basis_tests();
    ok &= flex_whitespace_tests();
    ok &= flex_replaced_stretch_tests();
    ok &= flex_single_line_cross_size_tests();
    ok &= flex_multiline_column_cross_size_tests();
    ok &= flex_nested_intrinsic_transfer_tests();
    ok &= flex_percentage_outlines_tests();
    ok &= flex_item_blockification_tests();
    ok &= min_max_precedence_tests();
    ok &= canvas_replaced_tests();
    return ok ? 0 : 1;
}
