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

litehtml::el_text::el_text(const char* text, const document::ptr& doc, bool allows_soft_wrap_before) :
    element(doc, unstyled_text_css())
{
    if(text)
    {
        m_text = text;
    }
    m_draw_spaces             = true;
    m_allows_soft_wrap_before = allows_soft_wrap_before;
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
        css().set_overflow_wrap(el_parent->css().get_overflow_wrap());
        css().set_word_break(el_parent->css().get_word_break());
        css().set_text_transform(el_parent->css().get_text_transform());
        css().set_visibility(el_parent->css().get_visibility());
        css().set_pointer_events(el_parent->css().get_pointer_events());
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
    const bool hidden = el_parent && el_parent->is_in_display_none_subtree();
    if(is_break() || !font || hidden)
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

namespace
{
    struct selection_style_values
    {
        std::optional<litehtml::web_color>             color;
        std::optional<litehtml::web_color>             background_color;
        std::optional<int>                             decoration_line;
        std::optional<litehtml::text_decoration_style> decoration_style;
        std::optional<litehtml::css_length>            decoration_thickness;
        std::optional<litehtml::web_color>             decoration_color;
    };

    // Returns the winning declaration for one ::selection property: the nearest ancestor scoped
    // declaration, unless the universal document style has an important declaration and the scoped
    // one does not.
    const litehtml::property_value* find_selection_property(const litehtml::element::ptr& start,
                                                            const litehtml::style& base, litehtml::string_id name)
    {
        const litehtml::property_value* scoped = nullptr;
        for(auto el = start; el; el = el->parent())
        {
            const litehtml::style* style = el->get_selection_style();
            if(!style)
            {
                continue;
            }
            const auto* value = style->find_property(name);
            if(!value)
            {
                continue;
            }
            if(value->is<litehtml::inherit>())
            {
                continue; // continue with the parent highlight
            }
            scoped = value;
            break;
        }

        const auto* base_value = base.find_property(name);
        if(scoped && base_value)
        {
            if(scoped->m_important == base_value->m_important)
            {
                return scoped;
            }
            return scoped->m_important ? scoped : base_value;
        }
        return scoped ? scoped : base_value;
    }

    selection_style_values resolve_selection_style(const litehtml::element::ptr& parent, const litehtml::style& base)
    {
        selection_style_values result;

        if(const auto* value = find_selection_property(parent, base, litehtml::_color_);
           value && value->is<litehtml::web_color>())
        {
            result.color = value->get<litehtml::web_color>();
        }
        if(const auto* value = find_selection_property(parent, base, litehtml::_background_color_);
           value && value->is<litehtml::web_color>())
        {
            result.background_color = value->get<litehtml::web_color>();
        }
        if(const auto* value = find_selection_property(parent, base, litehtml::_text_decoration_line_);
           value && value->is<int>())
        {
            result.decoration_line = value->get<int>();
        }
        if(const auto* value = find_selection_property(parent, base, litehtml::_text_decoration_style_);
           value && value->is<int>())
        {
            result.decoration_style = static_cast<litehtml::text_decoration_style>(value->get<int>());
        }
        if(const auto* value = find_selection_property(parent, base, litehtml::_text_decoration_thickness_);
           value && value->is<litehtml::css_length>())
        {
            result.decoration_thickness = value->get<litehtml::css_length>();
        }
        if(const auto* value = find_selection_property(parent, base, litehtml::_text_decoration_color_);
           value && value->is<litehtml::web_color>())
        {
            result.decoration_color = value->get<litehtml::web_color>();
        }

        return result;
    }
} // namespace

void litehtml::el_text::draw(uint_ptr hdc, pixel_t x, pixel_t y, const position* clip, const clipping* clip_chain,
                             const std::shared_ptr<render_item>& ri)
{
    element::ptr el_parent = parent();
    if(!el_parent)
    {
        return;
    }

    const margins shadow_extents = el_parent->css().text_shadow_extents();
    const auto*   frags          = ri ? ri->text_fragments() : nullptr;
    const bool    has_frags      = frags && !frags->empty();

    if(!has_frags)
    {
        position pos  = ri->pos();
        pos.x        += x;
        pos.y        += y;
        pos.round();

        position paint_box  = pos;
        paint_box          += shadow_extents;
        if(!paint_box.does_intersect(clip))
        {
            return;
        }
    }

    document::ptr doc = get_document();

    const bool selected = doc->is_selected(this);

    selection_style_values sel;
    if(selected)
    {
        sel = resolve_selection_style(el_parent, doc->get_selection_style());
    }

    const web_color normal_color = el_parent->css().get_color();
    web_color       color        = normal_color;
    if(sel.color)
    {
        color = sel.color->is_current_color ? normal_color : *sel.color;
    }

    web_color selection_background;
    if(selected)
    {
        // Fallback matching the default ::selection rule in master_css.h.
        selection_background = web_color(180, 213, 255);
        if(sel.background_color)
        {
            selection_background = sel.background_color->is_current_color ? color : *sel.background_color;
        }
    }

    const bool has_decoration           = sel.decoration_line && *sel.decoration_line != text_decoration_line_none;
    const bool has_selection_background = selected && selection_background.alpha != 0;
    const bool has_ellipsis             = ri && ri->ellipsis_text();

    if(is_white_space() && !m_draw_spaces && !(selected && (has_decoration || has_selection_background)) &&
       !has_ellipsis)
    {
        return;
    }

    uint_ptr font = el_parent->css().get_font();
    if(!font)
    {
        return;
    }

    if(has_decoration)
    {
        font_description descr  = el_parent->css().get_font_description();
        descr.decoration_line  |= *sel.decoration_line;
        if(sel.decoration_style)
        {
            descr.decoration_style = *sel.decoration_style;
        }
        if(sel.decoration_thickness)
        {
            descr.decoration_thickness = *sel.decoration_thickness;
        }
        if(sel.decoration_color)
        {
            descr.decoration_color = sel.decoration_color->is_current_color ? color : *sel.decoration_color;
        }
        if(const auto decorated = doc->get_font(descr, nullptr))
        {
            font = decorated;
        }
    }

    const auto& text_shadows = el_parent->css().get_text_shadows();
    auto draw_slice = [&](const char* slice_text, position pos, css_direction text_direction) {
        pos.x += x;
        pos.y += y;
        pos.round();

        position paint_box  = pos;
        paint_box          += shadow_extents;
        if(!paint_box.does_intersect(clip))
        {
            return;
        }

        if(selected)
        {
            position      highlight   = pos;
            const pixel_t line_height = el_parent->css().line_height().computed_value;
            if(line_height > highlight.height)
            {
                const pixel_t extra  = line_height - highlight.height;
                highlight.y         -= extra / 2;
                highlight.height     = line_height;
            }

            background_layer layer;
            layer.border_box = highlight;
            layer.clip_box   = highlight;
            layer.origin_box = highlight;
            layer.repeat     = background_repeat_no_repeat;
            doc->container()->draw_solid_fill(hdc, layer, selection_background, clip_chain);
        }

        if(is_white_space() && !m_draw_spaces && !has_decoration && !has_ellipsis)
        {
            return;
        }

        draw_text_opt opt;
        opt.font      = font;
        opt.color     = color;
        opt.pos       = pos;
        opt.clip      = clip_chain;
        opt.direction = text_direction;

        if(!text_shadows.empty())
        {
            // CSS Text Decor 3: paint shadows back-to-front (last in list underneath first).
            for(auto it = text_shadows.rbegin(); it != text_shadows.rend(); ++it)
            {
                text_shadow_paint sp;
                sp.x     = it->x.val();
                sp.y     = it->y.val();
                sp.blur  = std::max(0_px, pixel_t(it->blur.val()));
                sp.color = it->color.is_current_color ? color : it->color;
                doc->container()->draw_text_shadow(hdc, slice_text, sp, opt);
            }
        }
        doc->container()->draw_text(hdc, slice_text, opt);
    };

    const std::string& full_text = display_text();
    // Line-box painting draws wrapped fragments individually through their fragment render items.
    if(ri && ri->is_text_fragment())
    {
        if(ri->ellipsis_text())
        {
            draw_slice(ri->ellipsis_text()->c_str(), ri->pos(), ri->text_direction());
            return;
        }
        const size_t off = std::min(ri->text_fragment_offset(), full_text.size());
        const size_t len = std::min(ri->text_fragment_length(), full_text.size() - off);
        const std::string slice = full_text.substr(off, len);
        draw_slice(slice.c_str(), ri->pos(), ri->text_direction());
        return;
    }
    if(has_frags)
    {
        for(const auto& frag : *frags)
        {
            if(!frag.item || frag.item->skip() || frag.offset >= full_text.size())
            {
                continue;
            }
            if(frag.item->ellipsis_text())
            {
                draw_slice(frag.item->ellipsis_text()->c_str(), frag.item->pos(),
                           frag.item->text_direction());
                continue;
            }
            const size_t      len   = std::min(frag.length, full_text.size() - frag.offset);
            const std::string slice = full_text.substr(frag.offset, len);
            draw_slice(slice.c_str(), frag.item->pos(), frag.item->text_direction());
        }
        return;
    }

    if(ri && ri->ellipsis_text())
    {
        draw_slice(ri->ellipsis_text()->c_str(), ri->pos(), ri->text_direction());
    } else
    {
        draw_slice(full_text.c_str(), ri->pos(), ri->text_direction());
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
