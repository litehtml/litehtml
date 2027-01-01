#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <string_view>

#include "html.h"
#include "document.h"
#include "document_container.h"
#include "html_microsyntaxes.h"
#include "html_tag.h"
#include "internal.h"
#include "iterators.h"
#include "line_box.h"
#include "num_cvt.h"
#include "render_item.h"
#include "stylesheet.h"
#include "table.h"

namespace litehtml
{
    namespace
    {
        struct inline_outline_rect
        {
            int left;
            int top;
            int right;
            int bottom;
        };

        struct inline_outline_interval
        {
            int left;
            int right;
        };

        std::vector<inline_outline_interval> merge_outline_intervals(std::vector<inline_outline_interval> intervals)
        {
            std::sort(intervals.begin(), intervals.end(),
                      [](const inline_outline_interval& first, const inline_outline_interval& second) {
                          return first.left != second.left ? first.left < second.left : first.right < second.right;
                      });
            std::vector<inline_outline_interval> merged;
            for(const auto& interval : intervals)
            {
                if(interval.right <= interval.left)
                {
                    continue;
                }
                if(merged.empty() || interval.left > merged.back().right)
                {
                    merged.push_back(interval);
                } else if(interval.right > merged.back().right)
                {
                    merged.back().right = interval.right;
                }
            }
            return merged;
        }

        std::vector<inline_outline_interval> subtract_outline_intervals(
            const std::vector<inline_outline_interval>& subject,
            const std::vector<inline_outline_interval>& clip)
        {
            std::vector<inline_outline_interval> result;
            for(const auto& interval : subject)
            {
                int current = interval.left;
                for(const auto& cut : clip)
                {
                    if(cut.right <= current)
                    {
                        continue;
                    }
                    if(cut.left >= interval.right)
                    {
                        break;
                    }
                    if(cut.left > current)
                    {
                        result.push_back({current, std::min(interval.right, cut.left)});
                    }
                    current = std::max(current, cut.right);
                    if(current >= interval.right)
                    {
                        break;
                    }
                }
                if(current < interval.right)
                {
                    result.push_back({current, interval.right});
                }
            }
            return result;
        }
    } // namespace

    litehtml::html_tag::html_tag(const std::shared_ptr<document>& doc) :
        element(doc)
    {
        m_attr_style.m_cascade_scope = cascade_scope_presentational_hints;
    }

    litehtml::html_tag::html_tag(const element::ptr& parent, const std::string& style) :
        element(parent->get_document())
    {
        m_attr_style.m_cascade_scope = cascade_scope_presentational_hints;
        litehtml::style st;
        st.add(style);
        add_style(st);
        this->parent(parent);
        compute_styles();
    }

    bool litehtml::html_tag::appendChild(const element::ptr& el)
    {
        if(el)
        {
            el->parent(shared_from_this());
            m_children.push_back(el);
            return true;
        }
        return false;
    }

    bool litehtml::html_tag::removeChild(const element::ptr& el)
    {
        if(el && el->parent() == shared_from_this())
        {
            el->parent(nullptr);
            m_children.erase(std::remove(m_children.begin(), m_children.end(), el), m_children.end());
            return true;
        }
        return false;
    }

    void litehtml::html_tag::clearRecursive()
    {
        for(auto& el : m_children)
        {
            el->clearRecursive();
            el->parent(nullptr);
        }
        m_children.clear();
    }

    string_id html_tag::id() const
    {
        return m_id;
    }

    string_id html_tag::tag() const
    {
        return m_tag;
    }

    const char* html_tag::get_tagName() const
    {
        return _s(m_tag).c_str();
    }

    void html_tag::set_tagName(const char* tag)
    {
        m_tag = _id(lowcase(tag));
    }

    void html_tag::set_attr(const char* _name, const char* _val)
    {
        if(_name && _val)
        {
            // attribute names in attribute selector are matched ASCII case-insensitively regardless of document mode
            std::string name = lowcase(_name);
            // m_attrs has all attribute values, including class and id, in their original case
            // because in attribute selector values are matched case-sensitively even in quirks mode
            auto attr =
                std::find_if(m_attrs.begin(), m_attrs.end(), [&name](const auto& item) { return item.first == name; });
            if(attr != m_attrs.end())
            {
                attr->second = _val;
            } else
            {
                m_attrs.emplace_back(name, _val);
            }

            if(name == "class")
            {
                std::string val = _val;
                // class names in class selector (.xxx) are matched ASCII case-insensitively in quirks mode
                if(get_document()->mode() == quirks_mode)
                {
                    lcase(val);
                }
                m_str_classes = split_string(val, whitespace, "", "");
                m_classes.clear();
                for(const auto& cls : m_str_classes)
                {
                    m_classes.push_back(_id(cls));
                }
            } else if(name == "id")
            {
                std::string val = _val;
                // ids in id selector (#xxx) are matched ASCII case-insensitively in quirks mode
                if(get_document()->mode() == quirks_mode)
                {
                    lcase(val);
                }
                m_id = _id(val);
            }
        }
    }

    void html_tag::remove_attr(const char* _name)
    {
        if(!_name)
        {
            return;
        }
        std::string name = lowcase(_name);
        m_attrs.erase(
            std::remove_if(m_attrs.begin(), m_attrs.end(), [&name](const auto& item) { return item.first == name; }),
            m_attrs.end());
        if(name == "class")
        {
            m_str_classes.clear();
            m_classes.clear();
        } else if(name == "id")
        {
            m_id = empty_id;
        }
    }

    const char* html_tag::get_attr(const char* name, const char* def) const
    {
        if(name)
        {
            for(const auto& attr : m_attrs)
            {
                if(attr.first == name)
                {
                    return attr.second.c_str();
                }
            }
        }
        return def;
    }

    litehtml::elements_list litehtml::html_tag::select_all(const std::string& selector)
    {
        css_selector sel;
        sel.parse(selector, get_document()->mode());

        return select_all(sel);
    }

    litehtml::elements_list litehtml::html_tag::select_all(const css_selector& selector)
    {
        litehtml::elements_list res;
        select_all(selector, res);
        return res;
    }

    void litehtml::html_tag::select_all(const css_selector& selector, elements_list& res)
    {
        if(select(selector))
        {
            res.push_back(shared_from_this());
        }

        for(auto& el : m_children)
        {
            el->select_all(selector, res);
        }
    }

    litehtml::element::ptr litehtml::html_tag::select_one(const std::string& selector)
    {
        css_selector sel;
        sel.parse(selector, get_document()->mode());

        return select_one(sel);
    }

    litehtml::element::ptr litehtml::html_tag::select_one(const css_selector& selector)
    {
        if(select(selector))
        {
            return shared_from_this();
        }

        for(auto& el : m_children)
        {
            element::ptr res = el->select_one(selector);
            if(res)
            {
                return res;
            }
        }
        return nullptr;
    }

    void litehtml::html_tag::apply_stylesheet(const litehtml::css& stylesheet)
    {
        const auto apply_selection_selector = [this](const css_selector::ptr& sel) {
            bool matched = false;
            if(sel->is_media_valid())
            {
                matched = apply_selection_rule(*sel);
            }
            m_selection_used_styles.emplace_back(sel, matched);
        };

        const auto apply_selector = [this](const css_selector::ptr& sel) {
            uint32_t apply = select(*sel, false);

            if(apply != select_no_match)
            {
                used_selector us(sel, false);

                if(sel->is_media_valid())
                {
                    auto apply_before_after = [&]() {
                        const auto& content_property = sel->m_style->get_property(_content_);
                        bool        content_none =
                            content_property.is<std::string>() && content_property.get<std::string>() == "none";
                        bool create =
                            !content_none && (sel->m_right.m_attrs.size() > 1 || sel->m_right.m_tag != star_id);

                        element::ptr el;
                        if(apply & select_match_with_after)
                        {
                            el = get_element_after(*sel->m_style, create);
                        } else if(apply & select_match_with_before)
                        {
                            el = get_element_before(*sel->m_style, create);
                        } else
                        {
                            return;
                        }
                        if(el)
                        {
                            if(!content_none)
                            {
                                el->add_style(*sel->m_style);
                            } else
                            {
                                el->parent()->removeChild(el);
                            }
                        } else
                        {
                            if(!content_none)
                            {
                                add_style(*sel->m_style);
                            }
                        }
                        us.m_used = true;
                    };

                    if(apply & select_match_with_placeholder)
                    {
                        if(!(apply & select_match_pseudo_class) || select(*sel, true))
                        {
                            apply_placeholder_style(*sel->m_style);
                            us.m_used = true;
                        }
                    } else if(apply & select_match_pseudo_class)
                    {
                        if(select(*sel, true))
                        {
                            if((apply & (select_match_with_after | select_match_with_before)))
                            {
                                apply_before_after();
                            } else
                            {
                                add_style(*sel->m_style);
                                us.m_used = true;
                            }
                        }
                    } else if((apply & (select_match_with_after | select_match_with_before)))
                    {
                        apply_before_after();
                    } else
                    {
                        add_style(*sel->m_style);
                        us.m_used = true;
                    }
                }
                m_used_styles.push_back(std::move(us));
            }
        };

        const selector_lookup& lookup = stylesheet.lookup();
        if(!lookup.built())
        {
            // The stylesheet was not sorted, so there is no lookup to use; fall back to the linear scan.
            for(const auto& sel : stylesheet.selectors())
            {
                // optimization
                const auto& r = sel->m_right;
                if(r.m_tag != star_id && r.m_tag != m_tag)
                {
                    continue;
                }
                if(!r.m_attrs.empty())
                {
                    const auto& attr = r.m_attrs[0];
                    if(attr.type == select_class && !(attr.name in m_classes))
                    {
                        continue;
                    }
                }
                if(has_selection_pseudo_element(r))
                {
                    // Universal ::selection rules are collected once by the document; the scoped ones
                    // (for example p::selection) are kept per element.
                    if(!is_universal_selection_selector(*sel))
                    {
                        apply_selection_selector(sel);
                    }
                    continue;
                }
                apply_selector(sel);
            }
        } else
        {
            const css_selector::vector& selectors = stylesheet.selectors();
            for(const std::uint32_t index : lookup.selection_selectors())
            {
                apply_selection_selector(selectors[index]);
            }

            thread_local selector_lookup::index_vector candidates;
            lookup.candidates(m_tag, m_id, m_classes, m_attrs, candidates);
            for(const std::uint32_t index : candidates)
            {
                apply_selector(selectors[index]);
            }
        }

        for(auto& el : m_children)
        {
            if(el->css().get_display() != display_inline_text)
            {
                el->apply_stylesheet(stylesheet);
            }
        }
    }

