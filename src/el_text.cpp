#include "html.h"
#include "el_text.h"
#include "render_item.h"
#include "document_container.h"
#include "utf8_strings.h"
#include <algorithm>

namespace
{
    // Styles of a text node that has not been styled yet. Shared and never modified: compute_styles() switches the
    // node to its parent's shared text styles (or a private copy) before writing anything.
    const std::shared_ptr<litehtml::css_properties>& unstyled_text_css()
    {
        static const std::shared_ptr<litehtml::css_properties> css = [] {
            auto ret = std::make_shared<litehtml::css_properties>();
            ret->set_display(litehtml::display_inline_text);
            return ret;
        }();
        return css;
    }

    // Same word separation rules as container_cairo::text_case_mapper::is_word_char()
    bool is_word_char(char32_t ch)
    {
        if(ch < 0x80)
        {
            return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
        }
        if(ch <= 0xBF)
        {
            return ch == 0xAA || ch == 0xB5 || ch == 0xBA;
        }
        return ch != 0xD7 && ch != 0xF7 && (ch < 0x2000 || ch > 0x206F) && (ch < 0x3000 || ch > 0x303F);
    }

    // Finds the last character rendered by el. Returns false if el renders no characters (the search must go on),
    // otherwise sets ch to the character or to 0 if el breaks the inline flow.
    bool last_char_in(const litehtml::element::ptr& el, char32_t& ch)
    {
        if(el->is_comment())
        {
            return false;
        }
        if(el->is_break())
        {
            ch = 0;
            return true;
        }
        if(el->is_text())
        {
            std::string text;
            el->get_text(text);
            if(text.empty())
            {
                return false;
            }
            int idx = static_cast<int>(text.size());
            litehtml::prev_utf8_char(text, idx);
            ch = litehtml::read_utf8_char(text, idx);
            return true;
        }
        const litehtml::style_display display = el->css().get_display();
        if(display == litehtml::display_none)
        {
            return false;
        }
        if(display != litehtml::display_inline)
        {
            ch = 0;
            return true;
        }
        const auto& children = el->children();
        for(auto it = children.rbegin(); it != children.rend(); ++it)
        {
            if(last_char_in(*it, ch))
            {
                return true;
            }
        }
        return false;
    }

    // Returns the character that precedes el in the inline flow, or 0 at the start of a line box/block.
    char32_t prev_char(litehtml::element::ptr el)
    {
        while(auto parent = el->parent())
        {
            const auto& children = parent->children();
            auto        it       = std::find(children.begin(), children.end(), el);
            while(it != children.begin())
            {
                --it;
                char32_t ch = 0;
                if(last_char_in(*it, ch))
                {
                    return ch;
                }
            }
            if(parent->css().get_display() != litehtml::display_inline)
            {
                break;
            }
            el = parent;
        }
        return 0;
    }
} // namespace

litehtml::el_text::el_text(const char* text, const document::ptr& doc) :
    element(doc, unstyled_text_css())
{
    if(text)
    {
        m_text = text;
    }
    m_draw_spaces = true;
}

void litehtml::el_text::get_content_size(size& sz, pixel_t /*max_width*/)
{
    sz = m_size;
}

void litehtml::el_text::get_text(std::string& text) const
{
    text += m_text;
}

void litehtml::el_text::compute_styles(bool /*recursive*/)
{
    element::ptr el_parent = parent();
    // All text children of one parent get identical styles (everything below depends only on the parent chain), so
    // they share one css_properties owned by the parent instead of each holding a copy.
    if(el_parent)
    {
        if(!el_parent->m_text_css)
        {
            el_parent->m_text_css = std::make_shared<css_properties>();
        }
        m_css = el_parent->m_text_css;
    } else if(m_css == unstyled_text_css())
    {
        m_css = std::make_shared<css_properties>(*m_css);
    }

    if(el_parent)
    {
        css().line_height() = el_parent->css().line_height();
        css().set_font(el_parent->css().get_font());
        css().set_font_metrics(el_parent->css().get_font_metrics());
        css().set_white_space(el_parent->css().get_white_space());
        css().set_text_transform(el_parent->css().get_text_transform());
        css().set_visibility(el_parent->css().get_visibility());
    }
    css().set_display(display_inline_text);
    css().set_float(float_none);

    if(m_css->get_text_transform() != text_transform_none)
    {
        std::string transformed = m_text;
        // A word may be split between several elements (e.g. "T<span>his</span>"). Its continuation must not be
        // capitalized, so the leading part of the text that continues the previous word is kept as is.
        std::string word_tail;
        if(m_css->get_text_transform() == text_transform_capitalize && is_word_char(prev_char(shared_from_this())))
        {
            int idx = 0;
            while(idx < static_cast<int>(m_text.size()))
            {
                int next = idx;
                if(!is_word_char(read_utf8_char(m_text, next)))
                {
                    break;
                }
                idx = next;
            }
            word_tail   = m_text.substr(0, idx);
            transformed = m_text.substr(idx);
        }
        if(!transformed.empty())
        {
            get_document()->container()->transform_text(transformed, m_css->get_text_transform());
        }
        m_transformed_text = word_tail + transformed;
    } else
    {
        m_transformed_text.reset();
    }

    element::ptr p = parent();
    while(p && p->css().get_display() == display_inline)
    {
        if(p->css().get_position() == element_position_relative)
        {
            css().set_offsets(p->css().get_offsets());
            css().set_position(element_position_relative);
            break;
        }
        p = p->parent();
    }
    if(p)
    {
        css().set_position(element_position_static);
    }

    if(is_white_space())
    {
        m_transformed_text = " ";
    } else
    {
        if(m_text == "\t")
        {
            m_transformed_text = "    ";
        }
        if(m_text == "\n" || m_text == "\r")
        {
            m_transformed_text = "";
        }
    }

    font_metrics fm;
    uint_ptr     font = 0;
    if(el_parent)
    {
        font = el_parent->css().get_font();
        fm   = el_parent->css().get_font_metrics();
    }
    if(is_break() || !font)
    {
        m_size.height = 0;
        m_size.width  = 0;
    } else
    {
        m_size.height = fm.height;
        m_size.width  = get_document()->container()->text_width(display_text().c_str(), font);
    }
    m_draw_spaces = fm.draw_spaces;
}

void litehtml::el_text::draw(uint_ptr hdc, pixel_t x, pixel_t y, const position* clip, const clipping* clip_chain,
                             const std::shared_ptr<render_item>& ri)
{
    if(is_white_space() && !m_draw_spaces)
    {
        return;
    }

    position pos  = ri->pos();
    pos.x        += x;
    pos.y        += y;
    pos.round();

    if(pos.does_intersect(clip))
    {
        element::ptr el_parent = parent();
        if(el_parent)
        {
            document::ptr doc = get_document();

            uint_ptr font = el_parent->css().get_font();
            if(font)
            {
                web_color color = el_parent->css().get_color();
                doc->container()->draw_text(hdc, display_text().c_str(), font, color, pos, clip_chain);
            }
        }
    }
}

std::string litehtml::el_text::dump_get_name()
{
    return "text: \"" + get_escaped_string(m_text) + "\"";
}

std::vector<std::tuple<std::string, std::string>> litehtml::el_text::dump_get_attrs()
{
    return {};
}
