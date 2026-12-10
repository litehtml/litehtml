#include "litehtml/document.h"
#include "litehtml/element.h"
#include "grid_test_container.h"
#include <cctype>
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

    if(ok)
    {
        std::cout << "All inner tests passed\n";
    }
    return ok ? 0 : 1;
}