    void litehtml::html_tag::get_content_size(size& sz, pixel_t max_width)
    {
        sz.height = 0;
        if(m_css->get_display() == display_block)
        {
            sz.width = max_width;
        } else
        {
            sz.width = 0;
        }
    }

    void litehtml::html_tag::draw(uint_ptr hdc, pixel_t x, pixel_t y, const position* clip, const clipping* clip_chain,
                                  const std::shared_ptr<render_item>& ri)
    {
        position pos  = ri->pos();
        pos.x        += x;
        pos.y        += y;

        draw_background(hdc, x, y, clip, clip_chain, ri);

        if(m_css->get_display() == display_list_item &&
           (m_css->get_list_style_type() != list_style_type_none || m_css->get_list_style_image() != ""))
        {
            clipping marker_clipping;
            clip_chain = ri->make_children_clipping(x, y, clip_chain, marker_clipping);
            draw_list_marker(hdc, pos, clip_chain, ri);
        }
    }

    bool html_tag::get_custom_property(string_id name, css_token_vector& result) const
    {
        if(const property_value* value = m_style.find_property(name))
        {
            if(value->is<invalid>())
            {
                return false;
            }
            if(value->is<css_token_vector>())
            {
                const auto& tokens = value->get<css_token_vector>();
                // The guaranteed-invalid initial value blocks inheritance and selects var()'s fallback.
                if(tokens.size() == 1 && tokens[0].ident() == "initial")
                {
                    return false;
                }
                result = tokens;
                return true;
            }
        }
        if(auto _parent = parent())
        {
            return _parent->get_custom_property(name, result);
        }
        return false;
    }

    css_quotes litehtml::html_tag::get_quotes() const
    {
        if(const property_value* value = m_style.find_property(_quotes_))
        {
            if(value->is<css_quotes>())
            {
                return value->get<css_quotes>();
            }
            if(value->is<initial_value>())
            {
                return {};
            }
            // `inherit`, `unset`, or a declaration that is invalid at computed-value time takes
            // the parent's value.
        }
        if(auto parent_tag = parent())
        {
            return parent_tag->get_quotes();
        }
        return {};
    }

    void litehtml::html_tag::compute_styles(bool recursive)
    {
        const char*   style = get_attr("style");
        document::ptr doc   = get_document();

        if(style)
        {
            // Element-attached styles are sorted after all style rules of the same importance, including the
            // !important declarations of cascade layers.
            litehtml::style inline_style;
            inline_style.m_cascade_scope = cascade_scope_inline;
            inline_style.add(style, "", doc->container(), doc->mode());
            m_style.combine(inline_style);
        }

        m_style.subst_vars(this);
        m_selection_style.subst_vars(this);

        m_css->compute(this, doc);

        const element::ptr el_parent = parent();
        m_in_display_none_subtree =
            m_css->get_display() == display_none || (el_parent && el_parent->is_in_display_none_subtree());

        if(recursive)
        {
            for(const auto& el : m_children)
            {
                el->compute_styles();
            }
        }
    }

    bool litehtml::html_tag::is_white_space() const
    {
        return false;
    }

    int html_tag::select(const css_selector::vector& selector_list, bool apply_pseudo)
    {
        for(const auto& sel : selector_list)
        {
            if(int result = select(*sel, apply_pseudo))
            {
                return result;
            }
        }
        return select_no_match;
    }

    int litehtml::html_tag::select(const std::string& selector)
    {
        css_selector sel;
        sel.parse(selector, get_document()->mode());
        return select(sel, true);
    }

    int litehtml::html_tag::select(const css_selector& selector, bool apply_pseudo)
    {
        int right_res = select(selector.m_right, apply_pseudo);
        if(right_res == select_no_match)
        {
            return select_no_match;
        }
        element::ptr el_parent = parent();
        if(selector.m_left)
        {
            if(!el_parent)
            {
                return select_no_match;
            }
            switch(selector.m_combinator)
            {
            case combinator_descendant:
                {
                    bool         is_pseudo = false;
                    element::ptr res       = find_ancestor(*selector.m_left, apply_pseudo, &is_pseudo);
                    if(!res)
                    {
                        return select_no_match;
                    }
                    if(is_pseudo)
                    {
                        right_res |= select_match_pseudo_class;
                    }
                }
                break;
            case combinator_child:
                {
                    int res = el_parent->select(*selector.m_left, apply_pseudo);
                    if(res == select_no_match)
                    {
                        return select_no_match;
                    }
                    if(right_res != select_match_pseudo_class)
                    {
                        right_res |= res;
                    }
                }
                break;
            case combinator_adjacent_sibling:
                {
                    bool         is_pseudo = false;
                    element::ptr res       = el_parent->find_adjacent_sibling(shared_from_this(), *selector.m_left,
                                                                              apply_pseudo, &is_pseudo);
                    if(!res)
                    {
                        return select_no_match;
                    }
                    if(is_pseudo)
                    {
                        right_res |= select_match_pseudo_class;
                    }
                }
                break;
            case combinator_general_sibling:
                {
                    bool         is_pseudo = false;
                    element::ptr res =
                        el_parent->find_sibling(shared_from_this(), *selector.m_left, apply_pseudo, &is_pseudo);
                    if(!res)
                    {
                        return select_no_match;
                    }
                    if(is_pseudo)
                    {
                        right_res |= select_match_pseudo_class;
                    }
                }
                break;
            default:
                right_res = select_no_match;
            }
        }
        return right_res;
    }

    int litehtml::html_tag::select(const css_element_selector& selector, bool apply_pseudo)
    {
        if(selector.m_tag != star_id && selector.m_tag != m_tag)
        {
            return select_no_match;
        }

        // Generated boxes are not DOM elements and must not match ordinary selectors.
        if(is_one_of(m_tag, __tag_before_, __tag_after_) &&
           std::none_of(selector.m_attrs.begin(), selector.m_attrs.end(),
                        [](const css_attribute_selector& attr) { return attr.type == select_pseudo_element; }))
        {
            return select_no_match;
        }

        int res = select_match;

        for(const auto& attr : selector.m_attrs)
        {
            switch(attr.type)
            {
            case select_class:
                if(!(attr.name in m_classes))
                {
                    return select_no_match;
                }
                break;
            case select_id:
                if(attr.name != m_id)
                {
                    return select_no_match;
                }
                break;
            case select_pseudo_element:
                if(attr.name == _after_)
                {
                    if(selector.m_attrs.size() == 1 && selector.m_tag == star_id && m_tag != __tag_after_)
                    {
                        return select_no_match;
                    }
                    res |= select_match_with_after;
                } else if(attr.name == _before_)
                {
                    if(selector.m_attrs.size() == 1 && selector.m_tag == star_id && m_tag != __tag_before_)
                    {
                        return select_no_match;
                    }
                    res |= select_match_with_before;
                } else if(attr.name == _placeholder_)
                {
                    if(m_tag != _input_ && m_tag != _textarea_)
                    {
                        return select_no_match;
                    }
                    res |= select_match_with_placeholder;
                } else
                {
                    return select_no_match;
                }
                break;
            case select_pseudo_class:
                if(apply_pseudo)
                {
                    if(select_pseudoclass(attr) == select_no_match)
                    {
                        return select_no_match;
                    }
                } else
                {
                    res |= select_match_pseudo_class;
                }
                break;
            case select_attr:
                if(!apply_pseudo && m_tag == _details_ && attr.name == _open_)
                {
                    res |= select_match_pseudo_class;
                } else if(select_attribute(attr) == select_no_match)
                {
                    return select_no_match;
                }
                break;
            default:
                if(select_attribute(attr) == select_no_match)
                {
                    return select_no_match;
                }
            }
        }
        return res;
    }

