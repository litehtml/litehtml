#include "litehtml/document.h"
#include "grid_test_container.h"
#include <algorithm>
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

    class selection_container : public grid_test_container
    {
      public:
        std::string                      last_cursor;
        std::vector<litehtml::web_color> text_colors;
        std::vector<litehtml::web_color> fill_colors;
        std::vector<litehtml::position>  fill_boxes;
        std::vector<std::string>         drawn_texts;
        std::vector<int>                 decoration_lines;
        int                              selection_starts  = 0;
        int                              selection_changes = 0;
        int                              selection_ends    = 0;
        litehtml::position::vector       redraws;

        const std::function<void(const litehtml::position&)> redraw = [this](const litehtml::position& box) {
            redraws.push_back(box);
        };

        void set_cursor(const char* cursor) override
        {
            last_cursor = cursor ? cursor : "";
        }

        void draw_text(litehtml::uint_ptr /*hdc*/, const char* text, const litehtml::draw_text_opt& opt) override
        {
            text_colors.push_back(opt.color);
            drawn_texts.emplace_back(text ? text : "");
        }

        void draw_solid_fill(litehtml::uint_ptr /*hdc*/, const litehtml::background_layer& layer,
                             const litehtml::web_color& color, const litehtml::clipping* /*clip*/) override
        {
            fill_colors.push_back(color);
            fill_boxes.push_back(layer.border_box);
        }

        litehtml::uint_ptr create_font(const litehtml::font_description& description, const litehtml::document* doc,
                                       litehtml::font_metrics* metrics) override
        {
            decoration_lines.push_back(description.decoration_line);
            const auto font      = grid_test_container::create_font(description, doc, metrics);
            metrics->draw_spaces = description.decoration_line != litehtml::text_decoration_line_none;
            return font;
        }

        void on_selection_start() override
        {
            ++selection_starts;
        }
        void on_selection_change() override
        {
            ++selection_changes;
        }
        void on_selection_end() override
        {
            ++selection_ends;
        }

        void clear_captures()
        {
            last_cursor.clear();
            text_colors.clear();
            fill_colors.clear();
            fill_boxes.clear();
            drawn_texts.clear();
            decoration_lines.clear();
            redraws.clear();
            selection_starts  = 0;
            selection_changes = 0;
            selection_ends    = 0;
        }

        bool has_text_color(const litehtml::web_color& color) const
        {
            return std::find(text_colors.begin(), text_colors.end(), color) != text_colors.end();
        }
        bool has_fill_color(const litehtml::web_color& color) const
        {
            return std::find(fill_colors.begin(), fill_colors.end(), color) != fill_colors.end();
        }
        bool has_fill_covering(const litehtml::position& target, const litehtml::web_color& color) const
        {
            for(size_t i = 0; i < fill_colors.size() && i < fill_boxes.size(); i++)
            {
                const auto& box = fill_boxes[i];
                if(fill_colors[i] == color && box.x <= target.x && box.right() >= target.right() &&
                   box.does_intersect(&target))
                {
                    return true;
                }
            }
            return false;
        }
        bool drew_text(const std::string& text) const
        {
            return std::find(drawn_texts.begin(), drawn_texts.end(), text) != drawn_texts.end();
        }
        bool has_decoration(int line) const
        {
            return std::find(decoration_lines.begin(), decoration_lines.end(), line) != decoration_lines.end();
        }
    };

    void collect_words(const litehtml::element::ptr& el, std::vector<litehtml::element::ptr>& words)
    {
        if(el->is_text() && !el->is_space() && !el->is_break())
        {
            words.push_back(el);
        }
        for(const auto& child : el->children())
        {
            collect_words(child, words);
        }
    }

    std::vector<litehtml::element::ptr> document_words(const litehtml::document::ptr& doc)
    {
        std::vector<litehtml::element::ptr> words;
        collect_words(doc->root(), words);
        return words;
    }

    void collect_spaces(const litehtml::element::ptr& el, std::vector<litehtml::element::ptr>& spaces)
    {
        if(el->is_space())
        {
            spaces.push_back(el);
        }
        for(const auto& child : el->children())
        {
            collect_spaces(child, spaces);
        }
    }

    std::vector<litehtml::element::ptr> document_spaces(const litehtml::document::ptr& doc)
    {
        std::vector<litehtml::element::ptr> spaces;
        collect_spaces(doc->root(), spaces);
        return spaces;
    }

    void click(const litehtml::document::ptr& doc, selection_container& container, const litehtml::element::ptr& word,
               litehtml::mouse_modifiers modifiers = litehtml::mouse_modifier_none)
    {
        const auto pos = word->get_placement();
        const auto x   = static_cast<int>(pos.x + pos.width / 2);
        const auto y   = static_cast<int>(pos.y + pos.height / 2);
        doc->on_lbutton_down(x, y, x, y, modifiers, container.redraw);
        doc->on_lbutton_up(x, y, x, y, modifiers, container.redraw);
    }

    void drag(const litehtml::document::ptr& doc, selection_container& container, const litehtml::element::ptr& from,
              const litehtml::element::ptr& to)
    {
        const auto from_pos = from->get_placement();
        const auto to_pos   = to->get_placement();
        const auto fx       = static_cast<int>(from_pos.x + from_pos.width / 2);
        const auto fy       = static_cast<int>(from_pos.y + from_pos.height / 2);
        const auto tx       = static_cast<int>(to_pos.x + to_pos.width / 2);
        const auto ty       = static_cast<int>(to_pos.y + to_pos.height / 2);
        doc->on_lbutton_down(fx, fy, fx, fy, litehtml::mouse_modifier_none, container.redraw);
        doc->on_mouse_over(tx, ty, tx, ty, litehtml::mouse_modifier_none, container.redraw);
        doc->on_lbutton_up(tx, ty, tx, ty, litehtml::mouse_modifier_none, container.redraw);
    }

    void draw_document(const litehtml::document::ptr& doc)
    {
        litehtml::position clip(0, 0, doc->width(), doc->height());
        doc->draw(0, 0, 0, &clip);
    }
} // namespace

