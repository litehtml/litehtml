// Regression tests for the layout of inline boxes in a line: vertical-align with a length or a
// percentage, empty inline boxes, and floats in inline formatting contexts.

#include "grid_test_container.h"
#include "litehtml/document.h"
#include "litehtml/render_item.h"

#include <iostream>
#include <string>
#include <vector>

namespace
{
    struct drawn_text_run
    {
        std::string        text;
        litehtml::position pos;
    };

    struct drawn_border_run
    {
        litehtml::borders  borders;
        litehtml::position pos;
    };

    class recording_text_container : public grid_test_container
    {
      public:
        std::vector<drawn_text_run>   runs;
        std::vector<drawn_border_run> border_runs;

        litehtml::pixel_t text_width(const char* text, litehtml::uint_ptr) override
        {
            int cps = 0;
            for(const auto* p = reinterpret_cast<const unsigned char*>(text); *p != 0; ++p)
            {
                if((*p & 0xC0) != 0x80)
                {
                    ++cps;
                }
            }
            return cps * 8;
        }

        void draw_text(litehtml::uint_ptr, const char* text, const litehtml::draw_text_opt& opt) override
        {
            runs.push_back({text ? std::string(text) : std::string(), opt.pos});
        }

        void draw_borders(litehtml::uint_ptr, const litehtml::borders& borders, const litehtml::position& pos, bool,
                          const litehtml::clipping*) override
        {
            border_runs.push_back({borders, pos});
        }
    };

    bool is_valid_utf8(const std::string& s)
    {
        size_t i = 0;
        while(i < s.size())
        {
            const auto b = static_cast<unsigned char>(s[i]);
            size_t     n = 0;
            if(b < 0x80)
            {
                n = 1;
            } else if((b & 0xE0) == 0xC0)
            {
                n = 2;
            } else if((b & 0xF0) == 0xE0)
            {
                n = 3;
            } else if((b & 0xF8) == 0xF0)
            {
                n = 4;
            } else
            {
                return false;
            }
            if(i + n > s.size())
            {
                return false;
            }
            for(size_t k = 1; k < n; ++k)
            {
                if((static_cast<unsigned char>(s[i + k]) & 0xC0) != 0x80)
                {
                    return false;
                }
            }
            i += n;
        }
        return true;
    }

    bool check(bool condition, const std::string& message)
    {
        if(!condition)
        {
            std::cerr << message << '\n';
        }
        return condition;
    }

    litehtml::pixel_t top_of(litehtml::document& doc, const char* selector)
    {
        const auto el = doc.root()->select_one(selector);
        return el ? el->get_placement().y : litehtml::pixel_t(-1000);
    }
} // namespace