    int html_tag::select_pseudoclass(const css_attribute_selector& sel)
    {
        element::ptr el_parent = parent();

        switch(sel.name)
        {
        case _only_child_:
            if(!el_parent || !el_parent->is_only_child(shared_from_this(), false))
            {
                return select_no_match;
            }
            break;
        case _only_of_type_:
            if(!el_parent || !el_parent->is_only_child(shared_from_this(), true))
            {
                return select_no_match;
            }
            break;
        case _first_child_:
            if(!el_parent || !el_parent->is_nth_child(shared_from_this(), 0, 1, false))
            {
                return select_no_match;
            }
            break;
        case _first_of_type_:
            if(!el_parent || !el_parent->is_nth_child(shared_from_this(), 0, 1, true))
            {
                return select_no_match;
            }
            break;
        case _last_child_:
            if(!el_parent || !el_parent->is_nth_last_child(shared_from_this(), 0, 1, false))
            {
                return select_no_match;
            }
            break;
        case _last_of_type_:
            if(!el_parent || !el_parent->is_nth_last_child(shared_from_this(), 0, 1, true))
            {
                return select_no_match;
            }
            break;
        case _nth_child_:
        case _nth_of_type_:
        case _nth_last_child_:
        case _nth_last_of_type_:
            {
                if(!el_parent)
                {
                    return select_no_match;
                }

                int num = sel.a;
                int off = sel.b;
                if(!num && !off)
                {
                    return select_no_match;
                }

                switch(sel.name)
                {
                case _nth_child_:
                    if(!el_parent->is_nth_child(shared_from_this(), num, off, false, sel.selector_list))
                    {
                        return select_no_match;
                    }
                    break;
                case _nth_of_type_:
                    if(!el_parent->is_nth_child(shared_from_this(), num, off, true))
                    {
                        return select_no_match;
                    }
                    break;
                case _nth_last_child_:
                    if(!el_parent->is_nth_last_child(shared_from_this(), num, off, false, sel.selector_list))
                    {
                        return select_no_match;
                    }
                    break;
                case _nth_last_of_type_:
                    if(!el_parent->is_nth_last_child(shared_from_this(), num, off, true))
                    {
                        return select_no_match;
                    }
                    break;
                default:
                    break;
                }
            }
            break;
        case _is_:
        case _where_: // :where() matches like :is(), it only differs in specificity
            if(!select(sel.selector_list, true))
            {
                return select_no_match;
            }
            break;
        case _not_:
            if(select(sel.selector_list, true))
            {
                return select_no_match;
            }
            break;
        case _has_:
            {
                std::function<void(const element::ptr&, std::vector<element::ptr>&)> append_descendants;
                append_descendants = [&](const element::ptr& source, std::vector<element::ptr>& result) {
                    for(const auto& child : source->children())
                    {
                        if(child->css().get_display() == display_inline_text)
                        {
                            continue;
                        }
                        result.push_back(child);
                        append_descendants(child, result);
                    }
                };

                auto related_elements = [&](const element::ptr& source, css_combinator combinator) {
                    std::vector<element::ptr> result;
                    if(combinator == combinator_descendant)
                    {
                        append_descendants(source, result);
                    } else if(combinator == combinator_child)
                    {
                        for(const auto& child : source->children())
                        {
                            if(child->css().get_display() != display_inline_text)
                            {
                                result.push_back(child);
                            }
                        }
                    } else if(combinator == combinator_adjacent_sibling || combinator == combinator_general_sibling)
                    {
                        auto sibling_parent = source->parent();
                        if(!sibling_parent)
                        {
                            return result;
                        }

                        bool found_source = false;
                        for(const auto& sibling : sibling_parent->children())
                        {
                            if(sibling->css().get_display() == display_inline_text)
                            {
                                continue;
                            }
                            if(found_source)
                            {
                                result.push_back(sibling);
                                if(combinator == combinator_adjacent_sibling)
                                {
                                    break;
                                }
                            } else if(sibling == source)
                            {
                                found_source = true;
                            }
                        }
                    }
                    return result;
                };

                bool matches = false;
                for(const auto& relative_selector : sel.selector_list)
                {
                    std::vector<const css_selector*>         selector_chain;
                    std::function<void(const css_selector&)> append_selector_chain;
                    append_selector_chain = [&](const css_selector& selector) {
                        if(selector.m_left)
                        {
                            append_selector_chain(*selector.m_left);
                        }
                        selector_chain.push_back(&selector);
                    };
                    append_selector_chain(*relative_selector);

                    std::vector<element::ptr> candidates =
                        related_elements(shared_from_this(), selector_chain.front()->m_combinator);
                    candidates.erase(std::remove_if(candidates.begin(), candidates.end(),
                                                    [&](const element::ptr& el) {
                                                        return el->select(selector_chain.front()->m_right) ==
                                                               select_no_match;
                                                    }),
                                     candidates.end());

                    for(size_t i = 1; i < selector_chain.size() && !candidates.empty(); i++)
                    {
                        std::vector<element::ptr> next_candidates;
                        for(const auto& candidate : candidates)
                        {
                            auto related = related_elements(candidate, selector_chain[i]->m_combinator);
                            for(const auto& related_candidate : related)
                            {
                                if(related_candidate->select(selector_chain[i]->m_right) != select_no_match)
                                {
                                    next_candidates.push_back(related_candidate);
                                }
                            }
                        }
                        candidates = std::move(next_candidates);
                    }

                    if(!candidates.empty())
                    {
                        matches = true;
                        break;
                    }
                }
                if(!matches)
                {
                    return select_no_match;
                }
            }
            break;
        case _lang_:
            if(!get_document()->match_lang(sel.value))
            {
                return select_no_match;
            }
            break;
        case _checked_:
            // Form state: matches either the dynamic pseudo-class (set_pseudo_class)
            // or the checked state of the control.
            if(!(sel.name in m_pseudo_classes) && !is_checked())
            {
                return select_no_match;
            }
            break;
        case _placeholder_shown_:
            // Form state: the control currently displays placeholder text.
            if(!(sel.name in m_pseudo_classes) && !is_placeholder_shown())
            {
                return select_no_match;
            }
            break;
        case _disabled_:
            if(!(sel.name in m_pseudo_classes) && !is_disabled())
            {
                return select_no_match;
            }
            break;
        case _enabled_:
            // https://html.spec.whatwg.org/multipage/semantics-other.html#selector-enabled
            // Only elements that can be "actually disabled" can be enabled, and an element
            // without own or inherited disabled state is enabled.
            if(!(sel.name in m_pseudo_classes) &&
               (!is_one_of(tag(), _button_, _input_, _select_, _textarea_, _optgroup_, _option_, _fieldset_) ||
                is_disabled()))
            {
                return select_no_match;
            }
            break;
        default:
            if(!(sel.name in m_pseudo_classes))
            {
                return select_no_match;
            }
            break;
        }
        return select_match;
    }

    // https://www.w3.org/TR/selectors-4/#attribute-selectors
    int html_tag::select_attribute(const css_attribute_selector& sel) const
    {
        const char* sz_attr_value = get_attr(_s(sel.name).c_str());

        if(!sz_attr_value)
        {
            return select_no_match;
        }

        if(sel.matcher == attribute_exists)
        {
            return select_match;
        }

        // The value is compared in place; copying it here used to allocate for every attribute selector checked on
        // every element. Only a case-insensitive match needs the lowercase copy.
        std::string            lowcase_value;
        std::string_view       attr_value(sz_attr_value);
        const std::string_view expected(sel.value);
        if(sel.caseless_match)
        {
            lowcase_value = lowcase(sz_attr_value);
            attr_value    = lowcase_value;
        }

        switch(sel.matcher)
        {
        case attribute_exists: // handled above
            break;

        case attribute_equals:
            if(attr_value == expected)
            {
                return select_match;
            }
            break;

        case attribute_contains_string: // *=
            if(!expected.empty() && attr_value.find(expected) != std::string_view::npos)
            {
                return select_match;
            }
            break;

        // Attribute value is a whitespace-separated list of words, one of which is exactly sel.value
        case attribute_contains_word: // ~=
            if(!expected.empty() && contains(split_string(std::string(attr_value)), sel.value))
            {
                return select_match;
            }
            break;

        case attribute_starts_with_string: // ^=
            if(!expected.empty() && attr_value.size() >= expected.size() &&
               attr_value.compare(0, expected.size(), expected) == 0)
            {
                return select_match;
            }
            break;

        // Attribute value is either equals sel.value or begins with sel.value immediately followed by "-".
        case attribute_starts_with_string_hyphen: // |=
            // Note: no special treatment for sel.value == ""
            if(attr_value == expected ||
               (attr_value.size() > expected.size() && attr_value.compare(0, expected.size(), expected) == 0 &&
                attr_value[expected.size()] == '-'))
            {
                return select_match;
            }
            break;

        case attribute_ends_with_string: // $=
            if(!expected.empty() && attr_value.size() >= expected.size() &&
               attr_value.compare(attr_value.size() - expected.size(), expected.size(), expected) == 0)
            {
                return select_match;
            }
            break;
        }
        return select_no_match;
    }

    element::ptr html_tag::find_ancestor(const css_selector& selector, bool apply_pseudo, bool* is_pseudo)
    {
        element::ptr el_parent = parent();
        if(!el_parent)
        {
            return nullptr;
        }
        int res = el_parent->select(selector, apply_pseudo);
        if(res != select_no_match)
        {
            if(is_pseudo)
            {
                if(res & select_match_pseudo_class)
                {
                    *is_pseudo = true;
                } else
                {
                    *is_pseudo = false;
                }
            }
            return el_parent;
        }
        return el_parent->find_ancestor(selector, apply_pseudo, is_pseudo);
    }

    void litehtml::html_tag::parse_attributes()
    {
        if(const char* dir = get_attr("dir"))
        {
            const auto value = lowcase(dir);
            if(is_one_of(value, "ltr", "rtl"))
            {
                add_attr_property(_direction_, {css_token(IDENT, value)});
            }
        }
        for(auto& el : m_children)
        {
            el->parse_attributes();
        }
    }

    void litehtml::html_tag::get_text(std::string& text) const
    {
        for(auto& el : m_children)
        {
            el->get_text(text);
        }
    }

    bool litehtml::html_tag::is_body() const
    {
        return false;
    }

    void litehtml::html_tag::set_data(const char* /*data*/) {}

    bool litehtml::html_tag::on_mouse_over()
    {
        bool ret = false;

        element::ptr el = shared_from_this();
        while(el)
        {
            if(el->set_pseudo_class(_hover_, true))
            {
                ret = true;
            }
            el = el->parent();
        }

        return ret;
    }

    bool litehtml::html_tag::on_mouse_leave()
    {
        bool ret = false;

        element::ptr el = shared_from_this();
        while(el)
        {
            if(el->set_pseudo_class(_hover_, false))
            {
                ret = true;
            }
            if(el->set_pseudo_class(_active_, false))
            {
                ret = true;
            }
            el = el->parent();
        }

        return ret;
    }