int main()
{
    using namespace litehtml;
    bool ok = true;

    // Selection gestures: click anchors without selecting, drag selects words, double click selects a word,
    // shift+click extends from the anchor, select_all/clear work and a click outside clears.
    {
        selection_container container;
        const auto          doc =
            document::createFromString("<style>body{margin:0;font-size:16px;line-height:20px} p{margin:0}</style>"
                                       "<p id=one>Hello world</p><p id=two>Second line</p>",
                                       &container);
        doc->render(800);

        const auto words  = document_words(doc);
        ok               &= check(words.size() == 4, "document should contain four words");

        click(doc, container, words[0]);
        ok &= check(doc->get_selection().empty(), "a plain click only sets the anchor");
        ok &= check(container.selection_starts == 1 && container.selection_ends == 1,
                    "a click reports selection start and end");

        container.clear_captures();
        drag(doc, container, words[0], words[1]);
        ok &= check(doc->get_selection() == "Hello world", "dragging selects the whole word range");
        ok &= check(doc->is_selected(words[0].get()) && doc->is_selected(words[1].get()),
                    "selected words report is_selected");
        ok &=
            check(container.selection_starts == 1 && container.selection_changes >= 1 && container.selection_ends == 1,
                  "dragging reports start, change and end");
        ok &= check(!container.redraws.empty(), "selection changes report redraw boxes");

        container.clear_captures();
        click(doc, container, words[0]);
        click(doc, container, words[2], mouse_modifier_shift);
        ok &= check(doc->get_selection() == "Hello world\nSecond",
                    "shift+click extends the selection and block boundaries become newlines");

        container.clear_captures();
        {
            const auto pos = words[1]->get_placement();
            const auto x   = static_cast<int>(pos.x + pos.width / 2);
            const auto y   = static_cast<int>(pos.y + pos.height / 2);
            doc->on_lbutton_down(x, y, x, y, mouse_modifier_none, container.redraw);
            doc->on_lbutton_double_click(x, y, x, y, mouse_modifier_none, container.redraw);
            doc->on_lbutton_up(x, y, x, y, mouse_modifier_none, container.redraw);
        }
        ok &= check(doc->get_selection() == "world", "double click selects the word under the cursor");

        container.clear_captures();
        ok &= check(doc->select_all_text(container.redraw), "select_all_text should change the selection");
        ok &= check(doc->get_selection() == "Hello world\nSecond line", "select_all_text selects every word");
        ok &= check(container.selection_changes == 1, "select all reports one selection change");

        container.clear_captures();
        ok &= check(doc->clear_selection(container.redraw), "clear_selection should clear the selection");
        ok &= check(doc->get_selection().empty(), "the selection is empty after clearing");

        doc->select_all_text(container.redraw);
        const auto empty_pos = document_words(doc).front()->get_placement();
        doc->on_lbutton_down(790, static_cast<int>(empty_pos.bottom()) + 50, 790,
                             static_cast<int>(empty_pos.bottom()) + 50, mouse_modifier_none, container.redraw);
        ok &= check(doc->get_selection().empty(), "clicking outside text clears the selection");
    }

    // Cursor: text over selectable text, default otherwise.
    {
        selection_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px} p{margin:0}</style><p>Hello</p>", &container);
        doc->render(800);

        const auto word = document_words(doc).front();
        const auto pos  = word->get_placement();
        const auto x    = static_cast<int>(pos.x + pos.width / 2);
        const auto y    = static_cast<int>(pos.y + pos.height / 2);
        doc->on_mouse_over(x, y, x, y, mouse_modifier_none, container.redraw);
        ok &= check(container.last_cursor == "text", "the text cursor is used over text");

        doc->on_mouse_over(700, 400, 700, 400, mouse_modifier_none, container.redraw);
        ok &= check(container.last_cursor != "text", "the text cursor is not used outside text");
    }

    // ::selection styling: color, background-color and text-decoration reach the container.
    {
        selection_container container;
        const auto          doc =
            document::createFromString("<style>"
                                       "body{margin:0;font-size:16px;line-height:20px}"
                                       "p{margin:0}"
                                       "::selection{color:red;background-color:green;text-decoration:underline}"
                                       "</style><p>Hello world</p>",
                                       &container);
        doc->render(800);
        doc->select_all_text(container.redraw);
        draw_document(doc);

        ok &= check(container.has_text_color(web_color(255, 0, 0)), "::selection color is used for text");
        ok &= check(container.has_fill_color(web_color(0, 128, 0)), "::selection background-color is painted");
        ok &= check(container.has_decoration(text_decoration_line_underline),
                    "::selection text-decoration is applied to the font");
        const auto spaces  = document_spaces(doc);
        ok                &= check(spaces.size() == 1, "the styled selection should contain one space");
        if(!spaces.empty())
        {
            ok &= check(container.has_fill_covering(spaces.front()->get_placement(), web_color(0, 128, 0)),
                        "the selection background covers the space between words");
        }
    }

    // The built-in stylesheet provides a default highlight when the page has no ::selection rule.
    {
        selection_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px} p{margin:0}</style><p>Hello world</p>", &container);
        doc->render(800);
        doc->select_all_text(container.redraw);
        draw_document(doc);
        ok &= check(container.has_fill_color(web_color(180, 213, 255)), "the default selection highlight is painted");
        const auto spaces  = document_spaces(doc);
        ok                &= check(spaces.size() == 1, "the default selection should contain one space");
        if(!spaces.empty())
        {
            ok &= check(container.has_fill_covering(spaces.front()->get_placement(), web_color(180, 213, 255)),
                        "the default selection highlight covers the space between words");
        }
        ok &= check(!container.drew_text(" "), "selected spaces are not drawn as glyphs when draw_spaces is false");
    }

    // Only color, background-color and text-decoration are accepted; other declarations are ignored.
    {
        grid_test_container plain_container;
        const auto          plain = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px} p{margin:0}</style><p>Hello</p>", &plain_container);
        selection_container container;
        const auto          doc = document::createFromString("<style>"
                                                             "body{margin:0;font-size:16px;line-height:20px}"
                                                             "p{margin:0}"
                                                             "::selection{display:none;margin:50px;color:red}"
                                                             "</style><p>Hello</p>",
                                                             &container);
        plain->render(800);
        doc->render(800);
        ok &= check(plain->height() == doc->height(), "non-selection properties in ::selection do not affect layout");
        ok &= check(doc->select_all_text(container.redraw) && doc->get_selection() == "Hello",
                    "the selection still works with ignored declarations");
    }

    // Scoped rules override the universal rule for their own subtree.
    {
        selection_container container;
        const auto          doc = document::createFromString("<style>"
                                                             "body{margin:0;font-size:16px;line-height:20px}"
                                                             "p{margin:0}"
                                                             "::selection{color:green}"
                                                             "p::selection{color:red}"
                                                             "</style><p>Alpha</p><div>Beta</div>",
                                                             &container);
        doc->render(800);
        doc->select_all_text(container.redraw);
        draw_document(doc);

        ok &= check(container.text_colors.size() >= 2, "both words should be drawn");
        if(container.text_colors.size() >= 2)
        {
            ok &= check(container.text_colors[0] == web_color(255, 0, 0), "p::selection applies to the paragraph");
            ok &= check(container.text_colors[1] == web_color(0, 128, 0), "the universal rule applies to other text");
        }
    }

    // allow_selection(false) disables selection, clears the current one and stops the text cursor;
    // enabling it again restores normal selection.
    {
        selection_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px} p{margin:0}</style><p>Hello world</p>", &container);
        doc->render(800);

        const auto words = document_words(doc);

        ok &= check(doc->select_all_text(container.redraw) && doc->get_selection() == "Hello world",
                    "selection is available by default");

        container.clear_captures();
        doc->allow_selection(false);
        ok &= check(doc->get_selection().empty(), "disabling selection clears the current selection");
        ok &= check(container.selection_changes == 1, "clearing on disable reports a selection change");

        container.clear_captures();
        click(doc, container, words[0]);
        drag(doc, container, words[0], words[1]);
        {
            const auto pos = words[1]->get_placement();
            const auto x   = static_cast<int>(pos.x + pos.width / 2);
            const auto y   = static_cast<int>(pos.y + pos.height / 2);
            doc->on_lbutton_down(x, y, x, y, mouse_modifier_none, container.redraw);
            doc->on_lbutton_double_click(x, y, x, y, mouse_modifier_none, container.redraw);
            doc->on_lbutton_up(x, y, x, y, mouse_modifier_none, container.redraw);
        }
        ok &= check(doc->get_selection().empty(), "no selection can be made while selection is disabled");
        ok &=
            check(container.selection_starts == 0 && container.selection_changes == 0 && container.selection_ends == 0,
                  "no selection events are reported while selection is disabled");
        ok &=
            check(!doc->select_all_text(container.redraw), "select_all_text does nothing while selection is disabled");
        ok &= check(doc->get_selection().empty(), "select_all_text selects nothing while selection is disabled");

        const auto pos = words[0]->get_placement();
        const auto x   = static_cast<int>(pos.x + pos.width / 2);
        const auto y   = static_cast<int>(pos.y + pos.height / 2);
        doc->on_mouse_over(x, y, x, y, mouse_modifier_none, container.redraw);
        ok &= check(container.last_cursor != "text", "the text cursor is not used while selection is disabled");

        doc->allow_selection(true);
        drag(doc, container, words[0], words[1]);
        ok &= check(doc->get_selection() == "Hello world", "selection works again after enabling");
    }

    std::cout << (ok ? "selection tests passed" : "selection tests failed") << '\n';
    return ok ? 0 : 1;
}