int main()
{
    using namespace litehtml;
    bool ok = true;

    // vertical-align: <length> raises the box by the length (lowers it when negative), from the
    // baseline. Inline elements have no placement of their own: each holds an empty inline-block
    // marker, whose bottom sits on the baseline.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}div{font-size:20px;line-height:40px}"
            "i{display:inline-block;width:4px;height:20px}</style>"
            "<div>x<span><i id=base></i></span><span style='vertical-align:8px'><i id=up></i></span>"
            "<span style='vertical-align:-4px'><i id=down></i></span></div>",
            &container);
        doc->render(800);

        const pixel_t base  = top_of(*doc, "#base");
        ok                 &= check(top_of(*doc, "#up") == base - 8_px, "vertical-align: 8px raises the box by 8px");
        ok                 &= check(top_of(*doc, "#down") == base + 4_px, "vertical-align: -4px lowers the box by 4px");
    }

    // A percentage refers to the element's own line-height (CSS 2.1 10.8.1); em to its own font size.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}div{font-size:20px;line-height:40px}"
            "i{display:inline-block;width:4px;height:20px}</style>"
            "<div>x<span><i id=base></i></span><span style='vertical-align:25%'><i id=pct></i></span>"
            "<sup style='font-size:10px;vertical-align:0.4em'><i id=em></i></sup></div>",
            &container);
        doc->render(800);

        const pixel_t base = top_of(*doc, "#base");
        ok &= check(top_of(*doc, "#pct") == base - 10_px, "vertical-align: 25% raises by a quarter of the line-height");
        // The superscript's baseline is raised by 0.4em of its 10px font
        ok &= check(top_of(*doc, "#em") == base - 4_px,
                    "vertical-align: 0.4em on a sup raises it by 0.4 of its own font size");
    }

    // A raised box makes the line taller, like any box above the line's strut
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}div{font-size:20px;line-height:20px}</style>"
            "<div id=flat>x</div><div id=raised>x<span style='vertical-align:30px'>u</span></div>",
            &container);
        doc->render(800);

        const auto flat    = doc->root()->select_one("#flat")->get_placement();
        const auto raised  = doc->root()->select_one("#raised")->get_placement();
        ok                &= check(raised.height > flat.height, "a raised inline box makes its line taller");
    }

    // overflow-wrap: break-word moves an overlong word to a new line first, then breaks across lines inside width.
    {
        recording_text_container container;
        const auto               doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}"
            "div{width:64px;overflow-wrap:break-word}</style>"
            "<div id=box>hi abcdefghijklmnopqrstuvwxyz</div>",
            &container);
        doc->render(800);
        const position clip{0, 0, 800, 600};
        doc->draw(0, 0, 0, &clip);

        const auto box = doc->root()->select_one("#box")->get_placement();
        // Line 1: "hi" (2 chars), then 26 chars at 8px/char in 64px (8 chars/line) -> 4 lines -> 5 lines total = 100px
        ok &= check(box.height == 100_px, "overflow-wrap: break-word wraps overlong word onto 4 new lines (100px)");
        std::string joined;
        bool        all_fit = true;
        for(const auto& r : container.runs)
        {
            if(r.text != " ")
            {
                joined += r.text;
            }
            if(r.pos.x + r.pos.width > 64_px)
            {
                all_fit = false;
            }
        }
        ok &= check(joined == "hiabcdefghijklmnopqrstuvwxyz", "overflow-wrap: break-word draws all characters intact");
        ok &= check(all_fit, "overflow-wrap: break-word keeps every drawn fragment inside 64px");
        ok &= check(!container.runs.empty() && container.runs[0].text == "hi" && container.runs[0].pos.y < 20_px,
                    "overflow-wrap: break-word keeps leading word on line 1 before moving overlong word to line 2");
        bool first_frag_on_line2 = false;
        for(const auto& r : container.runs)
        {
            if(r.text.rfind("abcdefgh", 0) == 0)
            {
                first_frag_on_line2 = (r.pos.y >= 20_px && r.pos.y < 40_px);
                break;
            }
        }
        ok &= check(first_frag_on_line2, "overflow-wrap: break-word starts broken word on line 2");
    }

    // overflow-wrap: anywhere splits an overlong first word even when the line already holds an
    // inline box fragment with horizontal padding (table cell code backgrounds).
    {
        recording_text_container container;
        const auto               doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}"
            "div{width:64px;overflow-wrap:anywhere}code{padding:0 4px}</style>"
            "<div id=box><code>abcdefghijkl</code></div>",
            &container);
        doc->render(800);
        const position clip{0, 0, 800, 600};
        doc->draw(0, 0, 0, &clip);

        const auto box = doc->root()->select_one("#box")->get_placement();
        ok &= check(box.height == 40_px,
                    "overflow-wrap: anywhere splits the first word beside a padded inline fragment");
        bool all_fit = !container.runs.empty();
        for(const auto& r : container.runs)
        {
            if(r.pos.x < 0_px || r.pos.x + r.pos.width > 64_px)
            {
                all_fit = false;
            }
        }
        ok &= check(all_fit, "wrapped fragments inside a padded inline box stay within the line width");
    }

    // Legacy alias word-wrap: break-word participates in the same cascade as overflow-wrap.
    {
        recording_text_container container;
        const auto               doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}"
            ".a{width:64px;word-wrap:break-word}"
            ".b{width:64px;word-wrap:break-word;overflow-wrap:normal}</style>"
            "<div id=a class=a>abcdefghijklmnop</div>"
            "<div id=b class=b>abcdefghijklmnop</div>",
            &container);
        doc->render(800);

        const auto a = doc->root()->select_one("#a")->get_placement();
        const auto b = doc->root()->select_one("#b")->get_placement();
        ok &= check(a.height == 40_px, "word-wrap: break-word wraps 16 chars (128px) into 2 lines in 64px");
        ok &= check(b.height == 20_px, "overflow-wrap: normal overrides earlier word-wrap: break-word");
    }

    // word-break: break-all breaks inside the word on the current line (filling line 1 after "hi ").
    {
        recording_text_container container;
        const auto               doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}"
            "div{width:64px;word-break:break-all}</style>"
            "<div id=box>hi abcdefghijklmnop</div>",
            &container);
        doc->render(800);
        const position clip{0, 0, 800, 600};
        doc->draw(0, 0, 0, &clip);

        const auto box = doc->root()->select_one("#box")->get_placement();
        // Line 1: "hi " (24px) + "abcde" (40px) = 64px; line 2: "fghijklm" (64px); line 3: "nop" (24px) -> 60px
        ok &= check(box.height == 60_px, "word-break: break-all packs prefix onto line 1 (3 lines = 60px)");
        bool broke_on_line1 = false;
        for(const auto& r : container.runs)
        {
            if(r.text == "abcde" && r.pos.y < 20_px)
            {
                broke_on_line1 = true;
            }
        }
        ok &= check(broke_on_line1, "word-break: break-all draws 'abcde' on line 1");
    }

    // white-space: nowrap and pre suppress overflow-wrap and word-break (CSS Text 3).
    {
        recording_text_container container;
        const auto               doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}"
            ".nw{width:40px;white-space:nowrap;overflow-wrap:break-word;word-break:break-all}"
            ".pr{width:40px;white-space:pre;overflow-wrap:break-word;word-break:break-all}</style>"
            "<div id=nw class=nw>abcdefghijklmnop</div>"
            "<div id=pr class=pr>abcdefghijklmnop</div>",
            &container);
        doc->render(800);

        ok &= check(doc->root()->select_one("#nw")->get_placement().height == 20_px,
                    "white-space: nowrap suppresses overflow-wrap and word-break");
        ok &= check(doc->root()->select_one("#pr")->get_placement().height == 20_px,
                    "white-space: pre suppresses overflow-wrap and word-break");
    }

    // A nowrap inline span suppresses internal breaks but still overflows when it starts a line.
    {
        recording_text_container container;
        const auto               doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:16px;line-height:20px}"
            "div{width:50px}.nw{white-space:nowrap}</style>"
            "<div id=box><span class=nw>aaaa bbbb</span></div>",
            &container);
        doc->render(800);
        const auto box = doc->root()->select_one("#box");
        ok &= check(box && box->get_placement().height == 20_px,
                    "a nested nowrap span must stay on one overflowing line");

        const position clip{0, 0, 800, 600};
        container.runs.clear();
        doc->draw(0, 0, 0, &clip);
        pixel_t first_y = -1_px;
        pixel_t last_y  = -1_px;
        for(const auto& run : container.runs)
        {
            if(run.text == "aaaa")
            {
                first_y = run.pos.y;
            } else if(run.text == "bbbb")
            {
                last_y = run.pos.y;
            }
        }
        ok &= check(first_y >= 0_px && last_y == first_y, "nested nowrap words must share an overflowing line");
    }

    // The outer whitespace between two unbreakable nowrap spans remains a break opportunity.
    {
        recording_text_container container;
        const auto               doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:16px;line-height:20px}"
            "div{width:50px}.nw{white-space:nowrap}</style>"
            "<div id=box><span class=nw>aaaa bbbb</span> <span class=nw>cccc dddd</span></div>",
            &container);
        doc->render(800);
        const auto box = doc->root()->select_one("#box");
        ok &= check(box && box->get_placement().height == 40_px,
                    "nowrap spans separated by whitespace must stack as whole lines");

        const position clip{0, 0, 800, 600};
        container.runs.clear();
        doc->draw(0, 0, 0, &clip);
        pixel_t first_a  = -1_px;
        pixel_t first_b  = -1_px;
        pixel_t second_a = -1_px;
        pixel_t second_b = -1_px;
        for(const auto& run : container.runs)
        {
            if(run.text == "aaaa")
            {
                first_a = run.pos.y;
            } else if(run.text == "bbbb")
            {
                first_b = run.pos.y;
            } else if(run.text == "cccc")
            {
                second_a = run.pos.y;
            } else if(run.text == "dddd")
            {
                second_b = run.pos.y;
            }
        }
        ok &= check(first_a >= 0_px && first_b == first_a && second_a == first_a + 20_px && second_b == second_a,
                    "each nowrap span must stay whole on its own line");
    }

    // Collapsing a nowrap span's trailing space with an adjacent normal space preserves the
    // outer space's wrap opportunity.
    {
        recording_text_container container;
        const auto               doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:16px;line-height:20px}"
            "div{width:64px}.nw{white-space:nowrap}</style>"
            "<div id=box><span class=nw>aaaa </span> <span class=nw>bbbb</span></div>",
            &container);
        doc->render(800);
        const auto box = doc->root()->select_one("#box");
        ok &= check(box && box->get_placement().height == 40_px,
                    "a collapsed normal space must keep its wrap opportunity next to nowrap text");

        const position clip{0, 0, 800, 600};
        container.runs.clear();
        doc->draw(0, 0, 0, &clip);
        pixel_t aaaa_y = -1_px;
        pixel_t bbbb_y = -1_px;
        for(const auto& run : container.runs)
        {
            if(run.text == "aaaa")
            {
                aaaa_y = run.pos.y;
            } else if(run.text == "bbbb")
            {
                bbbb_y = run.pos.y;
            }
        }
        ok &= check(aaaa_y >= 0_px && bbbb_y == aaaa_y + 20_px,
                    "the collapsed outer space must wrap before the next nowrap span");
    }

    // An unbreakable nowrap run after normal text moves as a whole at the preceding break opportunity.
    {
        recording_text_container container;
        const auto               doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:16px;line-height:20px}"
            "div{width:56px}.nw{white-space:nowrap}</style>"
            "<div id=box>aa <span class=nw>bb cc</span></div>",
            &container);
        doc->render(800);
        const auto box = doc->root()->select_one("#box");
        ok &= check(box && box->get_placement().height == 40_px,
                    "a nowrap run after normal text must move to the next line as a unit");

        const position clip{0, 0, 800, 600};
        container.runs.clear();
        doc->draw(0, 0, 0, &clip);
        pixel_t aa_y = -1_px;
        pixel_t bb_y = -1_px;
        pixel_t cc_y = -1_px;
        for(const auto& run : container.runs)
        {
            if(run.text == "aa")
            {
                aa_y = run.pos.y;
            } else if(run.text == "bb")
            {
                bb_y = run.pos.y;
            } else if(run.text == "cc")
            {
                cc_y = run.pos.y;
            }
        }
        ok &= check(aa_y >= 0_px && bb_y == aa_y + 20_px && cc_y == bb_y,
                    "the moved nowrap run must not split across lines");
    }

    // nowrap on an inline descendant also suppresses overflow-wrap/word-break character splits.
    {
        recording_text_container container;
        const auto               doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:16px;line-height:20px}"
            "div{width:40px}.nw{white-space:nowrap;overflow-wrap:break-word;word-break:break-all}</style>"
            "<div id=box><span class=nw>abcdefghij</span></div>",
            &container);
        doc->render(800);
        const auto     box = doc->root()->select_one("#box");
        const position clip{0, 0, 800, 600};
        container.runs.clear();
        doc->draw(0, 0, 0, &clip);
        ok &= check(box && box->get_placement().height == 20_px,
                    "nested nowrap must suppress overflow-wrap and word-break");
        bool full_word_seen = false;
        for(const auto& run : container.runs)
        {
            full_word_seen |= run.text == "abcdefghij";
        }
        ok &= check(full_word_seen, "nested nowrap must keep the overflowing word intact");
    }

    // A nested white-space override to normal still wraps inside a nowrap parent.
    {
        recording_text_container container;
        const auto               doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:16px;line-height:20px}"
            "div{width:50px;white-space:nowrap}.normal{white-space:normal}</style>"
            "<div id=box><span class=normal>aaaa bbbb</span></div>",
            &container);
        doc->render(800);
        const auto box = doc->root()->select_one("#box");
        ok &= check(box && box->get_placement().height == 40_px,
                    "a nested normal override must still wrap inside a nowrap parent");
    }

    // Adjacent atomic inline boxes are glued by a nowrap parent, but remain breakable in normal text.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:16px;line-height:20px}"
            "div{width:40px}.ib{display:inline-block;vertical-align:top;width:32px;height:20px}"
            "#nowrap{white-space:nowrap}</style>"
            "<div id=nowrap><span class=ib></span><span class=ib></span></div>"
            "<div id=normal><span class=ib></span><span class=ib></span></div>",
            &container);
        doc->render(800);
        ok &= check(doc->root()->select_one("#nowrap")->get_placement().height == 20_px,
                    "a nowrap parent must not break between adjacent atomic inline boxes");
        ok &= check(doc->root()->select_one("#normal")->get_placement().height == 40_px,
                    "a normal parent must still wrap adjacent atomic inline boxes");
    }

    // A nested nowrap phrase contributes its full unbreakable width to min-content sizing.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:16px;line-height:20px}"
            "#nowrap{width:min-content}.nw{white-space:nowrap}#normal{width:min-content}</style>"
            "<div id=nowrap><span class=nw>aaaa bbbb</span></div>"
            "<div id=normal>aaaa bbbb</div>",
            &container);
        doc->render(800);
        ok &= check(doc->root()->select_one("#nowrap")->get_placement().width == 72_px,
                    "a nested nowrap phrase must stay one min-content run");
        ok &= check(doc->root()->select_one("#normal")->get_placement().width == 32_px,
                    "normal text must still shrink to its widest word");
    }

    // Multi-byte UTF-8 splitting stays on valid codepoint boundaries, and re-rendering wider restores 1 line.
    {
        recording_text_container container;
        const std::string        utf8_word =
            "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9"; // 10x 'é' (80px)
        const auto doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}div{overflow-wrap:break-word}</style>"
            "<div id=u>" +
                utf8_word + "</div>",
            &container);
        doc->render(32); // 4 codepoints per line -> 3 lines = 60px
        const position clip{0, 0, 800, 600};
        doc->draw(0, 0, 0, &clip);

        ok &= check(doc->root()->select_one("#u")->get_placement().height == 60_px,
                    "UTF-8 10x 'é' wraps to 3 lines in 32px");
        std::string joined;
        bool        all_valid = true;
        for(const auto& r : container.runs)
        {
            if(!is_valid_utf8(r.text))
            {
                all_valid = false;
            }
            joined += r.text;
        }
        ok &= check(all_valid, "every UTF-8 wrapped fragment is valid UTF-8");
        ok &= check(joined == utf8_word, "concatenated UTF-8 fragments equal original word");

        // Reflow wider: must cleanly un-split back to 1 line!
        container.runs.clear();
        doc->render(400);
        doc->draw(0, 0, 0, &clip);
        ok &= check(doc->root()->select_one("#u")->get_placement().height == 20_px,
                    "re-rendering wider restores wrapped word to 1 line");
        ok &= check(container.runs.size() == 1 && container.runs[0].text == utf8_word,
                    "re-rendering wider draws one unbroken text run");
    }

    // Table cell with overflow-wrap: anywhere / word-break: break-all shrinks to constrained table width.
    {
        recording_text_container container;
        const auto               doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}"
            "table{border-collapse:collapse;width:80px}"
            "td{padding:0;overflow-wrap:anywhere}</style>"
            "<table id=t><tr><td id=c>https://example.com/very/long/tracking/url/1234567890</td></tr></table>",
            &container);
        doc->render(800);

        const auto tbl  = doc->root()->select_one("#t")->get_placement();
        const auto cell = doc->root()->select_one("#c")->get_placement();
        ok &= check(tbl.width <= 80_px, "table with overflow-wrap: anywhere stays within 80px width");
        ok &= check(cell.height >= 100_px, "long URL inside 80px table cell wraps into multiple lines");
    }

    // CSS 2.1 10.8.1: a replaced inline element's baseline is its bottom margin edge. Negative
    // vertical margins must not inflate the line box or shift the text after the image.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}div{font-size:20px;line-height:40px}"
            "img{width:40px;height:40px;padding:8px 10px 12px;border:20px solid;"
            "margin:-30px -10px;vertical-align:-14px}</style>"
            "<div id=box>xxxx <img src=x id=img> xxxx<br>yyyy</div>",
            &container);
        doc->render(800);
        const auto box = doc->root()->select_one("#box")->get_placement();
        const auto img = doc->root()->select_one("#img")->get_placement();
        ok &= check(box.height == 84_px, "negative image margin must not inflate the line box");
        ok &= check(img.y == 2_px, "image content box sits at the lowered baseline");
    }

    // CSS 2.1 10.3.2 / 10.6.2: iframe is a replaced element with a 300x150 default object size and
    // no intrinsic ratio; its width/height attributes map to the dimension properties.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0}iframe{display:inline;width:auto;border:0}</style>"
            "<div style='height:192px'><iframe id=half height='50%'></iframe></div>"
            "<div id=auto><iframe id=unresolved height='50%'></iframe></div>"
            "<div><iframe id=default style='height:auto'></iframe></div>",
            &container);
        doc->render(800);

        const auto half       = doc->root()->select_one("#half");
        const auto unresolved = doc->root()->select_one("#unresolved");
        const auto def        = doc->root()->select_one("#default");
        ok &= check(half && unresolved && def, "the iframe replaced boxes should exist");
        if(half && unresolved && def)
        {
            ok &= check(half->get_placement().width == 300_px && half->get_placement().height == 96_px,
                        "a percentage iframe height resolves without coupling an auto width through a ratio");
            ok &= check(unresolved->get_placement().width == 300_px &&
                            unresolved->get_placement().height == 150_px,
                        "an unresolved percentage iframe height falls back to the default object height");
            ok &= check(def->get_placement().width == 300_px && def->get_placement().height == 150_px,
                        "an auto-sized iframe uses the 300x150 default object size");
        }
    }

    // CSS 2.1 12.5.1: an inside marker is the first inline box, so its text starts at the
    // content edge in LTR and ends at the content edge in RTL.
    {
        recording_text_container container;
        const auto               doc = document::createFromString(
            "<style>body{margin:0}ol{margin:0;padding:0}</style>"
            "<ol style='list-style-position:inside'><li>X</li></ol>",
            &container);
        doc->render(800);
        const position clip{0, 0, 800, 600};
        doc->draw(0, 0, 0, &clip);

        bool found = false;
        for(const auto& r : container.runs)
        {
            if(r.text == "1.")
            {
                found = true;
                ok &= check(r.pos.x == 0_px, "inside decimal marker starts at the content edge in LTR");
            }
        }
        ok &= check(found, "inside decimal marker is drawn in LTR");
    }
    {
        recording_text_container container;
        const auto               doc = document::createFromString(
            "<style>body{margin:0}ol{margin:0;padding:0;direction:rtl}</style>"
            "<ol style='list-style-position:inside'><li>X</li></ol>",
            &container);
        doc->render(800);
        const position clip{0, 0, 800, 600};
        doc->draw(0, 0, 0, &clip);

        bool found = false;
        for(const auto& r : container.runs)
        {
            if(r.text == "1.")
            {
                found = true;
                ok &= check(r.pos.x + r.pos.width == 800_px,
                            "inside decimal marker ends at the content edge in RTL");
            }
        }
        ok &= check(found, "inside decimal marker is drawn in RTL");
    }

    // CSS 2.1 9.4.2: an empty inline box with a horizontal margin, border or padding still needs a
    // line box; vertical-only margins, borders and padding do not create one.
    {
        const std::pair<const char*, pixel_t> cases[] = {
            {"", 0_px},
            {"margin-left:10px", 20_px},
            {"margin-right:10px", 20_px},
            {"padding-left:10px", 20_px},
            {"padding-right:10px", 20_px},
            {"border-left:10px solid", 20_px},
            {"border-right:10px solid", 20_px},
            {"margin-top:10px", 0_px},
            {"padding-top:10px", 0_px},
            {"padding-bottom:10px", 0_px},
            {"border-top:10px solid", 0_px},
            {"border-bottom:10px solid", 0_px},
        };
        for(const auto& test_case : cases)
        {
            grid_test_container container;
            const std::string    html =
                "<!doctype html><style>body{margin:0}.box{line-height:20px}"
                ".inl{display:inline;" +
                std::string(test_case.first) +
                "}</style>"
                "<div id=box class=box><div class=inl></div></div>";
            const auto doc = document::createFromString(html, &container);
            doc->render(800);
            const auto box = doc->root()->select_one("#box");
            const std::string label =
                std::string("empty inline box with '") + test_case.first + "' has the wrong block height";
            ok &= check(box && box->get_placement().height == test_case.second, label);
        }
    }

    // The empty inline box above must also emit and paint its left border fragment.
    {
        recording_text_container container;
        const auto                  doc = document::createFromString(
            "<!doctype html><style>body{margin:0}.box{line-height:20px}"
            ".inl{display:inline;border-left:3px solid lime}</style>"
            "<div id=box class=box><div class=inl></div></div>",
            &container);
        doc->render(800);
        const position clip{0, 0, 800, 600};
        doc->draw(0, 0, 0, &clip);

        bool found_border = false;
        for(const auto& run : container.border_runs)
        {
            if(run.borders.left.width == 3_px && run.pos.x == 0_px && run.pos.width == 3_px && run.pos.height > 0_px)
            {
                found_border = true;
            }
        }
        ok &= check(found_border, "an empty inline box with a left border must paint its border fragment");
    }

    // CSS 2.1 9.5.1: a float that does not fit in the current line's remaining width moves below
    // the line, after the line's inline margin has been accounted for.
    {
        auto check_float_pair = [&](const std::string& inl_style, const std::string& second_width,
                                    bool same_line, const std::string& label) {
            grid_test_container container;
            const std::string    html =
                "<!doctype html><style>body{margin:0}.block{width:400px;line-height:20px}"
                ".inl{display:inline;" +
                inl_style +
                "}span{float:left;width:50%;height:20px}</style>"
                "<div class=block><div class=inl><span id=f1></span>"
                "<span id=f2 style='width:" +
                second_width +
                "'></span></div></div>";
            const auto doc = document::createFromString(html, &container);
            doc->render(800);
            const auto f1 = doc->root()->select_one("#f1");
            const auto f2 = doc->root()->select_one("#f2");
            ok &= check(f1 && f2, label + " (floats missing)");
            if(f1 && f2)
            {
                const auto p1 = f1->get_placement();
                const auto p2 = f2->get_placement();
                ok &= check(p1.x == 0_px && p1.y == 0_px && p1.width == 200_px,
                            label + " (first float placement)");
                if(same_line)
                {
                    ok &= check(p2.x == 200_px && p2.y == 0_px, label + " (second float should stay on line 1)");
                } else
                {
                    ok &= check(p2.x == 0_px && p2.y == 20_px, label + " (second float should move to line 2)");
                }
            }
        };

        check_float_pair("margin-left:20px;", "50%", false,
                         "50% float after inline margin must move to the next line");
        check_float_pair("", "50%", true, "two 50% floats without inline margin fit side by side");
        check_float_pair("margin-left:20px;", "40%", true,
                         "narrower second float fits the remaining line width");

        // CSS 2.1 9.5.1: a float's top may not be higher than any earlier float's top, even when
        // it would fit beside a higher float.
        auto check_third_float = [&](const std::string& third_float, pixel_t expected_x, const std::string& label) {
            grid_test_container container;
            const std::string   html = "<!doctype html><style>body{margin:0}#box{width:200px}"
                                       "span{height:20px;float:left}#f1{width:120px}#f2{width:120px}#f3{width:40px;" +
                                       third_float +
                                       "}</style>"
                                       "<div id=box><span id=f1></span><span id=f2></span><span id=f3></span></div>";
            const auto          doc  = document::createFromString(html, &container);
            doc->render(800);
            const auto f2  = doc->root()->select_one("#f2");
            const auto f3  = doc->root()->select_one("#f3");
            ok            &= check(f2 && f3, label + " (floats missing)");
            if(f2 && f3)
            {
                const auto p2  = f2->get_placement();
                const auto p3  = f3->get_placement();
                ok            &= check(p2.x == 0_px && p2.y == 20_px, label + " (second float placement)");
                ok            &= check(p3.x == expected_x && p3.y == 20_px,
                                       label + " (third float must not be above the second float)");
            }
        };
        check_third_float("float:left;", 120_px, "left third float");
        check_third_float("float:right;", 160_px, "right third float");
    }

    // HTML rendering: a fieldset establishes a formatting context, so floated children contribute
    // to its auto height; an inline fieldset is blockified to inline-block.
    {
        grid_test_container container;
        const auto doc = document::createFromString("<!doctype html><style>body{margin:0}"
                                                    "fieldset{margin:0;padding:0;border:0}"
                                                    "fieldset div{float:left;width:100px;height:40px}"
                                                    "#after{height:20px}</style>"
                                                    "<fieldset id=fs><legend style='display:none'>hidden</legend>"
                                                    "<div id=flt></div></fieldset><div id=after></div>"
                                                    "<fieldset id=inline style='display:inline'></fieldset>",
                                                    &container);
        doc->render(800);
        const auto fs      = doc->root()->select_one("#fs");
        const auto flt     = doc->root()->select_one("#flt");
        const auto after   = doc->root()->select_one("#after");
        const auto inl_fs  = doc->root()->select_one("#inline");
        ok                &= check(fs && flt && after && inl_fs, "fieldset float test elements missing");
        if(fs && flt && after && inl_fs)
        {
            const auto p_fs     = fs->get_placement();
            const auto p_after  = after->get_placement();
            ok                 &= check(p_fs.height == 40_px, "fieldset auto height must include its floated children");
            ok                 &= check(p_after.y == p_fs.y + p_fs.height,
                                        "following block must start below the fieldset's floated children");
            ok                 &= check(inl_fs->css().get_display() == display_inline_block,
                                        "fieldset display:inline must blockify to inline-block");
        }
    }

    // CSS 2.1 9.5: a float that follows inline content is placed on the current line box and the
    // inline content before it is reflowed around the float. A mixed inline/block container
    // wraps the inline run in an anonymous block, which must keep the float.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0}#box{width:400px;line-height:20px}"
            "#inl{margin-left:-20px}#flt{float:left;width:50px;height:20px}"
            "#blk{height:10px}#mark{display:inline-block;width:16px;height:10px}</style>"
            "<div id=box><span id=inl><i id=mark></i></span>"
            "<span id=flt></span><div id=blk></div></div>",
            &container);
        doc->render(800);
        const auto flt  = doc->root()->select_one("#flt")->get_placement();
        const auto mark = doc->root()->select_one("#mark")->get_placement();
        const auto blk  = doc->root()->select_one("#blk")->get_placement();
        ok &= check(flt.y == 0_px, "float after inline content must align with the line box top");
        ok &= check(mark.x == 30_px, "inline content before the float must reflow to the right of it");
        ok &= check(blk.y == 20_px, "following block must keep its normal-flow position");
    }

    // CSS Flexbox 1 §3 + CSS 2.1 §9.5: a flex container establishes an independent formatting
    // context, so a preceding float pushes its border box beside the float. With a negative
    // margin the unshifted border box ends at x = 0; when the float leaves no room the box
    // clears below the float with the negative margin retained. The returned best-fit width
    // covers the float and the shifted flex container so re-rendering keeps the same layout.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0}"
            ".float{float:left;width:200px;height:20px}"
            "#flex{display:flex;width:200px;height:40px;margin-left:-200px}"
            "#item{flex:none;width:300px;height:10px}</style>"
            "<div class=float></div><div id=flex><div id=item></div></div>",
            &container);
        const pixel_t best = doc->render(800);
        const auto    flex = doc->root()->select_one("#flex");
        const auto    item = doc->root()->select_one("#item");
        ok &= check(best == 400_px, "flex BFC beside a float best-fit width must cover the float row");
        ok &= check(flex && item, "flex BFC float test elements missing");
        if(flex && item)
        {
            auto fp = flex->get_placement();
            auto ip = item->get_placement();
            ok &= check(fp.x == 200_px && fp.y == 0_px && fp.width == 200_px && fp.height == 40_px,
                        "a flex container beside a float must shift past the float's margin box");
            ok &= check(ip.x == 200_px && ip.y == 0_px && ip.width == 300_px,
                        "a flex:none item keeps its max-content width and overflows the container");
            doc->render(best);
            fp = flex->get_placement();
            ip = item->get_placement();
            ok &= check(fp.x == 200_px && fp.y == 0_px && ip.x == 200_px && ip.y == 0_px,
                        "re-rendering at the returned best-fit width must keep the float row");
            doc->render(399);
            fp = flex->get_placement();
            ip = item->get_placement();
            ok &= check(fp.x == -200_px && fp.y == 20_px && ip.x == -200_px && ip.y == 20_px,
                        "without room beside the float a negative-margin flex container clears below it");
        }
    }

    // The formatting-interop fixture shape (2em item margins and 2px borders) has the same
    // clearance boundary: at 800px the item sits at (234, 2) inside a 200x52 flex box, and at
    // 399px the flex box drops below the float keeping its -200px margin.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>*{margin:0}"
            ".float{width:200px;float:left}"
            "#flex{width:200px;margin-left:-200px;display:flex}"
            "div div{border:2px solid transparent;margin:0 2em 2em;flex:none}</style>"
            "<div class=float>float</div>"
            "<div id=flex><div>xxx xxx xxx xxx xxx xxx xxx xxx xxx xxx xxx</div></div>",
            &container);
        doc->render(800);
        const auto flex  = doc->root()->select_one("#flex");
        const auto child = doc->root()->select_one("#flex div");
        ok &= check(flex && child, "flex formatting-interop fixture elements missing");
        if(flex && child)
        {
            auto fp = flex->get_placement();
            auto cp = child->get_placement();
            ok &= check(fp.x == 200_px && fp.y == 0_px && fp.width == 200_px && fp.height == 52_px,
                        "flex formatting-interop: float-avoiding container geometry");
            ok &= check(cp.x == 234_px && cp.y == 2_px && cp.width == 344_px,
                        "flex formatting-interop: item border and 2em margins at 800px");
            doc->render(399);
            fp = flex->get_placement();
            cp = child->get_placement();
            ok &= check(fp.x == -200_px && fp.y == 16_px && cp.x == -166_px && cp.y == 18_px,
                        "flex formatting-interop: container clears below the float at 399px");
        }
    }

    // CSS Text: inline box boundaries do not create line break opportunities. Adjacent spans with no
    // whitespace stay in one unbreakable run that overflows a narrow block; only the explicit space
    // between the runs allows wrapping.
    {
        recording_text_container container;
        const auto               doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:16px;line-height:20px}div{width:48px}</style>"
            "<div id=box><span>xxxx</span><span>x</span><span>xxxx</span><span>x</span><span>xxxx</span> "
            "<span>xxxx</span><span>x</span><span>xxxx</span><span>x</span><span>xxxx</span></div>",
            &container);
        doc->render(800);
        const auto box = doc->root()->select_one("#box")->get_placement();
        ok &= check(box.height == 40_px,
                    "adjacent inline spans without whitespace must stay together and wrap only at the space");

        const position clip{0, 0, 800, 600};
        doc->draw(0, 0, 0, &clip);
        pixel_t first_y     = 0_px;
        pixel_t second_y    = 0_px;
        bool    have_first  = false;
        bool    have_second = false;
        for(const auto& run : container.runs)
        {
            if(run.text == " ")
            {
                continue;
            }
            if(!have_first)
            {
                first_y    = run.pos.y;
                have_first = true;
            } else if(run.pos.y != first_y)
            {
                second_y    = run.pos.y;
                have_second = true;
                break;
            }
        }
        ok &= check(have_second && second_y == first_y + 20_px, "glued inline spans wrap to exactly two lines");
    }
    {
        recording_text_container container;
        const auto               doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:16px;line-height:20px}div{width:48px}</style>"
            "<div id=box><span>xxxx</span> <span>xxxx</span></div>",
            &container);
        doc->render(800);
        ok &= check(doc->root()->select_one("#box")->get_placement().height == 40_px,
                    "an explicit space between inline spans remains a break opportunity");
    }

    // A soft wrap opportunity before an unbreakable inline run must move the whole run to the next
    // line when later items in the run overflow (the Wikipedia $2.6 million pattern).
    {
        recording_text_container container;
        const auto               doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:16px;line-height:20px}"
            "#scroll{width:100px;overflow:auto}</style>"
            "<div id=scroll>to $<span>2.6</span><span style='white-space:nowrap'>&nbsp;</span>million</div>",
            &container);
        doc->render(800);
        const auto scroll = doc->root()->select_one("#scroll");
        ok &= check(scroll && scroll->get_placement().height == 40_px,
                    "an unbreakable inline run must wrap before the run, not overflow the line");
        ok &= check(scroll && scroll->get_render_item() &&
                        scroll->get_render_item()->get_max_h_scroll() == 0_px,
                    "wrapping the run must not create a horizontal scroll range");

        const position clip{0, 0, 800, 600};
        doc->draw(0, 0, 0, &clip);
        pixel_t first_y    = -1_px;
        pixel_t million_y  = -1_px;
        bool    all_inside = true;
        for(const auto& run : container.runs)
        {
            if(run.text == " " || run.text == "\xC2\xA0")
            {
                continue;
            }
            if(first_y < 0_px)
            {
                first_y = run.pos.y;
            }
            if(run.text == "million")
            {
                million_y = run.pos.y;
            }
            if(run.pos.x + run.pos.width > 100_px)
            {
                all_inside = false;
            }
        }
        ok &= check(million_y == first_y + 20_px, "the unbreakable run must start on the second line");
        ok &= check(all_inside, "wrapped fragments must stay inside the 100px block");
    }

    // The same backtracking applies to a run made only of adjacent inline elements.
    {
        recording_text_container container;
        const auto               doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:16px;line-height:20px}"
            "#scroll{width:72px;overflow:auto}</style>"
            "<div id=scroll>word <span>abc</span><span>def</span></div>",
            &container);
        doc->render(800);
        const auto scroll = doc->root()->select_one("#scroll");
        ok &= check(scroll && scroll->get_placement().height == 40_px,
                    "glued inline spans after text must wrap as a run before overflowing");
        ok &= check(scroll && scroll->get_render_item() &&
                        scroll->get_render_item()->get_max_h_scroll() == 0_px,
                    "the wrapped glued inline spans must not create a horizontal scroll range");

        const position clip{0, 0, 800, 600};
        doc->draw(0, 0, 0, &clip);
        pixel_t first_y    = -1_px;
        pixel_t def_y      = -1_px;
        bool    all_inside = true;
        for(const auto& run : container.runs)
        {
            if(run.text == " ")
            {
                continue;
            }
            if(first_y < 0_px)
            {
                first_y = run.pos.y;
            }
            if(run.text == "def")
            {
                def_y = run.pos.y;
            }
            if(run.pos.x + run.pos.width > 72_px)
            {
                all_inside = false;
            }
        }
        ok &= check(def_y == first_y + 20_px, "the glued inline run must start on the second line");
        ok &= check(all_inside, "wrapped glued spans must stay inside the 72px block");
    }

    // Moving a run that starts inside an open inline box must keep the box's continuation on the new line.
    {
        recording_text_container container;
        const auto               doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:16px;line-height:20px}"
            "#scroll{width:100px;overflow:auto}.outer{background:#eee}</style>"
            "<div id=scroll><span class=outer>to $<span>2.6</span>"
            "<span style='white-space:nowrap'>&nbsp;</span>million</span></div>",
            &container);
        doc->render(800);
        const auto scroll = doc->root()->select_one("#scroll");
        const auto outer  = doc->root()->select_one(".outer");
        ok &= check(scroll && scroll->get_placement().height == 40_px,
                    "a run inside an inline box must wrap without overflowing");
        ok &= check(scroll && scroll->get_render_item() &&
                        scroll->get_render_item()->get_max_h_scroll() == 0_px,
                    "the wrapped inline box run must not create a horizontal scroll range");
        ok &= check(outer && outer->get_render_item(), "the outer inline box must have a render item");
        if(outer && outer->get_render_item())
        {
            size_t boxes = 0;
            outer->get_render_item()->for_inline_boxes([&](const position&, bool, bool) {
                ++boxes;
                return true;
            });
            ok &= check(boxes == 2, "the outer inline box must have one fragment on each line");
        }
    }

    // A run that starts at the beginning of a line has no earlier wrap opportunity and must still
    // overflow instead of splitting between inline elements.
    {
        recording_text_container container;
        const auto               doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:16px;line-height:20px}"
            "#scroll{width:64px;overflow:auto}</style>"
            "<div id=scroll><span>abcdefgh</span><span>ijkl</span></div>",
            &container);
        doc->render(800);
        const auto scroll = doc->root()->select_one("#scroll");
        ok &= check(scroll && scroll->get_placement().height == 20_px,
                    "an unbreakable run starting at the line start must stay on one line");
        ok &= check(scroll && scroll->get_render_item() &&
                        scroll->get_render_item()->get_max_h_scroll() == 32_px,
                    "the over-wide unbreakable run must keep its horizontal overflow");
    }

    // CSS Text: text-indent contributes its absolute length to the first line of shrink-to-fit content.
    // Collapsed whitespace at the beginning of the line (including after a leading float) does not.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0;line-height:20px}"
            "#t{position:absolute;left:0;top:0;text-indent:100px}"
            "#a{float:left;width:50px;height:20px}#b{display:inline-block;width:50px;height:20px}</style>"
            "<div id=t> <div id=a></div> <div id=b></div></div>",
            &container);
        doc->render(800);
        const auto t = doc->root()->select_one("#t");
        const auto b = doc->root()->select_one("#b");
        ok &= check(t && b, "text-indent float test elements missing");
        if(t && b)
        {
            ok &= check(t->get_placement().width == 200_px,
                        "text-indent must add to the shrink-to-fit width beside a float");
            const auto bp = b->get_placement();
            ok &= check(bp.x == 150_px && bp.y == 0_px,
                        "the inline-block must follow the float and text-indent on the first line");
        }
    }

    // Negative text-indent reduces the first-line intrinsic width and is clamped at zero; a percentage
    // indent cannot be resolved during intrinsic sizing and is left out.
    {
        struct indent_case
        {
            const char* indent;
            pixel_t     width;
        };
        const indent_case cases[] = {
            {"100px", 150_px},
            {"-20px", 30_px},
            {"-100px", 0_px},
            {"50%", 50_px},
        };
        for(const auto& test_case : cases)
        {
            grid_test_container container;
            const std::string    html =
                "<!doctype html><style>body{margin:0}#t{position:absolute;left:0;top:0;text-indent:" +
                std::string(test_case.indent) +
                "}#b{display:inline-block;width:50px;height:20px}</style>"
                "<div id=t><span id=b></span></div>";
            const auto doc = document::createFromString(html, &container);
            doc->render(800);
            const auto t = doc->root()->select_one("#t");
            ok &= check(t && t->get_placement().width == test_case.width,
                        std::string("text-indent ") + test_case.indent + " has the wrong intrinsic width");
        }
    }

    // The width returned by document::render() drives render2png's best-fit second pass. It must
    // include absolute first-line text-indent, but not percentage values, and must clamp negative
    // indents at zero. Re-rendering at that width must keep the float's first-line indent.
    {
        struct render_width_case
        {
            const char* indent;
            pixel_t     width;
        };
        const render_width_case cases[] = {
            {"100px", 150_px},
            {"-20px", 30_px},
            {"-100px", 0_px},
            {"50%", 50_px},
        };
        for(const auto& test_case : cases)
        {
            grid_test_container container;
            const std::string    html =
                "<!doctype html><style>body{margin:0}#f{float:left;text-indent:" +
                std::string(test_case.indent) +
                "}#b{display:inline-block;width:50px;height:20px}</style>"
                "<div id=f><span id=b></span></div>";
            const auto doc   = document::createFromString(html, &container);
            const auto width = doc->render(800);
            ok &= check(width == test_case.width,
                        std::string("rendered width for text-indent ") + test_case.indent + " is wrong");
            if(width > 0_px)
            {
                doc->render(width);
                const auto f = doc->root()->select_one("#f");
                const auto b = doc->root()->select_one("#b");
                ok &= check(f && b, "rendered width text-indent test elements missing");
                if(f && b)
                {
                    ok &= check(f->get_placement().width == test_case.width,
                                std::string("re-rendering at the returned width changes text-indent ") +
                                    test_case.indent);
                    if(test_case.width == 150_px)
                    {
                        ok &= check(b->get_placement().x == 100_px,
                                    "the first inline child must keep the positive text-indent after "
                                    "best-fit re-render");
                    }
                }
            }
        }
    }

    // text-indent applies to the first formatted line only; a forced break starts an unindented line.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0;line-height:20px}#t{position:absolute;left:0;top:0;"
            "text-indent:100px}span{display:inline-block;height:20px}#a{width:50px}#b{width:60px}</style>"
            "<div id=t><span id=a></span><br><span id=b></span></div>",
            &container);
        doc->render(800);
        const auto t = doc->root()->select_one("#t");
        const auto a = doc->root()->select_one("#a");
        const auto b = doc->root()->select_one("#b");
        ok &= check(t && a && b, "text-indent line break test elements missing");
        if(t && a && b)
        {
            ok &= check(t->get_placement().width == 150_px,
                        "text-indent applies only to the first line's intrinsic width");
            ok &= check(a->get_placement().x == 100_px && b->get_placement().x == 0_px,
                        "the line break must drop the first-line indent");
        }
    }

    // vertical-align: bottom aligns the margin box bottom with the line box bottom. Negative bottom
    // margins and asymmetric vertical padding must not shift the box relative to the line top.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<style>body{margin:0}div{font-size:0;line-height:0}"
            "#before{width:110px;height:85px;margin:0 20px -80px}"
            "#box{display:inline-block;width:80px;height:80px;padding:10px;margin-left:50px;"
            "margin-bottom:-75px;vertical-align:bottom}"
            "#pad{display:inline-block;width:20px;height:20px;padding:10px 0 0;vertical-align:bottom}</style>"
            "<div id=before></div><div id=line><div id=box></div></div>"
            "<div id=padline><div id=pad></div></div>",
            &container);
        doc->render(800);
        const auto before  = doc->root()->select_one("#before");
        const auto line    = doc->root()->select_one("#line");
        const auto box     = doc->root()->select_one("#box");
        const auto padline = doc->root()->select_one("#padline");
        const auto pad     = doc->root()->select_one("#pad");
        ok &= check(before && line && box && padline && pad,
                    "vertical-align:bottom margin test elements missing");
        if(before && line && box && padline && pad)
        {
            ok &= check(line->get_placement().y == 5_px,
                        "the negative bottom margin starts the line 5px below the previous block");
            ok &= check(box->get_placement().y == line->get_placement().y + 10_px,
                        "vertical-align:bottom keeps a negative-margin inline-block at the line top");
            ok &= check(pad->get_placement().y == padline->get_placement().y + 10_px,
                        "vertical-align:bottom accounts for asymmetric vertical padding");
        }
    }

    // CSS 2.1 16.1: an anonymous block's first line is indented only when the anonymous block is
    // its parent's first child. The first inline run keeps the inherited indent; runs after a
    // block-level sibling must start at the content edge, while explicit descendants still inherit
    // the parent's text-indent for their own first lines.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0}#box{position:absolute;left:0;top:0;width:120px;"
            "line-height:20px;text-indent:60px}span{display:inline-block;height:20px;width:20px;"
            "vertical-align:top}</style>"
            "<div id=box><span id=first></span><div id=block><span id=inblock></span></div>"
            "<span id=middle></span><div id=unindented style='text-indent:0'>"
            "<span id=inunindented></span></div><span id=last></span></div>",
            &container);
        doc->render(800);
        const auto first         = doc->root()->select_one("#first");
        const auto inblock       = doc->root()->select_one("#inblock");
        const auto middle        = doc->root()->select_one("#middle");
        const auto inunindented  = doc->root()->select_one("#inunindented");
        const auto last          = doc->root()->select_one("#last");
        ok                      &= check(first && inblock && middle && inunindented && last,
                                         "anonymous block text-indent test elements missing");
        if(first && inblock && middle && inunindented && last)
        {
            const auto p1 = first->get_placement();
            const auto p2 = inblock->get_placement();
            const auto p3 = middle->get_placement();
            const auto p4 = inunindented->get_placement();
            const auto p5 = last->get_placement();
            ok &= check(p1.x == 60_px && p1.y == 0_px, "text-indent must apply to the first anonymous block");
            ok &= check(p2.x == 60_px && p2.y == 20_px,
                        "an explicit block child must keep inherited text-indent on its first line");
            ok &= check(p3.x == 0_px && p3.y == 40_px, "an anonymous block after a block child must not be indented");
            ok &= check(p4.x == 0_px && p4.y == 60_px, "text-indent: 0 must clear the indent");
            ok &= check(p5.x == 0_px && p5.y == 80_px,
                        "a final anonymous block must not inherit text-indent after a block child");
        }
    }

    // CSS 2.1 9.2.1.1: an inline box broken around an in-flow block keeps only its outer
    // horizontal edges. The first fragment keeps the start edge; the last keeps the end edge.
    {
        recording_text_container container;
        const auto                  doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:20px;line-height:20px}"
            "#inline{display:inline;border:2px solid;padding:0 4px}"
            "#block{display:block;height:20px;width:40px}"
            "i{display:inline-block;width:4px;height:20px}</style>"
            "<div id=host><span id=inline><i id=before></i><div id=block></div>"
            "<i id=after></i></span></div>",
            &container);
        doc->render(800);
        const auto before = doc->root()->select_one("#before");
        const auto after  = doc->root()->select_one("#after");
        const auto block  = doc->root()->select_one("#block");
        ok               &= check(before && after && block, "split inline fragment edge elements missing");
        if(before && after && block)
        {
            ok &= check(before->get_placement().x == 6_px,
                        "the first inline fragment must keep its left border and padding");
            ok &= check(after->get_placement().x == 0_px,
                        "the inline fragment after a block must not reserve a left border or padding");
        }
        const position clip{0, 0, 800, 600};
        doc->draw(0, 0, 0, &clip);
        bool first_open_end   = false;
        bool last_open_start  = false;
        for(const auto& run : container.border_runs)
        {
            const auto& b = run.borders;
            if(b.left.width == 2_px && b.right.width == 0_px && b.top.width == 2_px && b.bottom.width == 2_px)
            {
                first_open_end = true;
            }
            if(b.left.width == 0_px && b.right.width == 2_px && b.top.width == 2_px && b.bottom.width == 2_px)
            {
                last_open_start = true;
            }
        }
        ok &= check(container.border_runs.size() == 2, "a two-fragment inline border must paint two border boxes");
        ok &= check(first_open_end, "the first split inline fragment must omit its right border");
        ok &= check(last_open_start, "the last split inline fragment must omit its left border");
    }

    // Repeated split-inline boundaries leave no horizontal edges on the middle fragment, while
    // box-decoration-break: clone repeats both edges and their offsets on every fragment.
    {
        recording_text_container container;
        const auto                  doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:20px;line-height:20px}"
            "#inline{display:inline;border:2px solid}"
            ".block{display:block;height:20px}"
            "i{display:inline-block;width:4px;height:20px}</style>"
            "<div id=host><span id=inline><i id=first></i><div class=block></div>"
            "<i id=middle></i><div class=block></div><i id=last></i></span></div>",
            &container);
        doc->render(800);
        const auto first  = doc->root()->select_one("#first");
        const auto middle = doc->root()->select_one("#middle");
        const auto last   = doc->root()->select_one("#last");
        ok               &= check(first && middle && last, "middle split inline fragment elements missing");
        if(first && middle && last)
        {
            ok &= check(first->get_placement().x == 2_px && middle->get_placement().x == 0_px &&
                            last->get_placement().x == 0_px,
                        "only the first split inline fragment reserves a left border");
        }
        const position clip{0, 0, 800, 600};
        doc->draw(0, 0, 0, &clip);
        bool first_left     = false;
        bool middle_neither = false;
        bool last_right     = false;
        for(const auto& run : container.border_runs)
        {
            const auto& b = run.borders;
            if(b.left.width == 2_px && b.right.width == 0_px)
            {
                first_left = true;
            }
            if(b.left.width == 0_px && b.right.width == 0_px && b.top.width == 2_px && b.bottom.width == 2_px)
            {
                middle_neither = true;
            }
            if(b.left.width == 0_px && b.right.width == 2_px)
            {
                last_right = true;
            }
        }
        ok &= check(first_left && middle_neither && last_right,
                    "a middle split inline fragment must have no horizontal borders");
    }

    {
        recording_text_container container;
        const auto                  doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:20px;line-height:20px}"
            "#inline{display:inline;border:2px solid;padding:0 4px;box-decoration-break:clone}"
            "#block{display:block;height:20px;width:40px}"
            "i{display:inline-block;width:4px;height:20px}</style>"
            "<div id=host><span id=inline><i id=before></i><div id=block></div>"
            "<i id=after></i></span></div>",
            &container);
        doc->render(800);
        const auto before = doc->root()->select_one("#before");
        const auto after  = doc->root()->select_one("#after");
        ok               &= check(before && after, "cloned split inline fragment elements missing");
        if(before && after)
        {
            ok &= check(before->get_placement().x == 6_px && after->get_placement().x == 6_px,
                        "box-decoration-break: clone must repeat the left border and padding");
        }
        const position clip{0, 0, 800, 600};
        doc->draw(0, 0, 0, &clip);
        int closed_edges = 0;
        for(const auto& run : container.border_runs)
        {
            const auto& b = run.borders;
            if(b.left.width == 2_px && b.right.width == 2_px && b.top.width == 2_px && b.bottom.width == 2_px)
            {
                ++closed_edges;
            }
        }
        ok &= check(closed_edges == 2, "box-decoration-break: clone must paint both edges on each inline fragment");
    }

    // CSS 2.1 9.2.1.1: relative positioning on an inline box also translates block-level boxes
    // contained in it, without moving following flow content.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:20px;line-height:20px}"
            "#inline{display:inline;position:relative;left:12px;top:16px}"
            "#block{display:block;height:20px;margin:0}"
            "i{display:inline-block;width:4px;height:20px}#follow{height:10px}</style>"
            "<div id=host><span id=inline><i id=before></i><div id=block></div>"
            "<i id=after></i></span></div><div id=follow></div>",
            &container);
        doc->render(800);
        const auto block  = doc->root()->select_one("#block");
        const auto follow = doc->root()->select_one("#follow");
        ok               &= check(block && follow, "inline-relative block elements missing");
        if(block && follow)
        {
            const auto block_pos = block->get_placement();
            ok                  &= check(block_pos.x == 12_px && block_pos.y == 36_px,
                                         "relative positioning on an inline box must translate its contained block");
            ok &= check(follow->get_placement().y == 60_px,
                        "inline relative translation must not move following flow content");
        }
        doc->render(800);
        const auto block_again = doc->root()->select_one("#block");
        ok                    &= check(block_again && block_again->get_placement().x == 12_px &&
                                           block_again->get_placement().y == 36_px,
                                       "re-layout must not double-apply the inline relative translation");
    }

    // The contained block's own relative offset composes with the split inline ancestor's offset.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:20px;line-height:20px}"
            "#inline{display:inline;position:relative;left:12px;top:16px}"
            "#block{display:block;height:20px;margin:0;position:relative;right:4px;bottom:5px}"
            "i{display:inline-block;width:4px;height:20px}</style>"
            "<div id=host><span id=inline><i></i><div id=block></div><i></i></span></div>",
            &container);
        doc->render(800);
        const auto block = doc->root()->select_one("#block");
        ok              &= check(block && block->get_placement().x == 8_px && block->get_placement().y == 31_px,
                                 "a block's own relative offset must compose with its inline ancestor's translation");
    }

    // Nested split inline ancestors compose their translations for the contained block.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:20px;line-height:20px}"
            "#outer{display:inline;position:relative;left:3px;top:4px}"
            "#inner{display:inline;position:relative;left:7px;top:8px}"
            "#block{display:block;height:20px;margin:0}"
            "i{display:inline-block;width:4px;height:20px}</style>"
            "<div id=host><span id=outer><span id=inner><i></i><div id=block></div>"
            "<i></i></span></span></div>",
            &container);
        doc->render(800);
        const auto block = doc->root()->select_one("#block");
        ok              &= check(block && block->get_placement().x == 10_px && block->get_placement().y == 32_px,
                                 "nested split inline ancestors must compose their contained-block translation");
    }

    // CSS 2.1 10.1: a positioned inline element is the containing block for absolute descendants,
    // using the padding edges of its generated inline boxes. Out-of-flow children must not split
    // the inline box and lose that containing block.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:20px;line-height:20px}"
            "#rel{position:relative;padding:10px;border:5px solid}"
            ".abs{position:absolute;width:10px;height:10px}#tl{left:0;top:0}#br{right:0;bottom:0}"
            "</style><div id=host><span id=rel>x<span id=tl class=abs></span>"
            "<span id=br class=abs></span></span></div>",
            &container);
        doc->render(800);
        const auto rel  = doc->root()->select_one("#rel");
        const auto tl   = doc->root()->select_one("#tl");
        const auto br   = doc->root()->select_one("#br");
        ok             &= check(rel && tl && br, "single-line inline containing-block elements missing");
        if(rel && tl && br)
        {
            const auto ri = rel->get_render_item();
            position   first_box;
            position   last_box;
            int        box_count = 0;
            const bool exposed   = ri && ri->for_inline_boxes([&](const position& box, bool first, bool last) {
                if(first)
                {
                    first_box = box;
                }
                if(last)
                {
                    last_box = box;
                }
                ++box_count;
                return true;
            });
            ok                &= check(exposed && box_count == 1, "the positioned inline should expose one inline box");
            const auto tl_pos  = tl->get_placement();
            const auto br_pos  = br->get_placement();
            ok                &= check(tl_pos.x == first_box.x + 5_px && tl_pos.y == first_box.y + 5_px,
                                       "top-left absolute child must start at the first inline padding edge");
            ok                &= check(br_pos.x + 10_px == last_box.x + last_box.width - 5_px &&
                                           br_pos.y + 10_px == last_box.y + last_box.height - 5_px,
                                       "bottom-right absolute child must end at the last inline padding edge");
        }
    }

    // A wrapped positioned inline containing block uses the first fragment's top/left padding
    // edge and the last fragment's bottom/right padding edge.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:20px;line-height:20px}"
            "#host{width:96px}#rel{position:relative;padding:6px 10px;border:3px solid}"
            ".abs{position:absolute;width:8px;height:8px}#tl{left:0;top:0}#br{right:0;bottom:0}"
            "</style><div id=host><span id=rel>aaaa bbbb cccc dddd eeee"
            "<span id=tl class=abs></span><span id=br class=abs></span></span></div>",
            &container);
        doc->render(800);
        const auto rel  = doc->root()->select_one("#rel");
        const auto tl   = doc->root()->select_one("#tl");
        const auto br   = doc->root()->select_one("#br");
        ok             &= check(rel && tl && br, "wrapped inline containing-block elements missing");
        if(rel && tl && br)
        {
            const auto            ri = rel->get_render_item();
            std::vector<position> boxes;
            if(ri)
            {
                ri->for_inline_boxes([&](const position& box, bool, bool) {
                    boxes.push_back(box);
                    return true;
                });
            }
            ok &= check(boxes.size() > 1, "the positioned inline should have multiple line fragments");
            if(boxes.size() > 1)
            {
                const auto& first_box = boxes.front();
                const auto& last_box  = boxes.back();
                const auto  tl_pos    = tl->get_placement();
                const auto  br_pos    = br->get_placement();
                ok &= check(tl_pos.x == first_box.x + 3_px && tl_pos.y == first_box.y + 3_px,
                            "wrapped inline containing block must start at the first fragment padding edge");
                ok &= check(br_pos.x + 8_px == last_box.x + last_box.width - 3_px &&
                                br_pos.y + 8_px == last_box.y + last_box.height - 3_px,
                            "wrapped inline containing block must end at the last fragment padding edge");
            }
        }
    }

    // text-overflow: ellipsis paints the widest UTF-8-safe prefix plus U+2026 only for clipped
    // overflow; clip/overflow:visible preserve the full text.
    {
        recording_text_container container;
        const std::string        full     = "abcdefghijkl";
        const std::string        ellipsis = "\xE2\x80\xA6";
        const std::string        utf8_word =
            "\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82\xD0\xBC\xD0\xB8\xD1\x80"; // Приветмир (9 cps)
        const std::string expected_utf8_prefix = "\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5" + ellipsis;
        const auto doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}"
            ".b{white-space:nowrap;overflow:hidden}"
            "#ellipsis{width:64px;text-overflow:ellipsis}"
            "#clip{width:64px;text-overflow:clip}"
            "#visible{width:64px;overflow:visible;text-overflow:ellipsis}"
            "#utf8{width:48px;text-overflow:ellipsis}"
            "#start{width:64px;text-align:center;text-overflow:ellipsis}</style>"
            "<div id=ellipsis class=b>" +
                full + "</div><div id=clip class=b>" + full +
                "</div><div id=visible class=b>" + full + "</div><div id=utf8 class=b>" + utf8_word +
                "</div><div id=start class=b>" + full + "</div>",
            &container);
        doc->render(800);
        const position clip{0, 0, 800, 600};
        container.runs.clear();
        doc->draw(0, 0, 0, &clip);

        auto run_at = [&](pixel_t y) -> const drawn_text_run* {
            for(const auto& run : container.runs)
            {
                if(run.pos.y >= y && run.pos.y < y + 20_px)
                {
                    return &run;
                }
            }
            return nullptr;
        };
        const auto* ellipsis_run = run_at(0_px);
        const auto* clip_run     = run_at(20_px);
        const auto* visible_run  = run_at(40_px);
        const auto* utf8_run     = run_at(60_px);
        const auto* start_run    = run_at(80_px);
        const std::string expected_prefix = full.substr(0, 7) + ellipsis; // 7 cps * 8px + ellipsis 8px = 64px
        ok &= check(ellipsis_run && ellipsis_run->text == expected_prefix,
                    "text-overflow: ellipsis draws the prefix plus U+2026");
        ok &= check(ellipsis_run && ellipsis_run->pos.x == 0_px,
                    "text-overflow: ellipsis keeps the clipped prefix at the inline-start edge");
        ok &= check(clip_run && clip_run->text == full, "text-overflow: clip draws the full text");
        ok &= check(visible_run && visible_run->text == full, "overflow: visible ignores text-overflow: ellipsis");
        ok &= check(utf8_run && utf8_run->text == expected_utf8_prefix && is_valid_utf8(utf8_run->text),
                    "text-overflow: ellipsis truncates multibyte UTF-8 on a codepoint boundary");
        ok &= check(start_run && start_run->text == expected_prefix && start_run->pos.x == 0_px,
                    "overflowing text with text-align: center remains anchored at the inline-start edge");
    }

    // Inline boxes around clipped text keep painting, while overflow caused by an inline-block
    // hides the atomic inline and places the ellipsis after the preceding text.
    {
        recording_text_container container;
        const std::string        ellipsis = "\xE2\x80\xA6";
        const auto doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}"
            "div{width:64px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}"
            ".ib{display:inline-block;width:80px;height:20px}</style>"
            "<div id=cut>abc<span id=wrap>defghijklmnop</span></div>"
            "<div id=ib>abcd<span id=block class=ib>Z</span>tail</div>",
            &container);
        doc->render(800);
        const position clip{0, 0, 800, 600};
        container.runs.clear();
        doc->draw(0, 0, 0, &clip);

        bool abc_seen = false;
        bool cut_seen = false;
        bool ib_seen  = false;
        bool tail_seen = false;
        bool block_text_seen = false;
        for(const auto& run : container.runs)
        {
            if(run.pos.y < 20_px)
            {
                abc_seen |= run.text == "abc";
                cut_seen |= run.text == "defg" + ellipsis;
            } else
            {
                ib_seen    |= run.text == "abcd" + ellipsis;
                tail_seen  |= run.text == "tail";
                block_text_seen |= run.text == "Z";
            }
        }
        ok &= check(abc_seen && cut_seen, "text-overflow ellipsis clips text inside a nested inline span");
        ok &= check(ib_seen && !tail_seen && !block_text_seen,
                    "an overflowing inline-block is hidden and ellipsis follows the preceding text");
        const auto wrap  = doc->root()->select_one("#wrap");
        const auto block = doc->root()->select_one("#block");
        ok &= check(wrap && wrap->get_render_item() && !wrap->get_render_item()->skip(),
                    "an inline span containing clipped text is not skipped");
        ok &= check(block && block->get_render_item() && block->get_render_item()->skip(),
                    "an overflowing atomic inline-block is skipped");
    }

    // An out-of-flow box with auto offsets uses its static position. An inline-level box starts
    // at the current inline position on the line top (the line box height is not final until the
    // line is finished); a block-level box starts on the next line.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:16px;line-height:40px}"
            "#host{position:relative;width:200px}.ib{display:inline-block;width:10px;height:10px}"
            ".abs{position:absolute;width:8px;height:8px}</style>"
            "<div id=host><span class=ib></span><span id=inline class=abs></span>"
            "<span id=block class=abs style='display:block'></span></div>",
            &container);
        doc->render(800);
        const auto inline_abs  = doc->root()->select_one("#inline");
        const auto block_abs   = doc->root()->select_one("#block");
        ok                    &= check(inline_abs && block_abs, "out-of-flow static position elements missing");
        if(inline_abs && block_abs)
        {
            const auto ip = inline_abs->get_placement();
            const auto bp = block_abs->get_placement();
            ok &= check(ip.x == 10_px && ip.y == 0_px,
                        "inline out-of-flow static position uses the current inline position on the line top");
            ok &= check(bp.x == 0_px && bp.y == 40_px, "block out-of-flow static position starts on the next line");
        }
    }

    // The inline-level static position follows the line's text-align offset.
    {
        grid_test_container container;
        const auto          doc =
            document::createFromString("<!doctype html><style>body{margin:0;font-size:16px;line-height:20px}"
                                       "#host{position:relative;width:100px;text-align:center}"
                                       ".ib{display:inline-block;width:20px;height:10px}"
                                       ".abs{position:absolute;width:10px;height:10px}</style>"
                                       "<div id=host><span class=ib></span><span id=abs class=abs></span></div>",
                                       &container);
        doc->render(800);
        const auto abs  = doc->root()->select_one("#abs");
        ok             &= check(abs != nullptr, "text-align out-of-flow static position element missing");
        if(abs)
        {
            const auto p  = abs->get_placement();
            ok           &= check(p.x == 60_px && p.y == 0_px,
                                  "inline out-of-flow static position follows the line's text-align offset");
        }
    }

    // A forced break moves the static position of the following out-of-flow box to the next line.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:16px;line-height:20px}"
            "#host{position:relative;width:100px}.abs{position:absolute;width:10px;height:10px}</style>"
            "<div id=host>abc<br><span id=abs class=abs></span></div>",
            &container);
        doc->render(800);
        const auto abs  = doc->root()->select_one("#abs");
        ok             &= check(abs != nullptr, "break out-of-flow static position element missing");
        if(abs)
        {
            const auto p = abs->get_placement();
            ok &=
                check(p.x == 0_px && p.y == 20_px, "out-of-flow static position after a break starts on the next line");
        }
    }

    // In RTL the inline-level static position is measured from the right edge of the line.
    {
        grid_test_container container;
        const auto          doc =
            document::createFromString("<!doctype html><style>body{margin:0;font-size:16px;line-height:20px}"
                                       "#host{position:relative;width:100px;direction:rtl}"
                                       ".abs{position:absolute;width:10px;height:10px}</style>"
                                       "<div id=host>abc<span id=abs class=abs></span></div>",
                                       &container);
        doc->render(800);
        const auto abs  = doc->root()->select_one("#abs");
        ok             &= check(abs != nullptr, "RTL out-of-flow static position element missing");
        if(abs)
        {
            const auto p  = abs->get_placement();
            ok           &= check(p.x == 66_px && p.y == 0_px,
                                  "RTL inline out-of-flow static position is measured from the line's right edge");
        }
    }

    // An out-of-flow box in an RTL container with no in-flow lines starts at the content right edge.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0}"
            "#host{position:relative;width:100px;direction:rtl}"
            ".abs{position:absolute;width:10px;height:10px}</style>"
            "<div id=host>  <div id=abs class=abs></div>  </div>",
            &container);
        doc->render(800);
        const auto abs  = doc->root()->select_one("#abs");
        ok             &= check(abs != nullptr, "RTL whitespace-only out-of-flow static position element missing");
        if(abs)
        {
            const auto p  = abs->get_placement();
            ok           &= check(p.x == 90_px && p.y == 0_px,
                                  "RTL out-of-flow static position in a whitespace-only inline context uses the content "
                                  "right edge");
        }
    }

    // Hyphenated words can wrap after the hyphen without dropping it, and their min-content
    // width is the widest hyphen-delimited piece rather than the whole word. Numeric ranges,
    // non-breaking hyphens, and nowrap/pre remain unbroken.
    {
        recording_text_container container;
        const auto               doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:16px;line-height:20px}"
            "#wrap{width:100px}#min{width:min-content}#num{width:40px}#nbsp{width:100px}"
            "#cjk{width:8px}"
            ".nowrap{width:100px;white-space:nowrap}.pre{width:100px;white-space:pre}</style>"
            "<div id=wrap>Mountbatten-Windsor</div>"
            "<div id=min>Mountbatten-Windsor</div>"
            "<div id=num>123-456</div>"
            "<div id=nbsp>Mountbatten&#x2011;Windsor</div>"
            "<div id=nowrap class=nowrap>Mountbatten-Windsor</div>"
            "<div id=pre class=pre>Mountbatten-Windsor</div>"
            "<div id=cjk>\xE4\xB8\xAD\xE6\x96\x87</div>",
            &container);
        doc->render(800);

        const auto wrap   = doc->root()->select_one("#wrap");
        const auto min    = doc->root()->select_one("#min");
        const auto num    = doc->root()->select_one("#num");
        const auto nbsp   = doc->root()->select_one("#nbsp");
        const auto nowrap = doc->root()->select_one("#nowrap");
        const auto pre    = doc->root()->select_one("#pre");
        const auto cjk    = doc->root()->select_one("#cjk");
        ok               &= check(wrap && min && num && nbsp && nowrap && pre && cjk,
                                  "the hyphenated wrap test blocks should exist");
        if(wrap && min && num && nbsp && nowrap && pre && cjk)
        {
            ok &= check(wrap->get_placement().height == 40_px,
                        "a hyphenated word wraps after the hyphen in a narrow block");
            ok &= check(min->get_placement().width == 96_px,
                        "min-content width uses the hyphen-delimited piece, not the whole word");
            ok &= check(num->get_placement().height == 20_px,
                        "a numeric hyphen range must not create a break opportunity");
            ok &= check(nbsp->get_placement().height == 20_px,
                        "a non-breaking hyphen must not create a break opportunity");
            ok &= check(nowrap->get_placement().height == 20_px,
                        "white-space: nowrap must suppress the hyphen break");
            ok &= check(pre->get_placement().height == 20_px,
                        "white-space: pre must suppress the hyphen break");
            ok &= check(cjk->get_placement().height == 40_px,
                        "CJK characters remain breakable between split_text pieces");
        }

        const position clip{0, 0, 800, 600};
        doc->draw(0, 0, 0, &clip);
        std::string joined;
        pixel_t     first_y    = -1_px;
        pixel_t     second_y   = -1_px;
        for(const auto& run : container.runs)
        {
            if(run.pos.y >= 40_px)
            {
                continue;
            }
            joined += run.text;
            if(run.text == "Mountbatten-" && first_y < 0_px)
            {
                first_y = run.pos.y;
            }
            if(run.text == "Windsor" && second_y < 0_px)
            {
                second_y = run.pos.y;
            }
        }
        ok &= check(first_y >= 0_px && second_y == first_y + 20_px && joined == "Mountbatten-Windsor",
                    "the hyphenated piece keeps its hyphen and the text stays intact across lines");
    }

    // Generated quote content is one contiguous word even though each quote fragment is a
    // separate sibling el_text. A table-caption's shrink-to-fit width and a narrow block must
    // both keep "PASS" on one line rather than wrapping the generated fragments.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:16px;line-height:20px}"
            ".quoted{quotes:\"P\" \"S\" \"A\" \"S\"}"
            ".quoted::before{content:open-quote open-quote close-quote close-quote}"
            "#table{display:inline-table}#test{display:table-caption}"
            "#row{display:table-row}#cell{display:table-cell}"
            "#narrow{width:16px}</style>"
            "<div id=table><div id=test class=quoted></div>"
            "<div id=row><div id=cell></div></div></div>"
            "<div id=narrow class=quoted></div>",
            &container);
        doc->render(800);
        const auto table  = doc->root()->select_one("#table");
        const auto test   = doc->root()->select_one("#test");
        const auto narrow = doc->root()->select_one("#narrow");
        ok                &= check(table && test && narrow, "the generated quote test blocks should exist");
        if(table && test && narrow)
        {
            ok &= check(test->get_placement().height == 20_px && table->get_placement().width == 32_px,
                        "generated quote fragments must contribute their full width to min-content sizing");
            ok &= check(narrow->get_placement().height == 20_px,
                        "a narrow block must not wrap between generated quote fragments");
        }
    }

    // Adjacent rows at a large document offset: a float's bottom only touches the next float's
    // top mathematically. At y > 1024px a float's ULP exceeds the absolute comparison epsilon,
    // so a small arithmetic round-off must not be treated as a vertical overlap that shifts the
    // next row sideways.
    {
        auto check_adjacent_float_rows = [&](const char* float_side, pixel_t expected_x, const std::string& label) {
            grid_test_container container;
            std::string         rows;
            for(int i = 0; i < 10; ++i)
            {
                rows += "<dt>2026-01-01</dt><dd><a href='#'>News item requires manual intervention</a></dd>";
            }
            const std::string html =
                "<!doctype html><style>body{margin:0;font-size:16px}"
                "*{margin:0;padding:0;line-height:1.4}"
                "#spacer{height:900px}"
                "dl{clear:both;font-size:0.812em}"
                "dl dt,dl dd{margin-bottom:4px;padding:8px 0 4px;font-weight:bold;border-top:1px solid #bbb}"
                "dl dt{float:" +
                std::string(float_side) +
                ";width:64px;padding-right:15px}</style>"
                "<div id=spacer></div><dl>" +
                rows + "</dl>";
            const auto doc = document::createFromString(html, &container);
            doc->render(800);
            const auto    dts        = doc->root()->select_all("dt");
            const pixel_t row_pitch  = 35.1888_px;
            ok                      &= check(dts.size() == 10, label + " (rows missing)");
            for(size_t i = 0; i < dts.size(); ++i)
            {
                const auto p = dts[i]->get_placement();
                ok &= check(p.x == expected_x, label + " (row " + std::to_string(i + 1) + " shifted horizontally)");
                ok &= check(p.y == 900_px + 9_px + row_pitch * static_cast<int>(i),
                            label + " (row " + std::to_string(i + 1) + " has the wrong vertical position)");
            }
        };
        check_adjacent_float_rows("left", 0_px, "left floats at a large document offset");
        check_adjacent_float_rows("right", 721_px, "right floats at a large document offset");
    }

    // CSS 2.1 9.5.2: clearance is based on the hypothetical border position after margin
    // collapsing. A cleared block whose hypothetical position is already below the float must
    // not be moved, and the block's top margin is not counted twice.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0}#parent{width:100px;min-height:120px}"
            "#a{height:20px;margin-bottom:20px}#f{float:left;width:100px;height:20px}"
            "#c{height:20px;margin-top:80px;clear:left}</style>"
            "<div id=parent><div id=a></div><div id=f></div><div id=c></div></div>",
            &container);
        doc->render(800);
        const auto a = doc->root()->select_one("#a");
        const auto f = doc->root()->select_one("#f");
        const auto c = doc->root()->select_one("#c");
        ok &= check(a && f && c, "the clearance-past-float test elements are missing");
        if(a && f && c)
        {
            ok &= check(a->get_placement().y == 0_px && f->get_placement().y == 40_px,
                        "the float starts below the preceding block's margin");
            ok &= check(c->get_placement().y == 100_px,
                        "a cleared block already past the float keeps its collapsed margin position");
        }
    }

    // CSS 2.1 9.5.2: equality with the float bottom still introduces clearance. The resulting
    // clearance is negative (50px float height - 75px top margin), so the top margin does not
    // collapse with the preceding sibling and is not counted twice.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0}"
            "#first{height:25px;margin-bottom:25px}#flt{float:left;width:20px;height:50px}"
            "#last{height:100px;margin-top:75px;clear:left}</style>"
            "<div id=first></div><div id=flt></div><div id=last></div>",
            &container);
        doc->render(800);
        const auto first = doc->root()->select_one("#first");
        const auto flt   = doc->root()->select_one("#flt");
        const auto last  = doc->root()->select_one("#last");
        ok &= check(first && flt && last, "the negative-clearance test elements are missing");
        if(first && flt && last)
        {
            ok &= check(flt->get_placement().y == 50_px,
                        "the float follows the first paragraph's bottom margin");
            ok &= check(last->get_placement().y == 100_px,
                        "a negative clearance places the cleared border at the float bottom");
        }
    }

    // CSS 2.1 8.3.1 + 9.5.2: an empty cleared block whose margins collapse through contributes a
    // single collapsed margin to the following sibling, and is positioned as if it had a
    // non-zero bottom border.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0}#parent{width:100px;min-height:140px}"
            "#a{height:20px;margin-bottom:20px}#f{float:left;width:100px;height:20px}"
            "#empty{clear:left;margin-top:80px;margin-bottom:100px}#after{height:20px}</style>"
            "<div id=parent><div id=a></div><div id=f></div><div id=empty></div><div id=after></div></div>",
            &container);
        doc->render(800);
        const auto parent = doc->root()->select_one("#parent");
        const auto empty  = doc->root()->select_one("#empty");
        const auto after  = doc->root()->select_one("#after");
        ok &= check(parent && empty && after, "the collapsed-through clearance test elements are missing");
        if(parent && empty && after)
        {
            ok &= check(empty->get_placement().y == 100_px,
                        "the empty cleared block keeps its hypothetical border position");
            ok &= check(after->get_placement().y == 120_px,
                        "margins collapse through the empty cleared block to the next sibling");
        }
    }

    // CSS 2.1 8.3.1: the margin left after a cleared collapsed-through block still collapses with
    // following siblings, but it must not collapse with the parent's bottom margin.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0}#parent{width:200px}"
            "#box{height:60px;margin-bottom:40px}#flt{float:left;width:20px;height:100px}"
            "#clear{clear:left;margin-top:120px}#after{height:10px}</style>"
            "<div id=parent><div id=box></div><div id=flt></div><div id=clear></div></div>"
            "<div id=after></div>",
            &container);
        doc->render(800);
        const auto parent = doc->root()->select_one("#parent");
        const auto clear  = doc->root()->select_one("#clear");
        const auto after  = doc->root()->select_one("#after");
        ok &= check(parent && clear && after, "the cleared-through parent boundary test elements are missing");
        if(parent && clear && after)
        {
            ok &= check(clear->get_placement().y == 200_px && parent->get_placement().height == 200_px,
                        "a cleared empty block sits at the float bottom and keeps the negative clearance above the parent");
            ok &= check(after->get_placement().y == 200_px,
                        "a cleared collapsed-through margin does not collapse with the parent's bottom margin");
        }
    }

    // CSS 2.1 8.3.1 + 9.5.2: a cleared collapsed-through block that is the first in-flow child
    // after a float takes clearance, and its margins collapse with the following sibling.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0}"
            "#container{width:100px}#float{float:left;width:100px;height:64px}"
            "#clear{clear:left;margin:32px 0}#after{margin-top:16px;height:32px}</style>"
            "<div id=container><div id=float></div><div id=clear></div><div id=after></div></div>",
            &container);
        doc->render(800);
        const auto box   = doc->root()->select_one("#container");
        const auto clear = doc->root()->select_one("#clear");
        const auto after = doc->root()->select_one("#after");
        ok &= check(box && clear && after, "the cleared first-child elements are missing");
        if(box && clear && after)
        {
            ok &= check(clear->get_placement().y == 64_px, "the first cleared empty block sits at the float bottom");
            ok &= check(after->get_placement().y == 64_px,
                        "the cleared collapsed-through margin collapses with the following sibling");
            ok &= check(box->get_placement().height == 96_px,
                        "the container includes the cleared float and following block");
        }
    }

    // A clearing <br> keeps the row spacing without adding a line box for collapsed indentation
    // whitespace before it, and its trailing line contributes the cleared float bottom (or the
    // line-height when the floats end above it) to the block height.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0}br{clear:both}"
            "#box{width:60px;line-height:20px}"
            ".f{float:left;width:20px;height:30px;margin-bottom:5px}"
            ".fs{float:left;width:10px;height:2px;margin-bottom:5px}</style>"
            "<div id=box>\n"
            "    <div class=f></div><div class=f></div><div class=f></div>\n"
            "    <br>\n"
            "    <div class=f id=after></div>\n"
            "    <br>\n"
            "</div>"
            "<div id=next></div>"
            "<div id=short style='line-height:20px'><div class=fs></div><br></div>"
            "<div id=after_short></div>"
            "<div id=lone style='line-height:20px'><br></div>"
            "<div id=after_lone></div>",
            &container);
        doc->render(800);
        const auto box         = doc->root()->select_one("#box");
        const auto after       = doc->root()->select_one("#after");
        const auto next        = doc->root()->select_one("#next");
        const auto short_box   = doc->root()->select_one("#short");
        const auto after_short = doc->root()->select_one("#after_short");
        const auto lone_box    = doc->root()->select_one("#lone");
        const auto after_lone  = doc->root()->select_one("#after_lone");
        ok &= check(box && after && next && short_box && after_short && lone_box && after_lone,
                    "clearing break test elements missing");
        if(box && after && next && short_box && after_short && lone_box && after_lone)
        {
            const auto box_pos   = box->get_placement();
            const auto short_pos = short_box->get_placement();
            const auto lone_pos  = lone_box->get_placement();
            ok &= check(after->get_placement().y == 35_px,
                        "whitespace before a clearing break must not add a line box");
            ok &= check(box_pos.height == 70_px,
                        "trailing clearing break must extend block height to cleared floats");
            ok &= check(next->get_placement().y == box_pos.y + box_pos.height,
                        "content after a trailing clearing break starts below cleared floats");
            ok &= check(short_pos.height == 20_px,
                        "trailing clearing break after short floats keeps line-height");
            ok &= check(after_short->get_placement().y == short_pos.y + short_pos.height,
                        "short-float clearing break block height advances following content");
            ok &= check(lone_pos.height == 20_px, "lone clearing break produces one line-height");
            ok &= check(after_lone->get_placement().y == lone_pos.y + lone_pos.height,
                        "content after a lone clearing break starts after one line-height");
        }
    }

    // CSS 2.1 9.5.2: 'clear' applies to block-level elements only, so an inline span after a float
    // stays on the float's line. There is no whitespace before the span, so the span start reaches
    // new_box() directly (the clear-applies-to-008 shape).
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0;line-height:20px}"
            "#flt{float:left;width:20px;height:40px}"
            "#mark{display:inline-block;width:10px;height:20px}</style>"
            "<div id=box><div id=flt></div><span style='clear:left'>A</span><i id=mark></i></div>",
            &container);
        doc->render(800);
        const auto box  = doc->root()->select_one("#box");
        const auto mark = doc->root()->select_one("#mark");
        ok &= check(box && mark, "inline clear test elements are missing");
        if(box && mark)
        {
            const auto p = mark->get_placement();
            ok &= check(p.x == 28_px && p.y == 0_px,
                        "a cleared inline span must stay beside the float");
        }
    }

    // CSS 2.1 9.5.2: 'clear' does not apply to inline-block boxes either. With no preceding
    // whitespace the inline-block is the first item in the new line box; it must still sit beside
    // the float instead of moving below it.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0;line-height:20px}"
            "#flt{float:left;width:20px;height:40px}"
            "#box{display:inline-block;clear:both;width:10px;height:20px}</style>"
            "<div id=parent><div id=flt></div><i id=box></i></div>",
            &container);
        doc->render(800);
        const auto parent = doc->root()->select_one("#parent");
        const auto box    = doc->root()->select_one("#box");
        ok &= check(parent && box, "inline-block clear test elements are missing");
        if(parent && box)
        {
            const auto p = box->get_placement();
            ok &= check(p.x == 20_px && p.y == 0_px,
                        "a cleared inline-block must stay beside the float");
        }
    }

    // CSS 2.1 16.2/9.4.2: justification expands spaces, not inline boxes. A bordered/outlined
    // inline span must keep its content + border width, and its text must stay at the content edge.
    {
        recording_text_container container;
        const auto               doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:16px;line-height:20px}"
            "div{width:200px;text-align:justify}"
            "span{border:8px solid blue;outline:8px solid orange}</style>"
            "<div>XXXXXXXX <span id=s>Filler</span> ZZZZZZZZZZ</div>",
            &container);
        doc->render(800);
        const position clip{0, 0, 800, 600};
        doc->draw(0, 0, 0, &clip);

        const auto s = doc->root()->select_one("#s");
        ok          &= check(s && s->get_render_item(), "justified inline span is missing");
        if(s && s->get_render_item())
        {
            position box;
            bool     has_box = false;
            s->get_render_item()->for_inline_boxes([&](const position& b, bool first, bool) {
                if(first)
                {
                    box     = b;
                    has_box = true;
                }
                return true;
            });
            ok &= check(has_box, "justified inline span has no line fragment");
            if(has_box)
            {
                ok &= check(box.width == 64_px, "justification must not stretch an inline box");
                ok &= check(box.x == 136_px, "the justified inline box must move as a whole to the right edge");
            }
        }
        bool found_filler = false;
        bool found_border = false;
        bool found_outline = false;
        for(const auto& r : container.runs)
        {
            if(r.text == "Filler")
            {
                found_filler = true;
                ok &= check(r.pos.x == 144_px, "span text must stay at the inline box content edge");
            }
        }
        for(const auto& r : container.border_runs)
        {
            found_border |= r.pos.x == 136_px && r.pos.width == 64_px;
            found_outline |= r.pos.x == 128_px && r.pos.width == 80_px;
        }
        ok &= check(found_filler, "justified inline span text was not drawn");
        ok &= check(found_border, "the inline span border must cover the fixed-width fragment");
        ok &= check(found_outline, "the inline span outline must grow around the fixed-width fragment");
    }

    // CSS UI 4 / CSS 2.1 18.4: a multi-line inline outline is one connected non-rectangular band
    // around all of its line fragments, even with the default box-decoration-break: slice.
    {
        recording_text_container container;
        const auto               doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:16px;line-height:16px}"
            "div{width:200px}span{outline:2px solid #008000}</style>"
            "<div><span id=s>AAAAAAAA<br>BBBB</span></div>",
            &container);
        doc->render(800);
        const position clip{0, 0, 800, 600};
        doc->draw(0, 0, 0, &clip);

        const auto s = doc->root()->select_one("#s");
        ok &= check(s && s->get_render_item(), "multi-line outline span is missing");
        if(s && s->get_render_item())
        {
            std::vector<position> boxes;
            s->get_render_item()->for_inline_boxes([&](const position& b, bool, bool) {
                boxes.push_back(b);
                return true;
            });
            ok &= check(boxes.size() == 2, "the wrapped span must have two line fragments");
            ok &= check(!container.border_runs.empty(), "the multi-line inline outline was not painted");
            const auto covered = [&](pixel_t x, pixel_t y) {
                for(const auto& r : container.border_runs)
                {
                    if(x >= r.pos.x && x < r.pos.x + r.pos.width && y >= r.pos.y && y < r.pos.y + r.pos.height)
                    {
                        return true;
                    }
                }
                return false;
            };
            if(boxes.size() == 2 && !container.border_runs.empty())
            {
                const position& first  = boxes[0];
                const position& second = boxes[1];
                ok &= check(first.width > second.width, "the test fragments must have different widths");
                ok &= check(covered(first.x + first.width / 2, first.y - 1_px),
                            "the first line fragment must have an outer top outline");
                ok &= check(covered(first.x - 1_px, first.y + first.height / 2),
                            "the outline must cover the continuous left edge");
                ok &= check(covered(first.x + first.width + 1_px, first.y + first.height / 2),
                            "the first line fragment must have an outer right outline");
                ok &= check(covered(second.x + second.width + 4_px, second.y + 1_px),
                            "the step between fragment widths must have a connector");
                ok &= check(covered(second.x + second.width / 2, second.y + second.height + 1_px),
                            "the last line fragment must have an outer bottom outline");
                ok &= check(!covered(second.x + second.width / 2, second.y + 1_px),
                            "adjacent line fragments must not get an internal horizontal outline seam");
                ok &= check(!covered(first.x + 2_px, first.y + 2_px),
                            "the outline band must stay outside the fragment interiors");
                pixel_t min_x = container.border_runs.front().pos.x;
                for(const auto& r : container.border_runs)
                {
                    min_x = std::min(min_x, r.pos.x);
                }
                ok &= check(min_x == first.x - 2_px,
                            "the inline outline must use real fragment coordinates, not a synthetic unbroken box");
            }
        }
    }

    // A collapsible space inside an inline span still expands and widens the span's box by that
    // space's share; the surrounding external space expands as well.
    {
        recording_text_container container;
        const auto               doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:16px;line-height:20px}"
            "div{width:160px;text-align:justify}span{border:8px solid blue}</style>"
            "<div>XX <span id=s>AA BB</span> ZZZZZZZZZZ</div>",
            &container);
        doc->render(800);
        const position clip{0, 0, 800, 600};
        doc->draw(0, 0, 0, &clip);

        const auto s = doc->root()->select_one("#s");
        ok          &= check(s && s->get_render_item(), "justified span with an internal space is missing");
        if(s && s->get_render_item())
        {
            position box;
            bool     has_box = false;
            s->get_render_item()->for_inline_boxes([&](const position& b, bool first, bool) {
                if(first)
                {
                    box     = b;
                    has_box = true;
                }
                return true;
            });
            ok &= check(has_box, "justified span with an internal space has no line fragment");
            if(has_box)
            {
                ok &= check(box.x == 64_px && box.width == 96_px,
                            "the span must include the expanded internal space but no marker spacing");
            }
        }
        bool seen_aa = false;
        bool seen_bb = false;
        for(const auto& r : container.runs)
        {
            if(r.text == "AA")
            {
                seen_aa = true;
                ok &= check(r.pos.x == 72_px, "the first word must stay at the span content edge");
            } else if(r.text == "BB")
            {
                seen_bb = true;
                ok &= check(r.pos.x == 136_px, "the second word must move by the internal space expansion");
            }
        }
        ok &= check(seen_aa && seen_bb, "the justified internal-space span words were not drawn");
    }

    // With no collapsible space there is no justification opportunity: a non-last line must not
    // stretch or force its inline-block item to the right edge.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0;line-height:20px}div{width:200px;text-align:justify}"
            "i{display:inline-block;width:120px;height:10px}</style>"
            "<div><i id=a></i><i id=b></i></div>",
            &container);
        doc->render(800);
        const auto a = doc->root()->select_one("#a");
        const auto b = doc->root()->select_one("#b");
        ok          &= check(a && b, "no-space justification test elements are missing");
        if(a && b)
        {
            ok &= check(a->get_placement().x == 0_px, "a line without justification opportunities must stay left aligned");
            ok &= check(b->get_placement().y == a->get_placement().y + 20_px,
                        "the second atomic inline box must wrap to the next line");
        }
    }

    // CSS 2.1 16.2: preserved white space under white-space: pre-wrap may not be expanded for
    // justification; the line keeps its natural spacing.
    {
        recording_text_container container;
        const auto               doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:16px;line-height:20px}"
            "div{width:100px;text-align:justify;white-space:pre-wrap}</style>"
            "<div>AA BB CCCCCCCC</div>",
            &container);
        doc->render(800);
        const position clip{0, 0, 800, 600};
        doc->draw(0, 0, 0, &clip);

        bool seen_aa = false;
        bool seen_bb = false;
        for(const auto& r : container.runs)
        {
            if(r.text == "AA")
            {
                seen_aa = true;
                ok &= check(r.pos.x == 0_px, "pre-wrap text must start at the line start");
            } else if(r.text == "BB")
            {
                seen_bb = true;
                ok &= check(r.pos.x == 24_px, "pre-wrap spaces must not expand for justification");
            }
        }
        ok &= check(seen_aa && seen_bb, "pre-wrap justification text was not drawn");
    }

    // RTL justified lines also move the inline box as a unit; the span text stays at its content edge.
    {
        recording_text_container container;
        const auto               doc = document::createFromString(
            "<!doctype html><style>body{margin:0;font-size:16px;line-height:20px}"
            "div{width:200px;direction:rtl;text-align:justify}span{border:8px solid blue}</style>"
            "<div>XXXXXXXX <span id=s>Filler</span> ZZZZZZZZZZ</div>",
            &container);
        doc->render(800);
        const position clip{0, 0, 800, 600};
        doc->draw(0, 0, 0, &clip);

        const auto s = doc->root()->select_one("#s");
        ok          &= check(s && s->get_render_item(), "RTL justified inline span is missing");
        if(s && s->get_render_item())
        {
            position box;
            bool     has_box = false;
            s->get_render_item()->for_inline_boxes([&](const position& b, bool first, bool) {
                if(first)
                {
                    box     = b;
                    has_box = true;
                }
                return true;
            });
            ok &= check(has_box && box.width == 64_px, "RTL justification must not stretch an inline box");
            bool found_filler = false;
            for(const auto& r : container.runs)
            {
                if(r.text == "Filler")
                {
                    found_filler = true;
                    ok &= check(has_box && r.pos.x == box.x + 8_px,
                                "RTL justified span text must stay at the span content edge");
                }
            }
            ok &= check(found_filler, "RTL justified inline span text was not drawn");
        }
    }

    // In RTL a justified line without opportunities falls back to the initial (right) alignment.
    {
        grid_test_container container;
        const auto          doc = document::createFromString(
            "<!doctype html><style>body{margin:0;line-height:20px}"
            "div{width:200px;direction:rtl;text-align:justify}"
            "i{display:inline-block;width:120px;height:10px}</style>"
            "<div><i id=a></i><i id=b></i></div>",
            &container);
        doc->render(800);
        const auto a = doc->root()->select_one("#a");
        const auto b = doc->root()->select_one("#b");
        ok          &= check(a && b, "RTL no-space justification test elements are missing");
        if(a && b)
        {
            ok &= check(a->get_placement().x == 80_px, "RTL fallback must right align a no-opportunity line");
            ok &= check(b->get_placement().y == a->get_placement().y + 20_px,
                        "the second RTL atomic inline box must wrap to the next line");
        }
    }

    if(ok)
    {
        std::cout << "inline layout tests passed\n";
    }
    return ok ? 0 : 1;
}