    bool litehtml::html_tag::on_lbutton_down()
    {
        if(is_inert())
        {
            return false;
        }

        bool ret = false;

        element::ptr el = shared_from_this();
        while(el)
        {
            if(el->set_pseudo_class(_active_, true))
            {
                ret = true;
            }
            el = el->parent();
        }

        return ret;
    }

    bool litehtml::html_tag::on_lbutton_up(bool is_click)
    {
        bool ret = false;

        element::ptr el = shared_from_this();
        while(el)
        {
            if(el->set_pseudo_class(_active_, false))
            {
                ret = true;
            }
            el = el->parent();
        }

        if(is_click)
        {
            on_click();
        }

        return ret;
    }

    void litehtml::html_tag::on_click()
    {
        if(is_inert())
        {
            return;
        }
        if(!is_root())
        {
            if(!get_document()->container()->on_element_click(shared_from_this()))
            {
                element::ptr el_parent = parent();
                if(el_parent)
                {
                    el_parent->on_click();
                }
            }
        }
    }

    bool litehtml::html_tag::can_be_focused() const
    {
        return !is_inert() && tab_index().has_value();
    }

    std::optional<int> litehtml::html_tag::tab_index() const
    {
        const char* tabindex = get_attr("tabindex");
        if(!tabindex)
        {
            return std::nullopt;
        }
        int value = 0;
        if(!html_parse_integer(tabindex, value))
        {
            return std::nullopt;
        }
        return value;
    }

    bool litehtml::html_tag::is_break() const
    {
        return false;
    }

    void litehtml::html_tag::draw_outline(uint_ptr hdc, const position& border_box, const border_radiuses& radius,
                                          bool first, bool last, const clipping* clip_chain) const
    {
        const css_border& outline = m_css->get_outline();
        if(outline.style <= border_style_hidden || outline.width.val() <= 0 || outline.color.alpha == 0)
        {
            return;
        }

        const border  side(outline);
        const pixel_t width  = side.width;
        const pixel_t offset = static_cast<pixel_t>(m_css->get_outline_offset().val());
        const pixel_t grow   = offset + width;

        borders bdr;
        bdr.top    = side;
        bdr.bottom = side;
        if(first)
        {
            bdr.left = side;
        }
        if(last)
        {
            bdr.right = side;
        }

        // draw_borders() paints the sides inside draw_pos, so grow the border box by the outline offset and
        // width to paint the outline in the requested position. The outline follows the border radius.
        const auto grow_radius = [grow](pixel_t value) {
            if(value <= 0_px)
            {
                return value;
            }
            const pixel_t grown = value + grow;
            return grown > 0_px ? grown : 0_px;
        };
        bdr.radius.top_left_x     = grow_radius(radius.top_left_x);
        bdr.radius.top_left_y     = grow_radius(radius.top_left_y);
        bdr.radius.top_right_x    = grow_radius(radius.top_right_x);
        bdr.radius.top_right_y    = grow_radius(radius.top_right_y);
        bdr.radius.bottom_right_x = grow_radius(radius.bottom_right_x);
        bdr.radius.bottom_right_y = grow_radius(radius.bottom_right_y);
        bdr.radius.bottom_left_x  = grow_radius(radius.bottom_left_x);
        bdr.radius.bottom_left_y  = grow_radius(radius.bottom_left_y);

        const pixel_t left        = first ? grow : 0_px;
        const pixel_t right       = last ? grow : 0_px;
        const pixel_t draw_width  = border_box.width + left + right;
        const pixel_t draw_height = border_box.height + grow * 2;
        if(draw_width <= 0_px || draw_height <= 0_px)
        {
            return;
        }
        position draw_pos(border_box.x - left, border_box.y - grow, draw_width, draw_height);
        draw_pos.round();

        get_document()->container()->draw_borders(hdc, bdr, draw_pos, false, clip_chain);
    }

    // The distance an outset shadow can paint outside the border box.
    static pixel_t box_shadow_reach(const box_shadow_vector& shadows)
    {
        pixel_t reach = 0_px;
        for(const auto& shadow : shadows)
        {
            if(shadow.inset)
            {
                continue;
            }
            // Containers paint the blur up to roughly 1.5x the blur radius plus two pixels.
            const pixel_t extent =
                pixel_t(std::fabs(shadow.blur.val()) * 1.5f + 2.f + std::max(0.f, shadow.spread.val())) +
                pixel_t(std::max(std::fabs(shadow.x.val()), std::fabs(shadow.y.val())));
            reach = std::max(reach, extent);
        }
        return reach;
    }

    void litehtml::html_tag::draw_box_shadows(uint_ptr hdc, const position& box, const border_radiuses& radius,
                                              bool inset, const clipping* clip_chain) const
    {
        const auto& shadows = m_css->get_box_shadows();
        // The first shadow in the list is painted on top, so draw the list back to front.
        for(auto it = shadows.rbegin(); it != shadows.rend(); ++it)
        {
            if(it->inset != inset || it->color.alpha == 0)
            {
                continue;
            }
            shadow_paint shadow;
            shadow.x      = pixel_t(it->x.val());
            shadow.y      = pixel_t(it->y.val());
            shadow.blur   = pixel_t(std::max(0.f, it->blur.val()));
            shadow.spread = pixel_t(it->spread.val());
            shadow.color  = it->color;
            shadow.inset  = it->inset;
            get_document()->container()->draw_box_shadow(hdc, box, radius, shadow, clip_chain);
        }
    }

    void litehtml::html_tag::draw_background_box(uint_ptr hdc, const position& border_box_in, bool first, bool last,
                                                 bool inline_box, const position* clip, const clipping* clip_chain,
                                                 const std::shared_ptr<render_item>& ri, const margins& border_widths,
                                                 bool paint_own_borders, const position* part_box,
                                                 const position* sliced_box)
    {
        const background* bg = get_background();

        const pixel_t reach      = box_shadow_reach(m_css->get_box_shadows());
        position      reach_box  = border_box_in;
        reach_box               += margins{reach, reach, reach, reach};
        if(!reach_box.does_intersect(clip))
        {
            return;
        }

        // Paint the unbroken decoration through a fragment-sized window. Only broken edges
        // clip shadows; overflow along the unbroken edges must remain visible.
        position slice_window = border_box_in;
        if(inline_box)
        {
            slice_window += margins{first ? reach : 0_px, last ? reach : 0_px, reach, reach};
        } else
        {
            slice_window += margins{reach, reach, first ? reach : 0_px, last ? reach : 0_px};
        }
        slice_window.round();
        clipping slice_clip(slice_window, {}, clip_chain, true, true, get_document()->paint_transform_depth());
        if(sliced_box)
        {
            clip_chain = &slice_clip;
        }
        if(sliced_box || m_css->get_box_decoration_break() == box_decoration_break_clone)
        {
            first = last = true;
        }

        position box          = sliced_box ? *sliced_box : border_box_in;
        position paint_box    = painted_border_box(box);
        position content_box  = paint_box;
        content_box          -= border_widths;
        content_box          -= ri->get_paddings();

        css_borders bdr;

        // The corners of a split box belong to its first (top) and last (bottom) fragment; the
        // corners of an inline element belong to its first (left) and last (right) box.
        const auto use_left_radius = [&](bool use) {
            if(!use)
            {
                return;
            }
            bdr.radius.top_left_x    = m_css->get_borders().radius.top_left_x;
            bdr.radius.top_left_y    = m_css->get_borders().radius.top_left_y;
            bdr.radius.bottom_left_x = m_css->get_borders().radius.bottom_left_x;
            bdr.radius.bottom_left_y = m_css->get_borders().radius.bottom_left_y;
        };
        const auto use_right_radius = [&](bool use) {
            if(!use)
            {
                return;
            }
            bdr.radius.top_right_x    = m_css->get_borders().radius.top_right_x;
            bdr.radius.top_right_y    = m_css->get_borders().radius.top_right_y;
            bdr.radius.bottom_right_x = m_css->get_borders().radius.bottom_right_x;
            bdr.radius.bottom_right_y = m_css->get_borders().radius.bottom_right_y;
        };
        const auto use_top_radius = [&](bool use) {
            if(!use)
            {
                return;
            }
            bdr.radius.top_left_x  = m_css->get_borders().radius.top_left_x;
            bdr.radius.top_left_y  = m_css->get_borders().radius.top_left_y;
            bdr.radius.top_right_x = m_css->get_borders().radius.top_right_x;
            bdr.radius.top_right_y = m_css->get_borders().radius.top_right_y;
        };
        const auto use_bottom_radius = [&](bool use) {
            if(!use)
            {
                return;
            }
            bdr.radius.bottom_left_x  = m_css->get_borders().radius.bottom_left_x;
            bdr.radius.bottom_left_y  = m_css->get_borders().radius.bottom_left_y;
            bdr.radius.bottom_right_x = m_css->get_borders().radius.bottom_right_x;
            bdr.radius.bottom_right_y = m_css->get_borders().radius.bottom_right_y;
        };

        if(inline_box)
        {
            use_left_radius(first);
            use_right_radius(last);
        } else
        {
            use_top_radius(first);
            use_bottom_radius(last);
        }

        // An inline box repeats its top and bottom borders on every line and an inline element has
        // its left and right borders only on the first and last box. A block box split across
        // columns keeps its left and right borders on every fragment and, with
        // box-decoration-break: slice, its top and bottom borders only on the outer fragments.
        if(!inline_box && ri->paint_borders())
        {
            // In the collapsing border model the table grid resolved the borders of this part.
            const auto to_css_border = [](const border& used) {
                css_border ret;
                ret.width = css_length(used.width.value(), css_units_px);
                ret.style = used.style;
                ret.color = used.color;
                return ret;
            };
            const borders& used = *ri->paint_borders();
            bdr.left            = to_css_border(used.left);
            bdr.right           = to_css_border(used.right);
            if(first)
            {
                bdr.top = to_css_border(used.top);
            }
            if(last)
            {
                bdr.bottom = to_css_border(used.bottom);
            }
        } else if(paint_own_borders)
        {
            if(inline_box)
            {
                bdr.top    = m_css->get_borders().top;
                bdr.bottom = m_css->get_borders().bottom;
            } else
            {
                if(first)
                {
                    bdr.top = m_css->get_borders().top;
                }
                if(last)
                {
                    bdr.bottom = m_css->get_borders().bottom;
                }
            }
            if(first || !inline_box)
            {
                bdr.left = m_css->get_borders().left;
            }
            if(last || !inline_box)
            {
                bdr.right = m_css->get_borders().right;
            }
        }

        position shadow_box = box;
        shadow_box.round();
        border_radiuses shadow_radius = bdr.radius.calc_percents(box.width, box.height);
        draw_box_shadows(hdc, shadow_box, shadow_radius, false, clip_chain);

        if(bg)
        {
            int num_layers = bg->get_layers_number();
            for(int i = num_layers - 1; i >= 0; i--)
            {
                background_layer layer;

                if(!bg->get_layer(i, content_box, this, ri, layer, part_box))
                {
                    continue;
                }

                if(is_root() && (clip != nullptr))
                {
                    layer.clip_box   = *clip;
                    layer.border_box = *clip;
                }

                layer.border_radius = bdr.radius.calc_percents(paint_box.width, paint_box.height);
                if(part_box)
                {
                    // The part's background covers this cell only; a cell that spans outside
                    // the part still shows it (CSS 2.1 17.5.1).
                    layer.clip_box   = paint_box;
                    layer.border_box = paint_box;
                }

                layer.border_box.round();
                layer.clip_box.round();
                layer.origin_box.round();

                bg->draw_layer(hdc, i, layer, get_document()->container(), clip_chain);
            }
        }
        position padding_box  = shadow_box;
        padding_box          -= border_widths;
        padding_box.round();
        border_radiuses inner_radius  = shadow_radius;
        inner_radius                 -= border_widths;
        draw_box_shadows(hdc, padding_box, inner_radius, true, clip_chain);

        if(bdr.is_visible())
        {
            borders b = bdr;
            b.radius  = bdr.radius.calc_percents(paint_box.width, paint_box.height);
            paint_box.round();
            get_document()->container()->draw_borders(hdc, b, paint_box, false, clip_chain);
            box.round();
        }
    }

