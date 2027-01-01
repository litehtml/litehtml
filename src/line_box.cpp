#include "html.h"
#include "line_box.h"
#include "perf.h"
#include "element.h"
#include "document.h"
#include "document_container.h"
#include "render_item.h"
#include "types.h"
#include "utf8_strings.h"
#include <algorithm>
#include <vector>

namespace
{
    enum bidi_dir
    {
        bidi_neutral = 0,
        bidi_ltr     = 1,
        bidi_rtl     = 2,
    };

    bool is_rtl_codepoint(char32_t cp)
    {
        return (cp >= 0x0590 && cp <= 0x08FF) || (cp >= 0xFB1D && cp <= 0xFDFF) || (cp >= 0xFE70 && cp <= 0xFEFF);
    }

    bool is_ltr_codepoint(char32_t cp)
    {
        return (cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z') || (cp >= '0' && cp <= '9') ||
               (cp >= 0x00C0 && cp <= 0x02AF) || (cp >= 0x0370 && cp <= 0x052F) || (cp >= 0x1E00 && cp <= 0x1FFF) ||
               (cp >= 0x3040 && cp <= 0x9FFF) || (cp >= 0xAC00 && cp <= 0xD7AF);
    }

    bool is_cjk_break_codepoint(char32_t cp)
    {
        return (cp >= 0x3040 && cp <= 0x9FFF) || (cp >= 0xAC00 && cp <= 0xD7AF);
    }

    bool has_cjk_text_edge(const std::shared_ptr<litehtml::render_item>& prev,
                           const std::shared_ptr<litehtml::render_item>& cur)
    {
        if(!prev->src_el()->is_text() || !cur->src_el()->is_text())
        {
            return false;
        }
        const std::string* prev_txt = prev->src_el()->rendered_text();
        const std::string* cur_txt  = cur->src_el()->rendered_text();
        if(!prev_txt || prev_txt->empty() || !cur_txt || cur_txt->empty())
        {
            return false;
        }
        int prev_idx = static_cast<int>(prev_txt->size());
        litehtml::prev_utf8_char(*prev_txt, prev_idx);
        const char32_t prev_cp = litehtml::read_utf8_char(*prev_txt, prev_idx);
        int            cur_idx = 0;
        const char32_t cur_cp  = litehtml::read_utf8_char(*cur_txt, cur_idx);
        return is_cjk_break_codepoint(prev_cp) || is_cjk_break_codepoint(cur_cp);
    }

    bidi_dir classify_item_bidi(const litehtml::line_box_item& item)
    {
        if(item.get_type() != litehtml::line_box_item::type_text_part)
        {
            return bidi_neutral;
        }
        const auto& el = item.get_el()->src_el();
        if(!el->is_text() || el->is_white_space())
        {
            return bidi_neutral;
        }
        const std::string* txt = el->rendered_text();
        if(!txt || txt->empty())
        {
            return bidi_neutral;
        }
        int idx = 0;
        const int len = static_cast<int>(txt->size());
        while(idx < len)
        {
            const char32_t cp = litehtml::read_utf8_char(*txt, idx);
            if(is_rtl_codepoint(cp))
            {
                return bidi_rtl;
            }
            if(is_ltr_codepoint(cp))
            {
                return bidi_ltr;
            }
        }
        return bidi_neutral;
    }

    // Builds the UAX #9 levels of an RTL paragraph line (level 1/2): base RTL items flow right-to-left,
    // while embedded LTR runs (Latin/numbers, plus neutrals strictly between two LTR items) stay
    // left-to-right within their RTL slot. Odd levels are RTL, even levels are LTR.
    std::vector<int> compute_rtl_bidi_levels(const std::vector<litehtml::line_box_item>& items)
    {
        const size_t n = items.size();
        std::vector<int> levels(n, 1);
        std::vector<bidi_dir> dirs(n, bidi_neutral);
        for(size_t i = 0; i < n; ++i)
        {
            dirs[i] = classify_item_bidi(items[i]);
            if(dirs[i] == bidi_ltr)
            {
                levels[i] = 2;
            }
        }
        // Neutrals strictly between two LTR runs join level 2 so "RTL Arabic + English 123" stays intact.
        for(size_t i = 0; i < n; ++i)
        {
            if(dirs[i] != bidi_neutral)
            {
                continue;
            }
            bidi_dir prev_strong = bidi_rtl;
            for(size_t j = i; j > 0; --j)
            {
                if(dirs[j - 1] != bidi_neutral)
                {
                    prev_strong = dirs[j - 1];
                    break;
                }
            }
            bidi_dir next_strong = bidi_rtl;
            for(size_t j = i + 1; j < n; ++j)
            {
                if(dirs[j] != bidi_neutral)
                {
                    next_strong = dirs[j];
                    break;
                }
            }
            if(prev_strong == bidi_ltr && next_strong == bidi_ltr)
            {
                levels[i] = 2;
            }
        }

        // Inline box boundaries are not text and carry no direction of their own. An inline element's
        // start/continuation box belongs to its first content item and its end box to the last one, so
        // they adopt that item's level and reverse together with the content they frame. Without this the
        // box background/border is stretched over whatever happens to sit between the reordered markers.
        for(size_t i = 0; i < n; ++i)
        {
            if(items[i].get_type() == litehtml::line_box_item::type_text_part)
            {
                continue;
            }
            if(items[i].get_type() == litehtml::line_box_item::type_inline_end)
            {
                size_t prev = i;
                while(prev > 0 && items[prev - 1].get_type() != litehtml::line_box_item::type_text_part)
                {
                    --prev;
                }
                if(prev > 0)
                {
                    levels[i] = levels[prev - 1];
                    continue;
                }
            }
            size_t next = i + 1;
            while(next < n && items[next].get_type() != litehtml::line_box_item::type_text_part)
            {
                ++next;
            }
            if(next < n)
            {
                levels[i] = levels[next];
            } else
            {
                size_t prev = i;
                while(prev > 0 && items[prev - 1].get_type() != litehtml::line_box_item::type_text_part)
                {
                    --prev;
                }
                if(prev > 0)
                {
                    levels[i] = levels[prev - 1];
                }
            }
        }
        return levels;
    }

    // UAX #9 L2: reverse the whole line for base level 1, then reverse each maximal level >= 2 run back
    // to left-to-right visual order, so embedded LTR runs stay left-to-right in their RTL slot.
    std::vector<size_t> compute_rtl_visual_order(const std::vector<int>& levels)
    {
        const size_t n = levels.size();

        std::vector<size_t> order(n);
        for(size_t i = 0; i < n; ++i)
        {
            order[i] = i;
        }
        std::reverse(order.begin(), order.end());
        size_t i = 0;
        while(i < n)
        {
            if(levels[order[i]] >= 2)
            {
                size_t j = i + 1;
                while(j < n && levels[order[j]] >= 2)
                {
                    ++j;
                }
                std::reverse(order.begin() + static_cast<std::ptrdiff_t>(i),
                             order.begin() + static_cast<std::ptrdiff_t>(j));
                i = j;
            } else
            {
                ++i;
            }
        }
        return order;
    }

    bool is_justification_space(const litehtml::line_box_item& item)
    {
        if(item.get_type() != litehtml::line_box_item::type_text_part || item.get_el()->skip())
        {
            return false;
        }
        const auto& src = item.get_el()->src_el();
        // Preserved white space under white-space: pre/pre-wrap may not be altered for justification
        // (CSS 2.1 16.2), so only collapsible spaces are expansion opportunities.
        return src->is_white_space() && !src->is_break();
    }
} // namespace

//////////////////////////////////////////////////////////////////////////////////////////

litehtml::line_box_item::line_box_item(const std::shared_ptr<render_item>& element) :
    m_element(element),
    m_allows_wrap(allows_soft_wrap(line_wrap_white_space(element))),
    m_state(text_part{})
{
}

litehtml::line_box_item::line_box_item(const std::shared_ptr<render_item>& element, element_type type) :
    m_element(element),
    m_allows_wrap(allows_soft_wrap(line_wrap_white_space(element))),
    m_state(inline_box{type, position()})
{
    auto& box      = m_state.get<inline_box>();
    box.pos.height = m_element->src_el()->css().get_font_metrics().height;
    switch(type)
    {
    case type_inline_end:
        box.pos.width = m_element->content_offset_right();
        break;
    case type_inline_continue:
        box.pos.width = m_element->css().get_box_decoration_break() == box_decoration_break_clone
                            ? m_element->content_offset_left()
                            : 0_px;
        break;
    default:
        box.pos.width = m_element->content_offset_left();
        break;
    }
}

litehtml::line_box_item::element_type litehtml::line_box_item::get_type() const
{
    return is_inline_part() ? m_state.get<inline_box>().type : type_text_part;
}

void litehtml::line_box_item::place_to(pixel_t x, pixel_t y)
{
    if(is_inline_part())
    {
        auto& box = m_state.get<inline_box>();
        switch(box.type)
        {
        case type_inline_continue:
            box.pos.x = x + box.pos.width;
            break;
        case type_inline_end:
            box.pos.x = x;
            break;
        default:
            box.pos.x = x + m_element->content_offset_left();
            break;
        }
        box.pos.y = y;
        return;
    }
    m_element->pos().x = x + m_element->content_offset_left();
    m_element->pos().y = y + m_element->content_offset_top();
}

litehtml::position& litehtml::line_box_item::pos()
{
    if(is_inline_part())
    {
        return m_state.get<inline_box>().pos;
    }
    return m_element->pos();
}

const litehtml::position& litehtml::line_box_item::pos() const
{
    if(is_inline_part())
    {
        return m_state.get<inline_box>().pos;
    }
    return m_element->pos();
}

litehtml::pixel_t litehtml::line_box_item::width() const
{
    if(is_inline_part())
    {
        return m_state.get<inline_box>().pos.width;
    }
    return m_element->width();
}

litehtml::pixel_t litehtml::line_box_item::top() const
{
    if(is_inline_part())
    {
        return m_state.get<inline_box>().pos.y;
    }
    return m_element->top();
}

litehtml::pixel_t litehtml::line_box_item::bottom() const
{
    if(is_inline_part())
    {
        const position& box = m_state.get<inline_box>().pos;
        return box.y + box.height;
    }
    return m_element->bottom();
}

litehtml::pixel_t litehtml::line_box_item::right() const
{
    if(is_inline_part())
    {
        const auto& box = m_state.get<inline_box>();
        return box.type == type_inline_end ? box.pos.x + box.pos.width : box.pos.x;
    }
    return m_element->right();
}

litehtml::pixel_t litehtml::line_box_item::left() const
{
    if(is_inline_part())
    {
        const auto& box = m_state.get<inline_box>();
        switch(box.type)
        {
        case type_inline_continue:
            return box.pos.x - box.pos.width;
        case type_inline_end:
            return box.pos.x;
        default:
            return box.pos.x - m_element->content_offset_left();
        }
    }
    return m_element->left();
}

litehtml::pixel_t litehtml::line_box_item::height() const
{
    if(is_inline_part())
    {
        return m_state.get<inline_box>().pos.height;
    }
    return m_element->height();
}

litehtml::pixel_t litehtml::line_box_item::get_rendered_min_width() const
{
    return is_inline_part() ? width() : m_rendered_min_width;
}

void litehtml::line_box_item::y_shift(pixel_t shift)
{
    // Inline elements record one box per line fragment; line_box::y_shift moves those fragment
    // boxes directly. Shifting the element would move the boxes of every line once per line box,
    // making wrapped inline backgrounds drift (seen in table cells with baseline alignment).
    if(is_inline_part())
    {
        return;
    }
    m_element->y_shift(shift);
}

void litehtml::line_box_item::shift(pixel_t dx, pixel_t dy)
{
    position& p  = pos();
    p.x         += dx;
    p.y         += dy;
}

litehtml::white_space litehtml::line_wrap_white_space(const std::shared_ptr<render_item>& el)
{
    if(!el)
    {
        return white_space_normal;
    }
    const auto& css = el->src_el()->css();
    if(css.get_display() == display_inline_text)
    {
        return css.get_white_space();
    }
    const auto parent = el->parent();
    return parent ? parent->css().get_white_space() : css.get_white_space();
}

//////////////////////////////////////////////////////////////////////////////////////////

void litehtml::line_box::add_item(line_box_item item)
{
    item.get_el()->skip(false);
    item.get_el()->clear_ellipsis_text();
    bool add = true;
    switch(item.get_type())
    {
    case line_box_item::type_text_part:
        if(item.get_el()->src_el()->is_white_space())
        {
            add = get_last_text_part() != nullptr && !have_last_space();
        }
        break;
    case line_box_item::type_inline_start:
    case line_box_item::type_inline_end:
    case line_box_item::type_inline_continue:
        add = true;
        break;
    }
    if(add)
    {
        if(item.get_type() == line_box_item::type_text_part && !m_items.empty())
        {
            const auto last_text = get_last_text_part();
            if(last_text && !item.get_el()->src_el()->is_space() && !item.get_el()->src_el()->is_white_space() &&
               !item.get_el()->src_el()->is_break() && can_break_before(item))
            {
                m_last_break = m_items.size();
            }
        }
        if(item.get_type() != line_box_item::type_text_part &&
           item.get_el()->css().get_box_decoration_break() == box_decoration_break_clone)
        {
            m_has_cloned_inlines = true;
        }
        item.place_to(m_left + m_width, m_top);
        m_width  += item.width();
        m_height  = std::max(m_height, item.get_el()->height());
        m_items.emplace_back(std::move(item));
    } else
    {
        if(item.get_type() == line_box_item::type_text_part && item.allows_wrap())
        {
            auto* last = last_text_item();
            if(last && last->get_el()->src_el()->is_white_space())
            {
                last->set_allows_wrap(true);
            }
        }
        item.get_el()->skip(true);
    }
}

litehtml::pixel_t litehtml::line_box::calc_va_baseline(const va_context& current, vertical_align va,
                                                       const font_metrics& new_font, pixel_t top, pixel_t bottom)
{
    switch(va)
    {
    case va_super:
        return current.baseline - current.fm.super_shift;
    case va_sub:
        return current.baseline + current.fm.sub_shift;
    case va_middle:
        return current.baseline - current.fm.x_height / 2_px;
    case va_text_top:
        return current.baseline - (current.fm.height - current.fm.base_line()) + new_font.height - new_font.base_line();
    case va_text_bottom:
        return current.baseline + current.fm.base_line() - new_font.base_line();
    case va_bottom:
        return bottom - new_font.base_line();
    case va_top:
        return top + new_font.height - new_font.base_line();
    default:
        return current.baseline;
    }
}

std::vector<litehtml::line_box_item> litehtml::line_box::finish(bool                            last_box,
                                                                const containing_block_context& containing_block_size)
{
    LITEHTML_PERF_COUNT("layout: line boxes");
    std::vector<line_box_item> ret_items;
    m_align_shift = 0_px;
    const auto                 last_text           = get_last_text_part();
    const bool                 finished_with_break = last_text && last_text->src_el()->is_break();

    // Keep the break's inline context, but remove spaces preceding it.
    auto iter = m_items.rbegin();
    while(iter != m_items.rend())
    {
        if(iter->get_type() == line_box_item::type_text_part)
        {
            if(iter->get_el()->src_el()->is_break() && finished_with_break)
            {
                iter++;
            } else if(iter->get_el()->src_el()->is_white_space())
            {
                iter->get_el()->skip(true);
                m_width -= iter->width();
                if(iter != m_items.rbegin())
                {
                    auto r_iter = iter;
                    r_iter--;
                    while(true)
                    {
                        r_iter->pos().x -= iter->width();
                        if(r_iter == m_items.rbegin())
                        {
                            break;
                        }
                        r_iter--;
                    }
                }
                iter = decltype(iter)(m_items.erase(std::next(iter).base()));
            } else
            {
                break;
            }
        } else
        {
            if(!last_box && !finished_with_break && iter->get_type() != line_box_item::type_inline_start)
            {
                break;
            }
            iter++;
        }
    }

    if(!last_box)
    {
        // Move the trailing inline start items to the new line, keeping the order they were placed in.
        size_t first = m_items.size();
        while(first > 0 && m_items[first - 1].get_type() == line_box_item::type_inline_start)
        {
            m_width -= m_items[first - 1].width();
            --first;
        }
        ret_items.insert(ret_items.end(), std::make_move_iterator(m_items.begin() + first),
                         std::make_move_iterator(m_items.end()));
        m_items.erase(m_items.begin() + first, m_items.end());
    }

    if(is_empty())
    {
        m_height   = m_default_line_height.computed_value;
        m_baseline = m_font_metrics.base_line();
        return ret_items;
    }

    const pixel_t closing_width  = clone_closing_width();
    m_width                     += closing_width;
    // Resolve logical text-align (start/end) using the line's CSS direction.
    text_align effective_align = m_text_align;
    if(effective_align == text_align_start)
    {
        effective_align = (m_direction == css_direction_rtl) ? text_align_right : text_align_left;
    } else if(effective_align == text_align_end)
    {
        effective_align = (m_direction == css_direction_rtl) ? text_align_left : text_align_right;
    }

    // Reorder items visually when direction: rtl is active (keeping m_items in logical order so
    // inline start/end box tracking remains balanced). The resolved levels also tell every text run
    // which base direction the container has to shape it with.
    std::vector<size_t> visual_order;
    if(m_direction == css_direction_rtl && !m_items.empty())
    {
        const std::vector<int> levels = compute_rtl_bidi_levels(m_items);
        visual_order                 = compute_rtl_visual_order(levels);
        pixel_t cur_x                = m_left;
        for(const size_t idx : visual_order)
        {
            m_items[idx].place_to(cur_x, m_top);
            cur_x += m_items[idx].width();
        }
        for(size_t i = 0; i < m_items.size(); ++i)
        {
            if(m_items[i].get_type() == line_box_item::type_text_part)
            {
                m_items[i].get_el()->set_text_direction(levels[i] % 2 != 0 ? css_direction_rtl : css_direction_ltr);
            }
        }
    } else if(!m_items.empty())
    {
        // An LTR line keeps the logical item order. Resolving each run's own direction still matters:
        // the container must shape embedded RTL runs (and mirror their characters) as RTL.
        for(auto& item : m_items)
        {
            if(item.get_type() == line_box_item::type_text_part)
            {
                item.get_el()->set_text_direction(classify_item_bidi(item) == bidi_rtl ? css_direction_rtl
                                                                                       : css_direction_ltr);
            }
        }
    }

    if(m_ellipsis && m_direction == css_direction_ltr && m_right > m_left && !m_items.empty() &&
       m_width > (m_right - m_left))
    {
        const pixel_t       available = m_right - m_left - closing_width;
        const auto          doc       = m_items.front().get_el()->src_el()->get_document();
        document_container* container = doc ? doc->container() : nullptr;
        if(available > 0_px && container)
        {
            const std::string kEllipsis = "\xE2\x80\xA6";

            auto is_whitespace = [](const element::ptr& src) {
                return src->is_white_space() || src->is_space();
            };

            auto item_slice = [](const render_item& item) -> std::string {
                const std::string* text = item.src_el()->rendered_text();
                if(!text || text->empty())
                {
                    return {};
                }
                if(!item.is_text_fragment())
                {
                    return *text;
                }
                const size_t off = std::min(item.text_fragment_offset(), text->size());
                const size_t len = std::min(item.text_fragment_length(), text->size() - off);
                return text->substr(off, len);
            };

            struct fitted_text
            {
                bool        fits = false;
                std::string text;
            };

            auto fit_text = [&](const render_item& item, const element::ptr& src, pixel_t max_width) -> fitted_text {
                fitted_text result;
                if(max_width <= 0_px)
                {
                    return result;
                }
                const uint_ptr font = src->css().get_font();
                if(!font)
                {
                    return result;
                }
                if(container->text_width(kEllipsis.c_str(), font) > max_width)
                {
                    return result;
                }
                const std::string slice = item_slice(item);
                if(slice.empty())
                {
                    return result;
                }
                std::vector<size_t> offsets;
                offsets.reserve(slice.size() + 1);
                for(size_t i = 0; i < slice.size(); ++i)
                {
                    if((static_cast<unsigned char>(slice[i]) & 0xC0) != 0x80)
                    {
                        offsets.push_back(i);
                    }
                }
                offsets.push_back(slice.size());
                const size_t total = offsets.size() - 1;

                auto candidate = [&](size_t cp_count) {
                    return slice.substr(0, offsets[cp_count]) + kEllipsis;
                };

                size_t lo = 0;
                size_t hi = total;
                while(lo < hi)
                {
                    const size_t      mid  = lo + (hi - lo + 1) / 2;
                    const std::string cand = candidate(mid);
                    if(container->text_width(cand.c_str(), font) <= max_width)
                    {
                        lo = mid;
                    } else
                    {
                        hi = mid - 1;
                    }
                }
                result.text = candidate(lo);
                result.fits = container->text_width(result.text.c_str(), font) <= max_width;
                return result;
            };

            auto fit_whitespace = [&](const render_item& item, const element::ptr& src,
                                      pixel_t max_width) -> fitted_text {
                fitted_text result;
                const uint_ptr font = src->css().get_font();
                if(!font || max_width <= 0_px)
                {
                    return result;
                }
                if(container->text_width(kEllipsis.c_str(), font) > max_width)
                {
                    return result;
                }
                result.fits = true;
                result.text = kEllipsis;
                if(!src->is_break())
                {
                    const std::string ws_text = item_slice(item);
                    if(!ws_text.empty())
                    {
                        const std::string with_ws = ws_text + kEllipsis;
                        if(container->text_width(with_ws.c_str(), font) <= max_width)
                        {
                            result.text = with_ws;
                        }
                    }
                }
                return result;
            };

            auto apply_ellipsis = [&](size_t target, std::string text) {
                m_items[target].get_el()->set_ellipsis_text(std::move(text));
                for(size_t i = target + 1; i < m_items.size(); ++i)
                {
                    if(m_items[i].get_type() == line_box_item::type_text_part)
                    {
                        m_items[i].get_el()->clear_ellipsis_text();
                        m_items[i].get_el()->skip(true);
                    }
                }
            };

            auto find_fallback = [&](size_t crossing, pixel_t consumed_before) {
                pixel_t start = consumed_before;
                for(size_t k = crossing; k-- > 0;)
                {
                    const line_box_item& item = m_items[k];
                    start -= item.width();
                    if(item.get_type() != line_box_item::type_text_part)
                    {
                        continue;
                    }
                    const element::ptr& src = item.get_el()->src_el();
                    if(!src->is_text())
                    {
                        continue;
                    }
                    const pixel_t max_width = available - start;
                    if(max_width <= 0_px)
                    {
                        continue;
                    }
                    fitted_text fitted;
                    if(is_whitespace(src))
                    {
                        fitted = fit_whitespace(*item.get_el(), src, max_width);
                    } else if(!src->is_break())
                    {
                        fitted = fit_text(*item.get_el(), src, max_width);
                    }
                    if(fitted.fits)
                    {
                        apply_ellipsis(k, std::move(fitted.text));
                        return;
                    }
                }
            };

            pixel_t consumed = 0_px;
            for(size_t i = 0; i < m_items.size(); ++i)
            {
                const line_box_item& item     = m_items[i];
                const pixel_t        item_end = consumed + item.width();
                if(item_end <= available)
                {
                    consumed = item_end;
                    continue;
                }
                bool applied = false;
                if(item.get_type() == line_box_item::type_text_part)
                {
                    const element::ptr& src = item.get_el()->src_el();
                    if(src->is_text() && !src->is_break())
                    {
                        fitted_text fitted = is_whitespace(src)
                                                 ? fit_whitespace(*item.get_el(), src, available - consumed)
                                                 : fit_text(*item.get_el(), src, available - consumed);
                        if(fitted.fits)
                        {
                            apply_ellipsis(i, std::move(fitted.text));
                            applied = true;
                        }
                    }
                }
                if(!applied)
                {
                    find_fallback(i, consumed);
                }
                break;
            }
        }
    }

    const pixel_t line_width            = m_right - m_left;
    pixel_t       shift_x               = 0_px; // Shift elements by X to apply the text-align
    size_t        justify_opportunities = 0;

    if(effective_align == text_align_justify)
    {
        if(m_width < line_width && !last_box && !finished_with_break)
        {
            for(const auto& item : m_items)
            {
                if(is_justification_space(item))
                {
                    ++justify_opportunities;
                }
            }
        }
        if(justify_opportunities == 0)
        {
            // CSS 2.1 16.2: when the line cannot be justified, align it as for the initial value.
            effective_align = (m_direction == css_direction_rtl) ? text_align_right : text_align_left;
        }
    }

    switch(effective_align)
    {
    case text_align_right:
        if(m_width < line_width)
        {
            shift_x = line_width - m_width;
        }
        break;
    case text_align_center:
        if(m_width < line_width)
        {
            shift_x = (line_width - m_width) / 2_px;
        }
        break;
    default:
        shift_x = 0_px;
    }
    m_align_shift = shift_x;

    if(justify_opportunities > 0)
    {
        // CSS 2.1 16.2/9.4.2: justification expands the contents of inline boxes at spaces. Move
        // every following item together so inline box fragments keep their width unless a space
        // inside them is actually expanded.
        const pixel_t spacing_x = line_width - m_width;
        const auto    count     = static_cast<float>(justify_opportunities);
        size_t        seen      = 0;
        auto          apply     = [&](size_t idx) {
            if(seen > 0)
            {
                const pixel_t shift =
                    seen == justify_opportunities ? spacing_x : spacing_x * (static_cast<float>(seen) / count);
                m_items[idx].pos().x += shift;
            }
            if(is_justification_space(m_items[idx]))
            {
                ++seen;
            }
        };
        if(visual_order.empty())
        {
            for(size_t idx = 0; idx < m_items.size(); ++idx)
            {
                apply(idx);
            }
        } else
        {
            for(const size_t idx : visual_order)
            {
                apply(idx);
            }
        }
    }

    va_context current_context;
    // The line box is reused from the pool, so the context storage is too.
    auto& contexts = m_contexts;
    contexts.clear();

    current_context.baseline    = 0;
    current_context.fm          = m_font_metrics;
    current_context.start_item  = std::nullopt;
    current_context.line_height = m_default_line_height.computed_value;

    m_min_width = 0_px;

    struct items_dimensions
    {
        pixel_t top        = 0_px;
        pixel_t bottom     = 0_px;
        int     count      = 0;
        pixel_t max_height = 0_px;

        void add_item(pixel_t item_top, pixel_t item_bottom)
        {
            top        = count ? std::min(top, item_top) : item_top;
            bottom     = count ? std::max(bottom, item_bottom) : item_bottom;
            max_height = std::max(max_height, item_bottom - item_top);
            count++;
        }
        pixel_t height() const
        {
            return bottom - top;
        }
    };

    items_dimensions line_max_height;
    items_dimensions top_aligned_max_height;
    items_dimensions bottom_aligned_max_height;

    bool has_content = false;
    for(const auto& item : m_items)
    {
        if(item.get_type() != line_box_item::type_text_part)
        {
            continue;
        }

        const auto& element  = item.get_el();
        has_content         |= !element->src_el()->is_break() && !element->skip();
    }

    // In standards mode every non-empty line includes the block strut, atomic-only lines too.
    if(m_mode == no_quirks_mode && !m_items.empty())
    {
        const pixel_t half_leading = (m_default_line_height.computed_value - m_font_metrics.height) / 2_px;
        line_max_height.add_item(-m_font_metrics.ascent - half_leading, m_font_metrics.base_line() + half_leading);
    }

    // First pass
    // 1. Align all items by baseline
    // 2. top/button aligned items are aligned by baseline
    // 3. Calculate top and button of the linebox separately for items in baseline
    //    and for top and bottom aligned items
    for(size_t index = 0; index < m_items.size(); index++)
    {
        line_box_item& lbi  = m_items[index];
        const auto     type = lbi.get_type();
        m_min_width += lbi.get_rendered_min_width();
        const bool is_visual_rightmost =
            visual_order.empty() ? (index + 1 == m_items.size()) : (index == visual_order.back());
        if(effective_align == text_align_right && is_visual_rightmost && m_width <= line_width)
        {
            // Forcible align the visually rightmost element to the right edge for right alignment.
            lbi.pos().x = m_right - lbi.pos().width;
        } else if(shift_x != 0_px)
        {
            lbi.pos().x += shift_x;
        }

        // Calculate new baseline for inline start/continue
        // Inline start/continue elements are inline containers like <span>
        if(type == line_box_item::type_inline_start || type == line_box_item::type_inline_continue)
        {
            contexts.push_back(current_context);
            if(is_one_of(lbi.get_el()->css().get_vertical_align(), va_top, va_bottom))
            {
                // top/bottom aligned inline boxes are aligned by baseline == 0
                current_context.baseline   = 0;
                current_context.start_item = index;
                lbi.reset_items_height();
            } else if(current_context.start_item)
            {
                const line_box_item& start_item = m_items[*current_context.start_item];
                current_context.baseline =
                    calc_va_baseline(current_context, lbi.get_el()->css().get_vertical_align(),
                                     lbi.get_el()->css().get_font_metrics(), start_item.top(), start_item.bottom()) -
                    lbi.get_el()->css().get_vertical_align_shift();
            } else
            {
                current_context.start_item = std::nullopt;
                current_context.baseline = calc_va_baseline(current_context, lbi.get_el()->css().get_vertical_align(),
                                                            lbi.get_el()->css().get_font_metrics(), line_max_height.top,
                                                            line_max_height.bottom) -
                                           lbi.get_el()->css().get_vertical_align_shift();
            }
            current_context.fm          = lbi.get_el()->css().get_font_metrics();
            current_context.line_height = lbi.get_el()->css().line_height().computed_value;
        }

        pixel_t bl                = current_context.baseline;
        pixel_t content_offset    = 0_px;
        bool    is_top_bottom_box = false;
        bool    ignore            = false;

        // Align element by baseline
        if(!is_one_of(lbi.get_el()->src_el()->css().get_display(), display_inline_text, display_inline))
        {
            // Apply margins, paddings and border for inline boxes
            content_offset = lbi.get_el()->content_offset_top();
            switch(lbi.get_el()->css().get_vertical_align())
            {
            case va_bottom:
            case va_top:
                // Align by base line 0 all inline boxes with top and bottom vertical align
                bl                = 0;
                is_top_bottom_box = true;
                break;

            case va_text_bottom:
                lbi.pos().y = bl + current_context.fm.base_line() - lbi.get_el()->height() + content_offset;
                ignore      = true;
                break;

            case va_text_top:
                lbi.pos().y = bl - current_context.fm.ascent + content_offset;
                ignore      = true;
                break;

            case va_middle:
                lbi.pos().y = bl - current_context.fm.x_height / 2_px - lbi.get_el()->height() / 2_px + content_offset;
                ignore      = true;
                break;

            default:
                // vertical-align: <length-percentage> raises the box by the shift
                bl = calc_va_baseline(current_context, lbi.get_el()->css().get_vertical_align(),
                                      lbi.get_el()->css().get_font_metrics(), line_max_height.top,
                                      line_max_height.bottom) -
                     lbi.get_el()->css().get_vertical_align_shift();
                break;
            }
        }
        if(!ignore)
        {
            lbi.pos().y = bl - lbi.get_el()->get_last_baseline() + content_offset;
        }

        const bool is_break = lbi.get_el()->src_el()->is_break();
        if((type != line_box_item::type_text_part && m_mode != no_quirks_mode) || (is_break && has_content))
        {
            if(type == line_box_item::type_inline_end && !contexts.empty())
            {
                current_context = contexts.back();
                contexts.pop_back();
            }
            continue;
        }

        pixel_t item_top    = lbi.top();
        pixel_t item_bottom = lbi.bottom();
        if(is_break || (!lbi.get_el()->src_el()->is_inline_box() && !lbi.get_el()->src_el()->is_replaced()))
        {
            const auto&   fm = is_break ? current_context.fm : lbi.get_el()->css().get_font_metrics();
            const pixel_t line_height =
                is_break ? current_context.line_height : lbi.get_el()->css().line_height().computed_value;
            const pixel_t half_leading = (line_height - fm.height) / 2_px;
            // A break supplies its parent's text metrics only on an otherwise empty line.
            item_top    = (is_break ? bl - fm.ascent : lbi.top()) - half_leading;
            item_bottom = item_top + line_height;
        }

        if(is_top_bottom_box)
        {
            switch(lbi.get_el()->css().get_vertical_align())
            {
            case va_top:
                top_aligned_max_height.add_item(item_top, item_bottom);
                break;
            case va_bottom:
                bottom_aligned_max_height.add_item(item_top, item_bottom);
                break;
            default:
                break;
            }
        } else if(current_context.start_item)
        {
            line_box_item& start_item = m_items[*current_context.start_item];
            start_item.add_item_height(item_top, item_bottom);
            switch(start_item.get_el()->css().get_vertical_align())
            {
            case va_top:
                top_aligned_max_height.add_item(start_item.get_items_top(), start_item.get_items_bottom());
                break;
            case va_bottom:
                bottom_aligned_max_height.add_item(start_item.get_items_top(), start_item.get_items_bottom());
                break;
            default:
                break;
            }
        } else
        {
            line_max_height.add_item(item_top, item_bottom);
        }

        if(type == line_box_item::type_inline_end)
        {
            if(!contexts.empty())
            {
                current_context = contexts.back();
                contexts.pop_back();
            }
        }
    }

    m_height =
        std::max({line_max_height.height(), top_aligned_max_height.max_height, bottom_aligned_max_height.max_height});

    const pixel_t top_shift =
        -std::min(line_max_height.top, line_max_height.bottom - bottom_aligned_max_height.max_height);
    m_baseline = line_max_height.bottom;

    struct inline_item_box
    {
        std::shared_ptr<render_item> element;
        position                     box;
        size_t                       item_index = 0;

        inline_item_box() = default;
        explicit inline_item_box(const std::shared_ptr<render_item>& el) :
            element(el)
        {
        }
    };

    std::vector<inline_item_box> inlines;

    contexts.clear();

    current_context.baseline   = 0;
    current_context.fm         = m_font_metrics;
    current_context.start_item = std::nullopt;
    // int va_top_bottom = 0;

    // Second pass:
    // 1. Vertical align top/bottom
    // 2. Apply relative shift
    // 3. Calculate inline boxes
    for(size_t index = 0; index < m_items.size(); index++)
    {
        line_box_item& lbi  = m_items[index];
        const auto     type = lbi.get_type();
        if(is_one_of(type, line_box_item::type_inline_start, line_box_item::type_inline_continue))
        {
            contexts.push_back(current_context);
            current_context.fm = lbi.get_el()->css().get_font_metrics();

            if(lbi.get_el()->css().get_vertical_align() == va_top)
            {
                current_context.baseline   = m_top - lbi.get_items_top();
                current_context.start_item = index;
            } else if(lbi.get_el()->css().get_vertical_align() == va_bottom)
            {
                current_context.baseline   = m_top + m_height - lbi.get_items_bottom();
                current_context.start_item = index;
            }
        } else if(type == line_box_item::type_inline_end)
        {
            if(!contexts.empty())
            {
                current_context = contexts.back();
                contexts.pop_back();
            }
        }

        if(current_context.start_item)
        {
            lbi.pos().y =
                current_context.baseline - lbi.get_el()->get_last_baseline() + lbi.get_el()->content_offset_top();
        } else if(is_one_of(lbi.get_el()->css().get_vertical_align(), va_top, va_bottom) &&
                  type == line_box_item::type_text_part)
        {
            if(lbi.get_el()->css().get_vertical_align() == va_top)
            {
                lbi.pos().y = m_top + lbi.get_el()->content_offset_top();
            } else
            {
                lbi.pos().y = m_top + m_height - (lbi.bottom() - lbi.top()) + lbi.get_el()->content_offset_top();
            }
        } else
        {
            // move element to the correct position
            lbi.pos().y += m_top + top_shift;
        }

        // Text and inline blocks move themselves; an inline element's start, continuation and end
        // stand for its boxes, moved below.
        if(!is_one_of(type, line_box_item::type_inline_start, line_box_item::type_inline_continue,
                      line_box_item::type_inline_end))
        {
            lbi.get_el()->apply_relative_shift(containing_block_size);
        }

        // Calculate and push inline box into the render item element
        if(type == line_box_item::type_inline_start || type == line_box_item::type_inline_continue)
        {
            if(type == line_box_item::type_inline_start)
            {
                lbi.get_el()->clear_inline_boxes();
            }
            // A relatively positioned inline element moves its boxes (background, borders) and,
            // through its position, its content (its children are drawn from it). The position is
            // set to the shift rather than shifted: adding it at the start, every continuation and
            // the end moved the text two or more times, and again on every layout.
            const position shift = lbi.get_el()->relative_shift(containing_block_size);
            if(lbi.get_el()->src_el()->css().get_position() == element_position_relative)
            {
                lbi.get_el()->pos().x = shift.x;
                lbi.get_el()->pos().y = shift.y;
            }
            inlines.emplace_back(lbi.get_el());
            inlines.back().item_index = index;
            const bool has_start      = type == line_box_item::type_inline_start ||
                                        lbi.get_el()->css().get_box_decoration_break() == box_decoration_break_clone;
            inlines.back().box.x      = lbi.left() + shift.x + (has_start ? lbi.get_el()->margin_left() : 0_px);
            inlines.back().box.y      = lbi.top() - lbi.get_el()->content_offset_top() + shift.y;
            inlines.back().box.height = lbi.bottom() - lbi.top() + lbi.get_el()->content_offset_height();
        } else if(type == line_box_item::type_inline_end)
        {
            if(!inlines.empty())
            {
                const pixel_t end_x = lbi.right() - lbi.get_el()->margin_right() +
                                      lbi.get_el()->relative_shift(containing_block_size).x;
                if(end_x < inlines.back().box.x)
                {
                    const pixel_t start_x    = inlines.back().box.x;
                    inlines.back().box.x     = end_x;
                    inlines.back().box.width = start_x - end_x;
                } else
                {
                    inlines.back().box.width = end_x - inlines.back().box.x;
                }
                const size_t box_index = inlines.back().element->add_inline_box_recorded(inlines.back().box);
                m_items[inlines.back().item_index].set_inline_box_index(box_index);
                m_inline_boxes.push_back({inlines.back().element, box_index});
                inlines.pop_back();
            }
        }
    }

    pixel_t end = m_items.back().right();
    for(auto iter = inlines.rbegin(); iter != inlines.rend(); ++iter)
    {
        const bool clone = iter->element->css().get_box_decoration_break() == box_decoration_break_clone;
        if(clone)
        {
            end += iter->element->content_offset_right();
        }
        iter->box.width = end + iter->element->relative_shift(containing_block_size).x - iter->box.x -
                          (clone ? iter->element->margin_right() : 0_px);
        const size_t box_index = iter->element->add_inline_box_recorded(iter->box);
        m_items[iter->item_index].set_inline_box_index(box_index);
        m_inline_boxes.push_back({iter->element, box_index});
    }

    // The continuation boxes of the still open inline elements start the next line, outermost first.
    if(!inlines.empty())
    {
        std::vector<line_box_item> continues;
        continues.reserve(inlines.size());
        for(const auto& open_inline : inlines)
        {
            continues.push_back(lbi_continue(open_inline.element));
        }
        ret_items.insert(ret_items.begin(), std::make_move_iterator(continues.begin()),
                         std::make_move_iterator(continues.end()));
    }

    m_min_width += closing_width;
    return ret_items;
}

std::shared_ptr<litehtml::render_item> litehtml::line_box::get_first_text_part() const
{
    for(const auto& item : m_items)
    {
        if(item.get_type() == line_box_item::type_text_part)
        {
            return item.get_el();
        }
    }
    return nullptr;
}

litehtml::line_box_item* litehtml::line_box::last_text_item()
{
    for(auto iter = m_items.rbegin(); iter != m_items.rend(); ++iter)
    {
        if(iter->get_type() == line_box_item::type_text_part)
        {
            return &*iter;
        }
    }
    return nullptr;
}

const litehtml::line_box_item* litehtml::line_box::last_text_item() const
{
    for(auto iter = m_items.rbegin(); iter != m_items.rend(); ++iter)
    {
        if(iter->get_type() == line_box_item::type_text_part)
        {
            return &*iter;
        }
    }
    return nullptr;
}

std::shared_ptr<litehtml::render_item> litehtml::line_box::get_last_text_part() const
{
    const auto* item = last_text_item();
    return item ? item->get_el() : nullptr;
}

litehtml::pixel_t litehtml::line_box::clone_closing_width() const
{
    if(!m_has_cloned_inlines)
    {
        return 0_px;
    }
    pixel_t width = 0_px;
    for(const auto& item : m_items)
    {
        if(item.get_el()->css().get_box_decoration_break() == box_decoration_break_clone)
        {
            if(is_one_of(item.get_type(), line_box_item::type_inline_start, line_box_item::type_inline_continue))
            {
                width += item.get_el()->content_offset_right();
            } else if(item.get_type() == line_box_item::type_inline_end)
            {
                width -= item.get_el()->content_offset_right();
            }
        }
    }
    return width;
}

bool litehtml::line_box::can_break_before(const line_box_item& item) const
{
    if(item.get_type() != line_box_item::type_text_part)
    {
        return true;
    }
    const auto& cur = item.get_el()->src_el();
    if(!cur->is_inline())
    {
        return true;
    }
    if(cur->is_break())
    {
        return true;
    }
    const auto* last_item = last_text_item();
    if(!last_item)
    {
        return true;
    }
    const auto& last_el   = last_item->get_el();
    const auto& prev      = last_el->src_el();
    const bool  cur_wrap  = item.allows_wrap();
    const bool  prev_wrap = last_item->allows_wrap();
    if(prev->is_break())
    {
        return true;
    }
    if(cur->is_space() || cur->is_white_space())
    {
        return cur_wrap;
    }
    if(prev->is_space() || prev->is_white_space())
    {
        return prev_wrap;
    }
    // Atomic inline boxes offer a break opportunity on both sides.
    if(prev->css().get_display() != display_inline_text || cur->css().get_display() != display_inline_text)
    {
        return prev_wrap && cur_wrap;
    }
    // An inline box with horizontal offsets keeps its legacy break behavior at the boundary.
    for(auto iter = m_items.rbegin(); iter != m_items.rend(); ++iter)
    {
        if(iter->get_type() == line_box_item::type_text_part)
        {
            break;
        }
        if(iter->get_el()->content_offset_left() != 0_px || iter->get_el()->content_offset_right() != 0_px)
        {
            return prev_wrap && cur_wrap;
        }
    }
    // Continuation pieces emitted by split_text for a text run start a soft-wrap
    // opportunity. Adjacent generated-content pieces stay glued.
    if(cur->allows_soft_wrap_before())
    {
        return prev_wrap && cur_wrap;
    }
    return prev_wrap && cur_wrap && has_cjk_text_edge(last_el, item.get_el());
}

bool litehtml::line_box::can_hold(const line_box_item& item) const
{
    if(!item.get_el()->src_el()->is_inline())
    {
        return false;
    }

    if(item.get_type() == line_box_item::type_text_part)
    {
        // force new line on floats clearing
        if(item.get_el()->src_el()->is_break() && item.get_el()->css().get_clear() != clear_none)
        {
            return false;
        }

        auto last_el = get_last_text_part();

        // A line box created for collapsed whitespace has no items yet and was positioned for
        // the whitespace width. Check the first real item against the actual line box width.
        if(!last_el)
        {
            return !m_items.empty() || m_left + m_width + item.width() + clone_closing_width() <= m_right;
        }

        // force new line if the last placed element was line break
        // Skip If the break item is float clearing
        if(last_el && last_el->src_el()->is_break() && last_el->css().get_clear() == clear_none)
        {
            return false;
        }

        // line break should stay in current line box
        if(item.get_el()->src_el()->is_break())
        {
            return true;
        }

        if(item.get_el()->src_el()->css().get_white_space() == white_space_pre_wrap &&
           item.get_el()->src_el()->is_space())
        {
            return true;
        }

        if(m_left + m_width + item.width() + clone_closing_width() > m_right)
        {
            return false;
        }
    }

    return true;
}

bool litehtml::line_box::have_last_space() const
{
    auto last_el = get_last_text_part();
    if(last_el)
    {
        return last_el->src_el()->is_white_space() || last_el->src_el()->is_break();
    }
    return false;
}

bool litehtml::line_box::can_fit_float(pixel_t width) const
{
    pixel_t used = m_width;
    for(auto iter = m_items.rbegin(); iter != m_items.rend(); ++iter)
    {
        if(iter->get_type() == line_box_item::type_text_part && iter->get_el()->src_el()->is_white_space())
        {
            used -= iter->width();
            continue;
        }
        break;
    }

    if(used <= 0_px)
    {
        // A lone float may be wider than its containing block and still starts as high as possible.
        return true;
    }

    const pixel_t available = m_right - m_left - used - clone_closing_width();
    return width <= available;
}

bool litehtml::line_box::has_only_clearing_break() const
{
    return m_items.size() == 1 && m_items.front().get_el()->src_el()->is_break() &&
           m_items.front().get_el()->src_el()->css().get_clear() != clear_none;
}

bool litehtml::line_box::has_content() const
{
    if(has_only_clearing_break())
    {
        return false;
    }
    for(const auto& item : m_items)
    {
        if(item.get_type() == line_box_item::type_text_part && !item.get_el()->skip())
        {
            return true;
        }
    }
    return false;
}

bool litehtml::line_box::is_empty() const
{
    if(m_items.empty())
    {
        return true;
    }
    if(has_only_clearing_break())
    {
        return true;
    }
    for(const auto& el : m_items)
    {
        if(el.get_type() != line_box_item::type_text_part)
        {
            const auto& item = el.get_el();
            // An inline part's width covers the horizontal decoration on this fragment's edge
            // (a non-cloned continuation has zero width, so empty later fragments stay empty).
            if(item->margin_left() != 0_px || item->margin_right() != 0_px || el.width() != 0_px ||
               (item->css().get_box_decoration_break() == box_decoration_break_clone &&
                item->padding_left() + item->padding_right() + item->border_left() + item->border_right() > 0_px))
            {
                return false;
            }
        }
        if(el.get_type() == line_box_item::type_text_part)
        {
            if(!el.get_el()->skip() || el.get_el()->src_el()->is_break())
            {
                return false;
            }
        }
    }
    return true;
}

litehtml::pixel_t litehtml::line_box::baseline() const
{
    return m_baseline;
}

litehtml::pixel_t litehtml::line_box::top_margin() const
{
    return 0_px;
}

litehtml::pixel_t litehtml::line_box::bottom_margin() const
{
    return 0_px;
}

void litehtml::line_box::y_shift(pixel_t shift)
{
    m_top += shift;
    for(auto& el : m_items)
    {
        el.y_shift(shift);
    }
    for(auto& box : m_inline_boxes)
    {
        if(position* inline_box = box.element->inline_box_at(box.index))
        {
            inline_box->y += shift;
        }
    }
}

void litehtml::line_box::shift(pixel_t dx, pixel_t dy)
{
    m_top   += dy;
    m_left  += dx;
    m_right += dx;
    for(auto& item : m_items)
    {
        item.shift(dx, dy);
    }
    for(auto& box : m_inline_boxes)
    {
        if(position* inline_box = box.element->inline_box_at(box.index))
        {
            inline_box->x += dx;
            inline_box->y += dy;
        }
    }
}

std::vector<litehtml::line_box_item> litehtml::line_box::new_width(pixel_t left, pixel_t right)
{
    std::vector<line_box_item> ret_items;
    const pixel_t              add = left - m_left;
    if(add != 0_px)
    {
        m_left       = left;
        m_right      = right;
        m_width      = 0_px;
        size_t first = m_items.size();
        for(size_t i = 1; i < m_items.size(); i++)
        {
            line_box_item& item = m_items[i];
            if(!item.get_el()->skip())
            {
                if(m_left + m_width + item.width() > m_right)
                {
                    first = i;
                    break;
                }
                item.pos().x += add;
                m_width      += item.get_el()->width();
            }
        }
        ret_items.insert(ret_items.end(), std::make_move_iterator(m_items.begin() + first),
                         std::make_move_iterator(m_items.end()));
        m_items.erase(m_items.begin() + first, m_items.end());
        if(m_last_break && *m_last_break >= first)
        {
            m_last_break.reset();
        }
    }
    return ret_items;
}

std::vector<litehtml::line_box_item> litehtml::line_box::take_items_from(size_t index)
{
    std::vector<line_box_item> ret_items;
    if(index >= m_items.size())
    {
        return ret_items;
    }
    for(size_t i = index; i < m_items.size(); ++i)
    {
        m_width -= m_items[i].width();
    }
    ret_items.insert(ret_items.end(), std::make_move_iterator(m_items.begin() + index),
                     std::make_move_iterator(m_items.end()));
    m_items.erase(m_items.begin() + index, m_items.end());
    m_last_break.reset();
    return ret_items;
}