    void litehtml::html_tag::draw_outline(uint_ptr hdc, pixel_t x, pixel_t y, const position* clip,
                                          const clipping* clip_chain, const std::shared_ptr<render_item>& ri)
    {
        const css_border& outline = m_css->get_outline();
        if(outline.style <= border_style_hidden || outline.width.val() <= 0 || outline.color.alpha == 0)
        {
            return;
        }
        position border_box;
        if(ri->outline_border_box(border_box))
        {
            border_box.x += x;
            border_box.y += y;
        } else if(ri->for_inline_boxes([](const position&, bool, bool) { return false; }))
        {
            draw_inline_outline(hdc, x, y, clip, clip_chain, ri);
            return;
        } else
        {
            const margins border_widths = ri->paint_border_widths();
            border_box = ri->pos();
            border_box.x += x;
            border_box.y += y;
            const pixel_t v_offset = ri->get_draw_vertical_offset();
            border_box.y += v_offset;
            border_box.height -= v_offset;
            border_box.height -= ri->get_draw_vertical_bottom_offset();
            border_box += ri->get_paddings();
            border_box += border_widths;
        }

        if(clip)
        {
            const pixel_t extent = m_css->outline_extent();
            position      reach  = border_box;
            reach.x -= extent;
            reach.y -= extent;
            reach.width += extent * 2_px;
            reach.height += extent * 2_px;
            if(!reach.does_intersect(clip))
            {
                return;
            }
        }

        const auto&             radius_src = m_css->get_borders().radius;
        const position::vector& fragments  = ri->fragment_boxes();
        if(fragments.empty())
        {
            draw_outline(hdc, border_box, radius_src.calc_percents(border_box.width, border_box.height), true, true,
                         clip_chain);
            return;
        }
        const pixel_t origin_x = ri->pos().x + x;
        const pixel_t origin_y = ri->pos().y + y;
        for(size_t i = 0; i < fragments.size(); i++)
        {
            position box = fragments[i];
            box.x += origin_x;
            box.y += origin_y;
            css_border_radius radius;
            if(i == 0)
            {
                radius.top_left_x  = radius_src.top_left_x;
                radius.top_left_y  = radius_src.top_left_y;
                radius.top_right_x = radius_src.top_right_x;
                radius.top_right_y = radius_src.top_right_y;
            }
            if(i + 1 == fragments.size())
            {
                radius.bottom_left_x  = radius_src.bottom_left_x;
                radius.bottom_left_y  = radius_src.bottom_left_y;
                radius.bottom_right_x = radius_src.bottom_right_x;
                radius.bottom_right_y = radius_src.bottom_right_y;
            }
            draw_outline(hdc, box, radius.calc_percents(box.width, box.height), true, true, clip_chain);
        }
    }

    void litehtml::html_tag::draw_inline_outline(uint_ptr hdc, pixel_t x, pixel_t y, const position* clip,
                                                  const clipping* clip_chain,
                                                  const std::shared_ptr<render_item>& ri) const
    {
        const css_border& outline = m_css->get_outline();
        if(outline.style <= border_style_hidden || outline.width.val() <= 0 || outline.color.alpha == 0)
        {
            return;
        }

        const border  side(outline);
        const pixel_t width = side.width;
        const pixel_t offset = static_cast<pixel_t>(m_css->get_outline_offset().val());
        const pixel_t grow = offset + width;
        const auto&   radius_src = m_css->get_borders().radius;

        struct fragment_box
        {
            position box;
            bool     first = false;
            bool     last  = false;
            position outer;
        };

        std::vector<fragment_box> fragments;
        pixel_t min_x = 0_px;
        pixel_t min_y = 0_px;
        pixel_t max_x = 0_px;
        pixel_t max_y = 0_px;
        bool has_reach = false;

        ri->for_inline_boxes([&](const position& box_, bool first, bool last) {
            position box = box_;
            box.x += x;
            box.y += y;
            position outer(box.x - grow, box.y - grow, box.width + grow * 2_px, box.height + grow * 2_px);
            if(outer.width <= 0_px || outer.height <= 0_px)
            {
                return true;
            }
            outer.round();
            const pixel_t right = outer.x + outer.width;
            const pixel_t bottom = outer.y + outer.height;
            if(!has_reach)
            {
                min_x = outer.x;
                min_y = outer.y;
                max_x = right;
                max_y = bottom;
                has_reach = true;
            } else
            {
                min_x = std::min(min_x, outer.x);
                min_y = std::min(min_y, outer.y);
                max_x = std::max(max_x, right);
                max_y = std::max(max_y, bottom);
            }
            fragments.push_back({box, first, last, outer});
            return true;
        });

        if(fragments.empty())
        {
            return;
        }

        if(clip)
        {
            const pixel_t extent = m_css->outline_extent();
            position      reach(min_x, min_y, max_x - min_x, max_y - min_y);
            if(extent > 0_px)
            {
                reach.x -= extent;
                reach.y -= extent;
                reach.width += extent * 2_px;
                reach.height += extent * 2_px;
            }
            if(!reach.does_intersect(clip))
            {
                return;
            }
        }

        if(fragments.size() == 1)
        {
            const fragment_box& fragment = fragments.front();
            css_border_radius  radius;
            if(fragment.first)
            {
                radius.top_left_x    = radius_src.top_left_x;
                radius.top_left_y    = radius_src.top_left_y;
                radius.bottom_left_x = radius_src.bottom_left_x;
                radius.bottom_left_y = radius_src.bottom_left_y;
            }
            if(fragment.last)
            {
                radius.top_right_x    = radius_src.top_right_x;
                radius.top_right_y    = radius_src.top_right_y;
                radius.bottom_right_x = radius_src.bottom_right_x;
                radius.bottom_right_y = radius_src.bottom_right_y;
            }
            draw_outline(hdc, fragment.box, radius.calc_percents(fragment.box.width, fragment.box.height),
                         fragment.first, fragment.last, clip_chain);
            return;
        }

        const auto to_edge = [](pixel_t value) {
            return static_cast<int>(std::lround(value.value()));
        };
        const int outline_width = std::max(1, to_edge(width));

        std::vector<inline_outline_rect> outer_rects;
        std::vector<inline_outline_rect> inner_rects;
        outer_rects.reserve(fragments.size());
        inner_rects.reserve(fragments.size());
        std::vector<int> ys;
        ys.reserve(fragments.size() * 4);

        for(const auto& fragment : fragments)
        {
            inline_outline_rect outer{to_edge(fragment.outer.x), to_edge(fragment.outer.y),
                                      to_edge(fragment.outer.x + fragment.outer.width),
                                      to_edge(fragment.outer.y + fragment.outer.height)};
            if(outer.right <= outer.left || outer.bottom <= outer.top)
            {
                continue;
            }
            outer_rects.push_back(outer);
            ys.push_back(outer.top);
            ys.push_back(outer.bottom);

            inline_outline_rect inner{outer.left + outline_width, outer.top + outline_width,
                                      outer.right - outline_width, outer.bottom - outline_width};
            if(inner.right > inner.left && inner.bottom > inner.top)
            {
                inner_rects.push_back(inner);
                ys.push_back(inner.top);
                ys.push_back(inner.bottom);
            }
        }

        if(outer_rects.empty())
        {
            return;
        }

        std::sort(ys.begin(), ys.end());
        ys.erase(std::unique(ys.begin(), ys.end()), ys.end());

        std::vector<inline_outline_rect> bands;
        std::map<std::pair<int, int>, size_t> active_bands;

        for(size_t i = 0; i + 1 < ys.size(); i++)
        {
            const int y0 = ys[i];
            const int y1 = ys[i + 1];
            if(y1 <= y0)
            {
                continue;
            }
            const auto collect_runs = [y0, y1](const std::vector<inline_outline_rect>& rects) {
                std::vector<inline_outline_interval> intervals;
                for(const auto& rect : rects)
                {
                    if(rect.top <= y0 && rect.bottom >= y1)
                    {
                        intervals.push_back({rect.left, rect.right});
                    }
                }
                return merge_outline_intervals(std::move(intervals));
            };

            const auto outer_runs = collect_runs(outer_rects);
            if(outer_runs.empty())
            {
                continue;
            }
            const auto inner_runs = collect_runs(inner_rects);
            const auto band_runs  = subtract_outline_intervals(outer_runs, inner_runs);
            for(const auto& run : band_runs)
            {
                const auto key = std::make_pair(run.left, run.right);
                auto       it  = active_bands.find(key);
                if(it != active_bands.end() && bands[it->second].bottom == y0)
                {
                    bands[it->second].bottom = y1;
                } else
                {
                    active_bands[key] = bands.size();
                    bands.push_back({run.left, y0, run.right, y1});
                }
            }
        }

        for(const auto& band : bands)
        {
            const int w = band.right - band.left;
            const int h = band.bottom - band.top;
            if(w <= 0 || h <= 0)
            {
                continue;
            }
            borders bdr;
            if(h <= w)
            {
                bdr.top        = side;
                bdr.top.width  = pixel_t(h);
            } else
            {
                bdr.left       = side;
                bdr.left.width = pixel_t(w);
            }
            position draw_pos(pixel_t(band.left), pixel_t(band.top), pixel_t(w), pixel_t(h));
            get_document()->container()->draw_borders(hdc, bdr, draw_pos, false, clip_chain);
        }
    }

    void litehtml::html_tag::draw_background(uint_ptr hdc, pixel_t x, pixel_t y, const position* clip,
                                             const clipping* clip_chain, const std::shared_ptr<render_item>& ri)
    {
        // In the collapsing border model the borders of the internal table boxes are resolved and
        // painted by the table grid, and the table's own border is replaced by the outer collapsed
        // ones (CSS 2.1 17.6.2).
        const bool paint_own_borders =
            m_css->get_border_collapse() != border_collapse_collapse ||
            !(is_one_of(m_css->get_display(), display_table_row, display_table_row_group, display_table_header_group,
                        display_table_footer_group, display_table_column, display_table_column_group) ||
              (is_one_of(m_css->get_display(), display_table, display_inline_table) && ri->paints_collapsed_borders()));

        // A table cell is laid out with its own borders but paints the collapsed ones, which form
        // the border box it is drawn in.
        const margins border_widths = ri->paint_border_widths();

        // A table part (column group, column, row group or row) positions its background in the
        // part's own box and paints it only over the cells it belongs to (CSS 2.1 17.5.1).
        position   part_box;
        const bool has_part_box = ri->background_origin_box(part_box);
        if(has_part_box)
        {
            part_box.x += x;
            part_box.y += y;
        }

        pixel_t    inline_width = 0_px;
        size_t     inline_count = 0;
        const bool slice_inline = m_css->get_display() == display_inline && !has_part_box &&
                                  m_css->get_box_decoration_break() == box_decoration_break_slice;
        if(slice_inline)
        {
            ri->for_inline_boxes([&](const position& box, bool, bool) {
                inline_width += box.width;
                ++inline_count;
                return true;
            });
        }
        pixel_t inline_offset    = 0_px;
        auto    inline_processed = ri->for_inline_boxes([&](const position& box_, bool first, bool last) {
            position box       = box_;
            box.x             += x;
            box.y             += y;
            position unbroken  = box;
            unbroken.x        -= inline_offset;
            unbroken.width     = inline_width;
            inline_offset     += box.width;
            draw_background_box(hdc, box, first, last, /*inline_box=*/true, clip, clip_chain, ri, border_widths,
                                paint_own_borders, has_part_box ? &part_box : nullptr,
                                slice_inline && inline_count > 1 ? &unbroken : nullptr);
            return true;
        });

        if(!inline_processed)
        {
            position border_box  = ri->pos();
            border_box.x        += x;
            border_box.y        += y;

            // Table captions sit outside the table box; the table's own box is painted below the
            // top captions and above the bottom ones (CSS 2.1 17.4).
            const pixel_t v_offset  = ri->get_draw_vertical_offset();
            border_box.y           += v_offset;
            border_box.height      -= v_offset;
            border_box.height      -= ri->get_draw_vertical_bottom_offset();
            border_box             += ri->get_paddings();
            border_box             += border_widths;

            const position::vector& fragments = ri->fragment_boxes();
            if(fragments.empty())
            {
                draw_background_box(hdc, border_box, true, true, /*inline_box=*/false, clip, clip_chain, ri,
                                    border_widths, paint_own_borders, has_part_box ? &part_box : nullptr);
            } else
            {
                // A box split across columns is painted once per fragment.
                const pixel_t origin_x     = ri->pos().x + x;
                const pixel_t origin_y     = ri->pos().y + y;
                pixel_t       total_height = 0_px;
                for(const auto& fragment : fragments)
                {
                    total_height += fragment.height;
                }
                pixel_t offset = 0_px;
                for(size_t i = 0; i < fragments.size(); i++)
                {
                    position box       = fragments[i];
                    box.x             += origin_x;
                    box.y             += origin_y;
                    position unbroken  = box;
                    unbroken.y        -= offset;
                    unbroken.height    = total_height;
                    offset            += box.height;
                    draw_background_box(
                        hdc, box, i == 0, i + 1 == fragments.size(), /*inline_box=*/false, clip, clip_chain, ri,
                        border_widths, paint_own_borders, has_part_box ? &part_box : nullptr,
                        !has_part_box && m_css->get_box_decoration_break() == box_decoration_break_slice ? &unbroken
                                                                                                         : nullptr);
                }
            }

            // Column rules are painted above the background of the multi-column container and
            // below its content. https://drafts.csswg.org/css-multicol-1/#column-gap
            if(const position::vector* rules = ri->column_rule_boxes())
            {
                const css_border& rule = m_css->get_column_rule();
                if(!rules->empty() && rule.style > border_style_hidden && rule.width.val() > 0 && rule.color.alpha != 0)
                {
                    borders rule_borders;
                    rule_borders.left = border(rule);
                    for(const auto& rule_box : *rules)
                    {
                        position box  = rule_box;
                        box.x        += ri->pos().x + x;
                        box.y        += ri->pos().y + y;
                        get_document()->container()->draw_borders(hdc, rule_borders, box, false, clip_chain);
                    }
                }
            }
        }
    }

    // Paints only one per-line fragment of an inline box, so an inline formatting context can
    // paint fragments in line-box order (CSS 2.1 E.2 step 7.2).
    void litehtml::html_tag::draw_inline_box_background(uint_ptr hdc, size_t box_index, pixel_t x, pixel_t y,
                                                          const position* clip, const clipping* clip_chain,
                                                          const std::shared_ptr<render_item>& ri)
    {
        const bool paint_own_borders =
            m_css->get_border_collapse() != border_collapse_collapse ||
            !(is_one_of(m_css->get_display(), display_table_row, display_table_row_group, display_table_header_group,
                        display_table_footer_group, display_table_column, display_table_column_group) ||
              (is_one_of(m_css->get_display(), display_table, display_inline_table) && ri->paints_collapsed_borders()));

        const margins border_widths = ri->paint_border_widths();
        position      part_box;
        const bool    has_part_box = ri->background_origin_box(part_box);
        if(has_part_box)
        {
            part_box.x += x;
            part_box.y += y;
        }

        pixel_t inline_width = 0_px;
        size_t  inline_count = 0;
        const bool slice_inline = m_css->get_display() == display_inline && !has_part_box &&
                                  m_css->get_box_decoration_break() == box_decoration_break_slice;
        if(slice_inline)
        {
            ri->for_inline_boxes([&](const position& box, bool, bool) {
                inline_width += box.width;
                ++inline_count;
                return true;
            });
        }

        pixel_t inline_offset = 0_px;
        size_t  current       = 0;
        ri->for_inline_boxes([&](const position& box_, bool first, bool last) {
            if(current == box_index)
            {
                position box = box_;
                box.x        += x;
                box.y        += y;
                position unbroken = box;
                unbroken.x        -= inline_offset;
                unbroken.width     = inline_width;
                draw_background_box(hdc, box, first, last, /*inline_box=*/true, clip, clip_chain, ri, border_widths,
                                    paint_own_borders, has_part_box ? &part_box : nullptr,
                                    slice_inline && inline_count > 1 ? &unbroken : nullptr);
                return false;
            }
            inline_offset += box_.width;
            ++current;
            return true;
        });
    }

    bool litehtml::html_tag::set_pseudo_class(string_id cls, bool add)
    {
        bool ret = false;
        if(add)
        {
            if(std::find(m_pseudo_classes.begin(), m_pseudo_classes.end(), cls) == m_pseudo_classes.end())
            {
                m_pseudo_classes.push_back(cls);
                ret = true;
            }
        } else
        {
            auto pi = std::find(m_pseudo_classes.begin(), m_pseudo_classes.end(), cls);
            if(pi != m_pseudo_classes.end())
            {
                m_pseudo_classes.erase(pi);
                ret = true;
            }
        }
        return ret;
    }

    bool litehtml::html_tag::set_class(const char* pclass, bool add)
    {
        string_vector classes;
        bool          changed = false;

        split_string(pclass, classes, " ");

        if(add)
        {
            for(auto& _class : classes)
            {
                if(std::find(m_str_classes.begin(), m_str_classes.end(), _class) == m_str_classes.end())
                {
                    m_str_classes.push_back(std::move(_class));
                    changed = true;
                }
            }
        } else
        {
            for(const auto& _class : classes)
            {
                auto end = std::remove(m_str_classes.begin(), m_str_classes.end(), _class);

                if(end != m_str_classes.end())
                {
                    m_str_classes.erase(end, m_str_classes.end());
                    changed = true;
                }
            }
        }

        if(changed)
        {
            std::string class_string;
            join_string(class_string, m_str_classes, " ");
            set_attr("class", class_string.c_str());

            return true;
        }
        return false;
    }

    bool litehtml::html_tag::is_replaced() const
    {
        return false;
    }

    void litehtml::html_tag::draw_list_marker(uint_ptr hdc, const position& pos, const clipping* clip_chain,
                                              const std::shared_ptr<render_item>& ri)
    {
        list_marker lm;

        size img_size;
        lm.image_id = css().get_list_style_image_id();
        if(lm.image_id)
        {
            get_document()->container()->get_image_size(*lm.image_id, img_size);
        }

        pixel_t ln_height = css().line_height().computed_value;
        pixel_t sz_font   = css().get_font_size();
        lm.pos.x          = pos.x;
        lm.pos.width      = sz_font / 3_px;
        lm.color          = css().get_color();
        lm.marker_type    = css().get_list_style_type();
        lm.font           = css().get_font();

        if(css().get_list_style_type() >= list_style_type_armenian)
        {
            auto li_baseline = pos.y + ri->get_first_baseline() - ri->content_offset_top();
            lm.pos.y         = li_baseline - css().get_font_metrics().ascent;
            lm.pos.height    = css().get_font_metrics().height;

            lm.index = atoi(get_attr("list_index", "0"));
        } else
        {
            lm.pos.height = sz_font / 3_px;
            lm.pos.y      = pos.y + ln_height / 2_px - lm.pos.height / 2_px;
            lm.index      = -1;
        }

        if(img_size.width != 0_px && img_size.height != 0_px)
        {
            if(lm.pos.y + img_size.height > pos.y + pos.height)
            {
                lm.pos.y = pos.y + pos.height - img_size.height;
            }
            if(img_size.width > lm.pos.width)
            {
                lm.pos.x -= img_size.width - lm.pos.width;
            }

            lm.pos.width  = img_size.width;
            lm.pos.height = img_size.height;
        }

        const bool outside = m_css->get_list_style_position() == list_style_position_outside;
        if(outside)
        {
            if(m_css->get_list_style_type() >= list_style_type_armenian)
            {
                if(lm.font)
                {
                    auto tw_space = get_document()->container()->text_width(" ", lm.font);
                    lm.pos.x      = pos.x - tw_space * 2_px;
                    lm.pos.width  = tw_space;
                } else
                {
                    lm.pos.width = 0;
                }
            } else
            {
                lm.pos.x -= sz_font;
            }

            // The marker is placed outside the principal block box (border box), so the item's own
            // left padding and border must not shift it into the content area.
            lm.pos.x -= ri->get_paddings().left + ri->get_borders().left;
        }

        const bool rtl = m_css->get_direction() == css_direction_rtl;
        if(rtl)
        {
            // Marker boxes are laid out from the inline-start edge: outside markers against the
            // border box and inside markers against the content box. Mirror the finished box for
            // RTL so the same distance is measured from the right edge.
            pixel_t frame_left  = pos.x;
            pixel_t frame_right = pos.right();
            if(outside)
            {
                frame_left  -= ri->get_paddings().left + ri->get_borders().left;
                frame_right += ri->get_paddings().right + ri->get_borders().right;
            }
            lm.pos.x = frame_left + frame_right - lm.pos.x - lm.pos.width;
        }

        if(m_css->get_list_style_type() >= list_style_type_armenian)
        {
            auto marker_text = get_list_marker_text(lm.index);
            if(marker_text.empty())
            {
                get_document()->container()->draw_list_marker(hdc, lm, clip_chain);
            } else
            {
                if(lm.font)
                {
                    marker_text   += '.';
                    auto tw        = get_document()->container()->text_width(marker_text.c_str(), lm.font);
                    auto text_pos  = lm.pos;
                    // An inside marker is the first inline box, aligned to the content box's
                    // inline-start edge; an outside marker keeps its gap to the principal box.
                    if(outside)
                    {
                        if(!rtl)
                        {
                            text_pos.move_to(text_pos.right() - tw, text_pos.y);
                        }
                    } else if(rtl)
                    {
                        text_pos.move_to(pos.right() - tw, text_pos.y);
                    } else
                    {
                        text_pos.move_to(pos.x, text_pos.y);
                    }
                    text_pos.width = tw;
                    text_pos.round();
                    draw_text_opt opt;
                    opt.font      = lm.font;
                    opt.color     = lm.color;
                    opt.pos       = text_pos;
                    opt.clip      = clip_chain;
                    // The trailing dot is a neutral character, so the marker text must be shaped with
                    // the item's direction: RTL renders "1." as ".1".
                    opt.direction = m_css->get_direction();
                    get_document()->container()->draw_text(hdc, marker_text.c_str(), opt);
                }
            }
        } else
        {
            get_document()->container()->draw_list_marker(hdc, lm, clip_chain);
        }
    }

    std::string litehtml::html_tag::get_list_marker_text(int index)
    {
        switch(m_css->get_list_style_type())
        {
        case litehtml::list_style_type_decimal:
            return std::to_string(index);
        case litehtml::list_style_type_decimal_leading_zero:
            {
                auto txt = std::to_string(index);
                if(txt.length() == 1)
                {
                    txt = "0" + txt;
                }
                return txt;
            }
        case litehtml::list_style_type_lower_latin:
        case litehtml::list_style_type_lower_alpha:
            return num_cvt::to_latin_lower(index);
        case litehtml::list_style_type_lower_greek:
            return num_cvt::to_greek_lower(index);
        case litehtml::list_style_type_upper_alpha:
        case litehtml::list_style_type_upper_latin:
            return num_cvt::to_latin_upper(index);
        case litehtml::list_style_type_lower_roman:
            return num_cvt::to_roman_lower(index);
        case litehtml::list_style_type_upper_roman:
            return num_cvt::to_roman_upper(index);
        default:
            return "";
            //	case litehtml::list_style_type_armenian:
            //	case litehtml::list_style_type_georgian:
            //	case litehtml::list_style_type_hebrew:
            //	case litehtml::list_style_type_hiragana:
            //	case litehtml::list_style_type_hiragana_iroha:
            //	case litehtml::list_style_type_katakana:
            //	case litehtml::list_style_type_katakana_iroha:
            //  case litehtml::list_style_type_none:
            //  case litehtml::list_style_type_circle:
            //  case litehtml::list_style_type_disc:
            //  case litehtml::list_style_type_square:
            //  case litehtml::list_style_type_cjk_ideographic:
            //      break;
        }
    }

    bool html_tag::is_nth_child(const element::ptr& el, int num, int off, bool of_type,
                                const css_selector::vector& selector_list) const
    {
        int idx = 1;
        for(const auto& child : m_children)
        {
            if(child->css().get_display() != display_inline_text &&
               !is_one_of(child->tag(), __tag_before_, __tag_after_))
            {
                if((!of_type && selector_list.empty()) || (of_type && child->tag() == el->tag()) ||
                   child->select(selector_list))
                {
                    if(el == child)
                    {
                        if(num != 0)
                        {
                            if((idx - off) * num >= 0 && (idx - off) % num == 0)
                            {
                                return true;
                            }

                        } else if(idx == off)
                        {
                            return true;
                        }
                        return false;
                    }
                    idx++;
                }
                if(el == child)
                {
                    break;
                }
            }
        }
        return false;
    }

    bool html_tag::is_nth_last_child(const element::ptr& el, int num, int off, bool of_type,
                                     const css_selector::vector& selector_list) const
    {
        int idx = 1;
        for(auto child = m_children.rbegin(); child != m_children.rend(); child++)
        {
            if((*child)->css().get_display() != display_inline_text &&
               !is_one_of((*child)->tag(), __tag_before_, __tag_after_))
            {
                if((!of_type && selector_list.empty()) || (of_type && (*child)->tag() == el->tag()) ||
                   (*child)->select(selector_list))
                {
                    if(el == (*child))
                    {
                        if(num != 0)
                        {
                            if((idx - off) * num >= 0 && (idx - off) % num == 0)
                            {
                                return true;
                            }

                        } else if(idx == off)
                        {
                            return true;
                        }
                        return false;
                    }
                    idx++;
                }
                if(el == (*child))
                {
                    break;
                }
            }
        }
        return false;
    }

    litehtml::element::ptr litehtml::html_tag::find_adjacent_sibling(const element::ptr& el,
                                                                     const css_selector& selector,
                                                                     bool                apply_pseudo /*= true*/,
                                                                     bool*               is_pseudo /*= 0*/)
    {
        element::ptr ret;
        for(auto& e : m_children)
        {
            if(e->css().get_display() != display_inline_text)
            {
                if(e == el)
                {
                    if(ret)
                    {
                        int res = ret->select(selector, apply_pseudo);
                        if(res != select_no_match)
                        {
                            if(is_pseudo)
                            {
                                if(res & select_match_pseudo_class)
                                {
                                    *is_pseudo = true;
                                } else
                                {
                                    *is_pseudo = false;
                                }
                            }
                            return ret;
                        }
                    }
                    return nullptr;
                }
                ret = e;
            }
        }
        return nullptr;
    }

    litehtml::element::ptr litehtml::html_tag::find_sibling(const element::ptr& el, const css_selector& selector,
                                                            bool apply_pseudo /*= true*/, bool* is_pseudo /*= 0*/)
    {
        element::ptr ret = nullptr;
        for(auto& e : m_children)
        {
            if(e->css().get_display() != display_inline_text)
            {
                if(e == el)
                {
                    return ret;
                }
                if(!ret)
                {
                    int res = e->select(selector, apply_pseudo);
                    if(res != select_no_match)
                    {
                        if(is_pseudo)
                        {
                            if(res & select_match_pseudo_class)
                            {
                                *is_pseudo = true;
                            } else
                            {
                                *is_pseudo = false;
                            }
                        }
                        ret = e;
                    }
                }
            }
        }
        return nullptr;
    }

    bool litehtml::html_tag::is_only_child(const element::ptr& el, bool of_type) const
    {
        int child_count = 0;
        for(const auto& child : m_children)
        {
            if(child->css().get_display() != display_inline_text &&
               !is_one_of(child->tag(), __tag_before_, __tag_after_))
            {
                if(!of_type || (of_type && el->tag() == child->tag()))
                {
                    child_count++;
                }
                if(child_count > 1)
                {
                    break;
                }
            }
        }
        return child_count <= 1;
    }

    litehtml::element::ptr litehtml::html_tag::get_element_before(const style& style, bool create)
    {
        if(!m_children.empty())
        {
            if(m_children.front()->tag() == __tag_before_)
            {
                return m_children.front();
            }
        }
        if(create)
        {
            return add_pseudo_before(style);
        }
        return nullptr;
    }

    litehtml::element::ptr litehtml::html_tag::get_element_after(const style& style, bool create)
    {
        if(!m_children.empty())
        {
            if(m_children.back()->tag() == __tag_after_)
            {
                return m_children.back();
            }
        }
        if(create)
        {
            return add_pseudo_after(style);
        }
        return nullptr;
    }

    void litehtml::html_tag::handle_counter_properties()
    {
        const auto& reset_property = m_style.get_property(_counter_reset_);
        if(reset_property.is<string_vector>())
        {
            auto reset_function = [&](const string_id& name_id, const int value) { reset_counter(name_id, value); };
            parse_counter_tokens(reset_property.get<string_vector>(), 0, reset_function);
            return;
        }

        const auto& inc_property = m_style.get_property(_counter_increment_);
        if(inc_property.is<string_vector>())
        {
            auto inc_function = [&](const string_id& name_id, const int value) { increment_counter(name_id, value); };
            parse_counter_tokens(inc_property.get<string_vector>(), 1, inc_function);
            return;
        }
    }

    void litehtml::html_tag::add_style(const style& style)
    {
        m_style.combine(style);
        handle_counter_properties();
    }

    bool litehtml::html_tag::apply_selection_rule(const css_selector& selector)
    {
        css_selector stripped = selector_without_selection_pseudo_element(selector);
        if(select(stripped, true) == select_no_match)
        {
            return false;
        }
        m_selection_style.combine(*selector.m_style, is_selection_property);
        return true;
    }

    const litehtml::style* litehtml::html_tag::get_selection_style() const
    {
        return m_selection_style.empty() ? nullptr : &m_selection_style;
    }

    void litehtml::html_tag::apply_placeholder_style(const style& /*style*/) {}

    void litehtml::html_tag::refresh_styles(bool recursive)
    {
        for(auto& el : m_children)
        {
            if(recursive && el->css().get_display() != display_inline_text)
            {
                el->refresh_styles();
            }
        }

        m_style.clear();
        m_selection_style.clear();

        // Presentational hints must be applied after the UA rules and before the author rules, the
        // same position they had when parse_attributes() ran.
        bool       hints_applied = m_attr_style.empty();
        const auto apply_hints   = [this, &hints_applied]() {
            if(!hints_applied)
            {
                m_style.combine(m_attr_style);
                hints_applied = true;
            }
        };

        size_t used_index = 0;
        for(auto& usel : m_used_styles)
        {
            if(!hints_applied && used_index == m_attr_style_position)
            {
                apply_hints();
            }
            ++used_index;

            usel.m_used = false;

            if(usel.m_selector->is_media_valid())
            {
                int apply = select(*usel.m_selector, false);

                if(apply != select_no_match)
                {
                    if(apply & select_match_with_placeholder)
                    {
                        if(!(apply & select_match_pseudo_class) || select(*usel.m_selector, true))
                        {
                            apply_placeholder_style(*usel.m_selector->m_style);
                            usel.m_used = true;
                        }
                    } else if(apply & select_match_pseudo_class)
                    {
                        if(select(*usel.m_selector, true))
                        {
                            if(apply & select_match_with_after)
                            {
                                element::ptr el = get_element_after(*usel.m_selector->m_style, false);
                                if(el)
                                {
                                    el->add_style(*usel.m_selector->m_style);
                                }
                                usel.m_used = true;
                            } else if(apply & select_match_with_before)
                            {
                                element::ptr el = get_element_before(*usel.m_selector->m_style, false);
                                if(el)
                                {
                                    el->add_style(*usel.m_selector->m_style);
                                }
                                usel.m_used = true;
                            } else
                            {
                                add_style(*usel.m_selector->m_style);
                                usel.m_used = true;
                            }
                        }
                    } else if(apply & select_match_with_after)
                    {
                        element::ptr el = get_element_after(*usel.m_selector->m_style, false);
                        if(el)
                        {
                            el->add_style(*usel.m_selector->m_style);
                        }
                        usel.m_used = true;
                    } else if(apply & select_match_with_before)
                    {
                        element::ptr el = get_element_before(*usel.m_selector->m_style, false);
                        if(el)
                        {
                            el->add_style(*usel.m_selector->m_style);
                        }
                        usel.m_used = true;
                    } else
                    {
                        add_style(*usel.m_selector->m_style);
                        usel.m_used = true;
                    }
                }
            }
        }

        apply_hints();

        for(auto& usel : m_selection_used_styles)
        {
            usel.m_used = false;
            if(usel.m_selector->is_media_valid() && apply_selection_rule(*usel.m_selector))
            {
                usel.m_used = true;
            }
        }
    }

    const litehtml::background* litehtml::html_tag::get_background(bool own_only)
    {
        if(own_only)
        {
            // return own background with check for empty one
            if(m_css->get_bg().is_empty())
            {
                return nullptr;
            }
            return &m_css->get_bg();
        }

        if(m_css->get_bg().is_empty())
        {
            // if this is root element (<html>) try to get background from body
            if(is_root())
            {
                for(const auto& el : m_children)
                {
                    if(el->is_body() && !is_one_of(el->css().get_display(), display_none, display_contents))
                    {
                        // return own body background
                        return el->get_background(true);
                    }
                }
            }
            return nullptr;
        }

        if(is_body())
        {
            element::ptr el_parent = parent();
            if(el_parent)
            {
                if(!el_parent->get_background(true))
                {
                    // parent of body will draw background for body
                    return nullptr;
                }
            }
        }

        return &m_css->get_bg();
    }

    std::string html_tag::dump_get_name()
    {
        if(m_tag == empty_id)
        {
            return "anon [html_tag]";
        }
        return _s(m_tag) + " [html_tag]";
    }

    // https://html.spec.whatwg.org/multipage/rendering.html#maps-to-the-pixel-length-property
    void html_tag::add_attr_property(string_id prop_name, const css_token_vector& tokens)
    {
        if(m_attr_style.empty())
        {
            m_attr_style_position = m_used_styles.size();
        }
        m_attr_style.add_property(prop_name, tokens);
        // Keep the hint in the current style as well; refresh_styles() rebuilds m_style and
        // re-applies the hint at m_attr_style_position.
        m_style.add_property(prop_name, tokens);
    }

    void html_tag::map_to_pixel_length_property(string_id prop_name, const std::string& attr_value)
    {
        int n;
        if(html_parse_non_negative_integer(attr_value, n))
        {
            css_token tok(DIMENSION, static_cast<float>(n), css_number_integer, "px");
            add_attr_property(prop_name, {tok});
        }
    }

    // https://html.spec.whatwg.org/multipage/rendering.html#tables-2:attr-table-border
    void html_tag::map_to_pixel_length_property_with_default_value(string_id prop_name, const std::string& attr_value,
                                                                   int default_value)
    {
        int n = default_value;
        html_parse_non_negative_integer(attr_value, n);
        css_token tok(DIMENSION, static_cast<float>(n), css_number_integer, "px");
        add_attr_property(prop_name, {tok});
    }

    // https://html.spec.whatwg.org/multipage/rendering.html#maps-to-the-dimension-property
    void html_tag::map_to_dimension_property(string_id prop_name, const std::string& attr_value)
    {
        float               x    = 0;
        html_dimension_type type = html_length;
        if(!html_parse_dimension_value(attr_value, x, type))
        {
            return;
        }

        css_token tok;
        if(type == html_length)
        {
            tok = {DIMENSION, x, css_number_number, "px"};
        } else
        {
            tok = {PERCENTAGE, x, css_number_number};
        }

        add_attr_property(prop_name, {tok});
    }

    // https://html.spec.whatwg.org/multipage/rendering.html#maps-to-the-dimension-property-(ignoring-zero)
    void html_tag::map_to_dimension_property_ignoring_zero(string_id prop_name, const std::string& attr_value)
    {
        float               x    = 0;
        html_dimension_type type = html_length;
        if(!html_parse_nonzero_dimension_value(attr_value, x, type))
        {
            return;
        }

        css_token tok;
        if(type == html_length)
        {
            tok = {DIMENSION, x, css_number_number, "px"};
        } else
        {
            tok = {PERCENTAGE, x, css_number_number};
        }

        add_attr_property(prop_name, {tok});
    }

} // namespace litehtml
