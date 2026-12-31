#include "html.h"
#include "element.h"
#include "document.h"
#include "render_item.h"
#include "render_flex.h"
#include "render_grid.h"
#include "render_inline.h"
#include "render_table.h"
#include "el_before_after.h"
#include "render_text.h"

namespace litehtml
{

#define LITEHTML_EMPTY_FUNC                                                                                            \
    {                                                                                                                  \
    }
#define LITEHTML_RETURN_FUNC(ret)                                                                                      \
    {                                                                                                                  \
        return ret;                                                                                                    \
    }

    element::element(const document::ptr& doc) :
        m_doc(doc),
        m_css(std::make_shared<css_properties>())
    {
    }

    element::element(const document::ptr& doc, std::shared_ptr<css_properties> css) :
        m_doc(doc),
        m_css(std::move(css))
    {
    }

    std::string element::get_option_group_label() const
    {
        return get_attr("label", "");
    }

    namespace
    {
        // One piece of the innerText result: either literal text (including the "\n" produced by <br>
        // and table rows) or a required line break count contributed by a block-level box.
        struct inner_text_item
        {
            std::string text;
            int         breaks = 0;
        };

        // Collects the rendered text following the HTML innerText algorithm: collapsible white space is
        // merged, required line breaks produced by block boxes are collected separately and then
        // trimmed at the ends and collapsed to their maximum, like the specification describes.
        class inner_text_builder
        {
          public:
            void add_collapsible_text(const std::string& text)
            {
                std::string word;
                for(const char ch : text)
                {
                    if(is_collapsible_space(ch))
                    {
                        if(!word.empty())
                        {
                            flush_space();
                            append_text(word);
                            m_line_started = true;
                            ++m_content_revision;
                            word.clear();
                        }
                        add_space();
                    } else
                    {
                        word += ch;
                    }
                }
                if(!word.empty())
                {
                    flush_space();
                    append_text(word);
                    m_line_started = true;
                    ++m_content_revision;
                }
            }

            // White space preserving text (white-space: pre, pre-wrap).
            void add_literal_text(const std::string& text)
            {
                if(text.empty())
                {
                    return;
                }
                flush_space();
                append_text(text);
                m_line_started = text.back() != '\n';
                ++m_content_revision;
            }

            void add_break()
            {
                reset_line();
                append_text("\n", false);
                ++m_content_revision;
            }

            void add_cell_tab()
            {
                reset_line();
                append_text("\t", false);
                ++m_content_revision;
            }

            void add_row_break()
            {
                reset_line();
                append_text("\n", false);
                ++m_content_revision;
            }

            void add_required_breaks(int count)
            {
                if(!m_atomic_revisions.empty() && m_atomic_revisions.back() == m_content_revision)
                {
                    // The collapsible space before an atomic inline box stays before the first block
                    // boundary inside that box.
                    flush_space();
                }
                reset_line();
                if(count <= 0)
                {
                    return;
                }
                if(!m_items.empty() && m_items.back().breaks > 0)
                {
                    // Consecutive required line break counts collapse to their maximum.
                    m_items.back().breaks = std::max(m_items.back().breaks, count);
                } else
                {
                    inner_text_item item;
                    item.breaks = count;
                    m_items.push_back(std::move(item));
                }
            }

            // An atomic inline-level box (replaced element or an inline-block) separates adjacent
            // collapsible spaces.
            void add_separator()
            {
                flush_space();
                m_line_started = true;
                ++m_content_revision;
            }

            // Atomic inline-level boxes keep the collapsible spaces around them: those spaces belong to
            // the outer line even when the box contents start or end with block boxes.
            void begin_atomic_box()
            {
                m_atomic_revisions.push_back(m_content_revision);
            }

            void end_atomic_box()
            {
                if(!m_atomic_revisions.empty())
                {
                    m_atomic_revisions.pop_back();
                }
                m_line_started = true;
            }

            // Text of a visibility:hidden node: it contributes no characters but its box still takes
            // space, so it separates collapsible spaces and starts a line.
            void add_hidden_text(const std::string& text, bool collapsible)
            {
                for(const char ch : text)
                {
                    if(is_collapsible_space(ch))
                    {
                        if(!m_line_started)
                        {
                            // A collapsible space at the start of a line produces no box. A white-space
                            // preserving one does occupy the line.
                            m_line_started = !collapsible;
                        } else
                        {
                            m_pending_space = true;
                        }
                    } else
                    {
                        flush_space();
                        m_line_started = true;
                    }
                }
            }

            // Starts a new line: a pending collapsible space is dropped and following spaces are at a
            // line start.
            void reset_line()
            {
                m_pending_space = false;
                m_line_started  = false;
            }

            size_t content_revision() const
            {
                return m_content_revision;
            }

            std::string result() const
            {
                size_t first = 0;
                size_t last  = m_items.size();
                while(first < last && m_items[first].breaks > 0)
                {
                    ++first;
                }
                while(last > first && m_items[last - 1].breaks > 0)
                {
                    --last;
                }

                std::string text;
                for(size_t i = first; i < last; i++)
                {
                    if(m_items[i].breaks > 0)
                    {
                        text.append(static_cast<size_t>(m_items[i].breaks), '\n');
                    } else
                    {
                        text += m_items[i].text;
                    }
                }
                return text;
            }

          private:
            static bool is_collapsible_space(char ch)
            {
                return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == '\f';
            }

            void add_space()
            {
                if(m_pending_space || !m_line_started)
                {
                    return;
                }
                m_pending_space = true;
            }

            void flush_space()
            {
                if(!m_pending_space)
                {
                    return;
                }
                m_pending_space = false;
                append_text(" ");
                m_line_started = true;
            }

            void append_text(const std::string& text, bool merge = true)
            {
                if(text.empty())
                {
                    return;
                }
                if(merge && !m_items.empty() && m_items.back().breaks == 0 && m_items.back().text != "\n")
                {
                    m_items.back().text += text;
                } else
                {
                    inner_text_item item;
                    item.text = text;
                    m_items.push_back(std::move(item));
                }
            }

            std::vector<inner_text_item> m_items;
            std::vector<size_t>          m_atomic_revisions;
            bool                         m_pending_space    = false;
            bool                         m_line_started     = false;
            size_t                       m_content_revision = 0;
        };

        bool is_collapsible_white_space(white_space ws)
        {
            return is_one_of(ws, white_space_normal, white_space_nowrap, white_space_pre_line);
        }

        bool is_block_level_display(style_display display)
        {
            return is_one_of(display, display_block, display_list_item, display_table, display_table_caption,
                             display_flex, display_grid);
        }

        bool is_atomic_inline_display(style_display display)
        {
            return is_one_of(display, display_inline_block, display_inline_table, display_inline_flex,
                             display_inline_grid);
        }

        bool is_select_option_tag(string_id tag)
        {
            return tag == _option_ || tag == _optgroup_;
        }

        bool has_following_table_cell(const element::ptr& cell)
        {
            const auto parent = cell->parent();
            if(!parent || parent->css().get_display() != display_table_row)
            {
                return false;
            }
            bool passed = false;
            for(const auto& sibling : parent->children())
            {
                if(sibling == cell)
                {
                    passed = true;
                } else if(passed && sibling->css().get_display() == display_table_cell)
                {
                    return true;
                }
            }
            return false;
        }

        bool has_following_table_row(const element::ptr& row)
        {
            auto table = row->parent();
            while(table && !is_one_of(table->css().get_display(), display_table, display_inline_table))
            {
                table = table->parent();
            }
            if(!table)
            {
                return false;
            }

            bool                                     passed = false;
            bool                                     found  = false;
            std::function<void(const element::ptr&)> walk;
            walk = [&](const element::ptr& el) {
                if(found || !el)
                {
                    return;
                }
                if(el == row)
                {
                    passed = true;
                    return; // rows inside this row's cells belong to nested tables
                }
                const auto display = el->css().get_display();
                if(display == display_none)
                {
                    return;
                }
                if(passed && display == display_table_row)
                {
                    found = true;
                    return;
                }
                if(el != table && is_one_of(display, display_table, display_inline_table))
                {
                    // Rows of a nested table are not rows of the nearest ancestor table.
                    return;
                }
                for(const auto& child : el->children())
                {
                    walk(child);
                    if(found)
                    {
                        return;
                    }
                }
            };
            walk(table);
            return found;
        }

        // Whether an ancestor does not generate a box, so this element is not rendered either.
        bool has_display_none_ancestor(const element& el)
        {
            for(auto parent = el.parent(); parent; parent = parent->parent())
            {
                if(parent->css().get_display() == display_none)
                {
                    return true;
                }
            }
            return false;
        }

        struct inner_text_context
        {
            // Inside a select, option/optgroup elements are rendered even though the UA sheet hides them.
            bool select_contents = false;
            // Inside an option, the contents are flattened into a single run of text.
            bool option_contents = false;
        };

        void collect_inner_text(const element::ptr& el, inner_text_builder& out, const inner_text_context& ctx)
        {
            if(!el || el->is_comment())
            {
                return;
            }

            if(el->is_text())
            {
                if(el->css().get_visibility() != visibility_visible)
                {
                    if(el->is_break())
                    {
                        out.reset_line();
                    } else if(const std::string* text = el->rendered_text())
                    {
                        // Hidden text contributes no characters, but its box still takes inline space.
                        out.add_hidden_text(*text, is_collapsible_white_space(el->css().get_white_space()));
                    }
                    return;
                }
                if(el->is_break())
                {
                    // A segment break of white-space: pre/pre-line/pre-wrap.
                    if(!ctx.option_contents)
                    {
                        out.add_break();
                    }
                    return;
                }
                const std::string* text = el->rendered_text();
                if(!text)
                {
                    return;
                }
                if(is_collapsible_white_space(el->css().get_white_space()))
                {
                    out.add_collapsible_text(*text);
                } else
                {
                    out.add_literal_text(*text);
                }
                return;
            }

            const auto display   = el->css().get_display();
            const bool is_option = ctx.select_contents && is_select_option_tag(el->tag());
            if(display == display_none && !is_option)
            {
                return;
            }

            const bool visible = el->css().get_visibility() == visibility_visible;

            if(el->is_break())
            {
                if(ctx.option_contents)
                {
                    return;
                }
                if(visible)
                {
                    out.add_break();
                } else
                {
                    // A hidden <br> still ends the line.
                    out.reset_line();
                }
                return;
            }

            if(el->is_replaced())
            {
                if(el->tag() == _select_)
                {
                    // A select renders only its option and optgroup descendants.
                    inner_text_context select_ctx = ctx;
                    select_ctx.select_contents    = true;
                    out.begin_atomic_box();
                    for(const auto& child : el->children())
                    {
                        collect_inner_text(child, out, select_ctx);
                    }
                    out.end_atomic_box();
                    return;
                }
                // Descendant nodes of the other replaced elements are not rendered. The box itself still
                // takes inline space and separates adjacent spaces.
                if(is_one_of(display, display_inline, display_inline_block, display_inline_table, display_inline_flex,
                             display_inline_grid))
                {
                    out.add_separator();
                }
                return;
            }

            if(is_option)
            {
                if(!visible)
                {
                    return;
                }
                const bool add_breaks = !ctx.option_contents;
                if(add_breaks)
                {
                    out.add_required_breaks(1);
                }
                inner_text_context option_ctx = ctx;
                option_ctx.select_contents    = true;
                option_ctx.option_contents    = option_ctx.option_contents || el->tag() == _option_;
                for(const auto& child : el->children())
                {
                    collect_inner_text(child, out, option_ctx);
                }
                if(add_breaks)
                {
                    out.add_required_breaks(1);
                }
                return;
            }

            if(display == display_contents)
            {
                for(const auto& child : el->children())
                {
                    collect_inner_text(child, out, ctx);
                }
                return;
            }

            if(!visible)
            {
                // Hidden boxes still take space: an inline-level box starts the line, a block-level box
                // ends it, and neither contributes the box separators themselves. Children are collected
                // because visibility can be restored on a descendant.
                const bool hidden_block = is_block_level_display(display) || el->is_flex_item() || el->is_grid_item();
                if(hidden_block)
                {
                    out.reset_line();
                }
                for(const auto& child : el->children())
                {
                    collect_inner_text(child, out, ctx);
                }
                if(hidden_block)
                {
                    out.reset_line();
                } else if(is_atomic_inline_display(display))
                {
                    out.add_separator();
                }
                return;
            }

            const bool p_box = el->tag() == _p_ && !ctx.option_contents;
            const bool block_box =
                !ctx.option_contents && (is_block_level_display(display) || el->is_flex_item() || el->is_grid_item());
            const bool cell_tab   = display == display_table_cell && has_following_table_cell(el);
            const bool row_break  = display == display_table_row && has_following_table_row(el);
            const bool atomic_box = is_atomic_inline_display(display);

            if(atomic_box)
            {
                out.begin_atomic_box();
            }
            if(p_box)
            {
                out.add_required_breaks(2);
            }
            if(block_box)
            {
                out.add_required_breaks(1);
            }

            const size_t revision = out.content_revision();
            for(const auto& child : el->children())
            {
                collect_inner_text(child, out, ctx);
            }

            if(atomic_box && out.content_revision() == revision)
            {
                // An inline-block family box without text still separates adjacent spaces.
                out.add_separator();
            }
            if(cell_tab)
            {
                out.add_cell_tab();
            }
            if(row_break)
            {
                out.add_row_break();
            }
            if(p_box)
            {
                out.add_required_breaks(2);
            }
            if(block_box)
            {
                out.add_required_breaks(1);
            }
            if(atomic_box)
            {
                out.end_atomic_box();
            }
        }
    } // namespace

    std::string element::get_inner_text()
    {
        const auto doc = get_document();

        const auto is_rendered = [this]() {
            if(has_display_none_ancestor(*this) || css().get_display() == display_none)
            {
                return false;
            }
            // display:contents has no box of its own, but its children are rendered in the parent.
            if(css().get_display() == display_contents)
            {
                return true;
            }
            return get_render_item() != nullptr;
        };

        if(!doc || !is_rendered())
        {
            // Like HTMLElement.innerText on an element that is not being rendered: return its text content.
            std::string text;
            get_text(text);
            return text;
        }

        doc->ensure_layout();

        if(is_replaced() && tag() != _select_)
        {
            // Descendant nodes of replaced elements (textarea, input, ...) are not rendered by CSS.
            return {};
        }

        inner_text_builder builder;
        inner_text_context ctx;
        ctx.select_contents = tag() == _select_;
        for(const auto& child : m_children)
        {
            collect_inner_text(child, builder, ctx);
        }
        return builder.result();
    }

    position element::get_placement() const
    {
        position pos;
        bool     is_first = true;
        for(const auto& ri_el : m_renders)
        {
            auto ri = ri_el.lock();
            if(ri)
            {
                position ri_pos = ri->get_placement();
                if(is_first)
                {
                    is_first = false;
                    pos      = ri_pos;
                } else
                {
                    if(pos.x < ri_pos.x)
                    {
                        pos.x = ri_pos.x;
                    }
                    if(pos.y < ri_pos.y)
                    {
                        pos.y = ri_pos.y;
                    }
                }
            }
        }
        return pos;
    }

    position::vector element::ensure_visible(scroll_alignment alignment)
    {
        position::vector damaged_boxes;
        auto             doc = get_document();
        if(!doc)
        {
            return damaged_boxes;
        }
        doc->ensure_layout();

        auto target = get_render_item();
        if(!target)
        {
            return damaged_boxes;
        }

        // Inline elements have no placement box of their own, so the target box is the union of the
        // element's rendering boxes (the border box of a block, the inline boxes of an inline element),
        // in document coordinates with the current scroll offsets applied.
        position   target_box;
        bool       target_box_valid = false;
        const auto add_box          = [&target_box, &target_box_valid](const position& box) {
            if(!target_box_valid)
            {
                target_box       = box;
                target_box_valid = true;
                return;
            }
            const pixel_t right  = std::max(target_box.right(), box.right());
            const pixel_t bottom = std::max(target_box.bottom(), box.bottom());
            target_box.x         = std::min(target_box.x, box.x);
            target_box.y         = std::min(target_box.y, box.y);
            target_box.width     = right - target_box.x;
            target_box.height    = bottom - target_box.y;
        };
        for(const auto& weak_ri : m_renders)
        {
            if(const auto ri = weak_ri.lock())
            {
                ri->get_rendering_boxes(add_box, false);
            }
        }
        if(!target_box_valid)
        {
            return damaged_boxes;
        }

        const auto self_position = css().get_position();
        bool       apply         = !is_one_of(self_position, element_position_absolute, element_position_fixed);
        std::vector<std::shared_ptr<render_item>> scrolled;

        for(auto cur = target->parent(); cur; cur = cur->parent())
        {
            const auto cur_position = cur->css().get_position();
            if(cur->has_transform() ||
               (self_position != element_position_fixed && cur_position != element_position_static))
            {
                apply = true;
            }
            if(apply && cur->uses_overflow_scroll_view())
            {
                position scrollport  = cur->get_placement();
                scrollport          += cur->get_paddings();

                pixel_t delta_y = 0_px;
                if(alignment == scroll_alignment::top)
                {
                    delta_y = target_box.top() - scrollport.top();
                } else if(target_box.top() < scrollport.top())
                {
                    delta_y = target_box.top() - scrollport.top();
                } else if(target_box.bottom() > scrollport.bottom())
                {
                    delta_y = target_box.bottom() - scrollport.bottom();
                }
                pixel_t delta_x = 0_px;
                if(target_box.left() < scrollport.left())
                {
                    delta_x = target_box.left() - scrollport.left();
                } else if(target_box.right() > scrollport.right())
                {
                    delta_x = target_box.right() - scrollport.right();
                }

                const pixel_t moved_x = cur->h_scroll(delta_x);
                const pixel_t moved_y = cur->v_scroll(delta_y);
                if(moved_x != 0_px || moved_y != 0_px)
                {
                    scrolled.push_back(cur);
                    // Keep the target box in document coordinates for the outer containers.
                    target_box.x -= moved_x;
                    target_box.y -= moved_y;
                }
            }
            if(cur->is_viewport_fixed())
            {
                break;
            }
        }

        damaged_boxes.reserve(scrolled.size());
        for(const auto& scroller : scrolled)
        {
            position box  = scroller->get_placement();
            box          += scroller->get_paddings();
            damaged_boxes.push_back(box);
        }
        return damaged_boxes;
    }

    bool element::is_inline() const
    {
        return is_one_of(css().get_display(), display_inline, display_inline_table, display_inline_block,
                         display_inline_text, display_inline_flex, display_inline_grid);
    }

    bool element::is_inline_box() const
    {
        return is_one_of(css().get_display(), display_inline_table, display_inline_block, display_inline_flex,
                         display_inline_grid);
    }

    bool element::is_ancestor(const ptr& el) const
    {
        element::ptr el_parent = parent();
        while(el_parent && el_parent != el)
        {
            el_parent = el_parent->parent();
        }
        return static_cast<bool>(el_parent);
    }

    bool element::is_table_skip() const
    {
        return is_space() || is_comment() || css().get_display() == display_none;
    }

    std::string element::dump_get_name()
    {
        return "element";
    }

    std::vector<std::tuple<std::string, std::string>> element::dump_get_attrs()
    {
        return m_css->dump_get_attrs();
    }

    void element::dump(dumper& cout)
    {
        cout.begin_node(dump_get_name());

        auto attrs = dump_get_attrs();
        if(!attrs.empty())
        {
            cout.begin_attrs_group("attributes");
            for(const auto& attr : attrs)
            {
                cout.add_attr(std::get<0>(attr), std::get<1>(attr));
            }
            cout.end_attrs_group();
        }

        if(!m_children.empty())
        {
            cout.begin_attrs_group("children");
            for(const auto& el : m_children)
            {
                el->dump(cout);
            }
            cout.end_attrs_group();
        }

        cout.end_node();
    }

    void element::append_render_item(const std::shared_ptr<render_item>& parent_ri)
    {
        if(css().get_display() == display_none)
        {
            return;
        }
        if(css().get_display() == display_contents)
        {
            for(const auto& child : m_children)
            {
                child->append_render_item(parent_ri);
            }
        } else if(auto ri = create_render_item(parent_ri))
        {
            parent_ri->add_child(ri);
        }
    }

    std::shared_ptr<render_item> element::create_render_item(const std::shared_ptr<render_item>& parent_ri)
    {
        std::shared_ptr<render_item> ret;

        if(is_one_of(css().get_display(), display_table_column, display_table_column_group, display_table_footer_group,
                     display_table_header_group, display_table_row_group))
        {
            ret = std::make_shared<render_item_table_part>(shared_from_this());

        } else if(css().get_display() == display_table_row)
        {
            ret = std::make_shared<render_item_table_row>(shared_from_this());

        } else if(is_one_of(css().get_display(), display_block, display_table_cell, display_table_caption,
                            display_list_item, display_inline_block))
        {
            ret = std::make_shared<render_item_block>(shared_from_this());

        } else if(is_one_of(css().get_display(), display_table, display_inline_table))
        {
            ret = std::make_shared<render_item_table>(shared_from_this());

        } else if(css().get_display() == display_inline)
        {
            ret = std::make_shared<render_item_inline>(shared_from_this());

        } else if(css().get_display() == display_inline_text)
        {
            ret = std::make_shared<render_text>(shared_from_this());

        } else if(is_one_of(css().get_display(), display_flex, display_inline_flex))
        {
            ret = std::make_shared<render_item_flex>(shared_from_this());
        } else if(is_one_of(css().get_display(), display_grid, display_inline_grid))
        {
            ret = std::make_shared<render_item_grid>(shared_from_this());
        }
        if(ret)
        {
            ret->parent(parent_ri);
            ret->children().reserve(m_children.size());
            for(const auto& el : m_children)
            {
                el->append_render_item(ret);
            }
        }
        return ret;
    }

    bool element::requires_styles_update()
    {
        for(const auto& used_style : m_used_styles)
        {
            if(used_style.m_selector->is_media_valid())
            {
                int res = select(*(used_style.m_selector), true);
                if((res == select_no_match && used_style.m_used) || (res != select_no_match && !used_style.m_used))
                {
                    return true;
                }
            }
        }
        return false;
    }

    void element::add_render(const std::shared_ptr<render_item>& ri)
    {
        m_renders.push_back(ri);
    }

    void element::clear_renders()
    {
        m_renders.clear();
        for(const auto& child : m_children)
        {
            child->clear_renders();
        }
    }

    bool element::find_styles_changes(const std::function<void(const position&)>& redraw_box, bool* render_tree_changed)
    {
        styles_update update;
        const bool    ret = find_styles_changes(redraw_box, update);
        if(render_tree_changed)
        {
            *render_tree_changed = *render_tree_changed || update.render_tree_changed;
        }
        return ret;
    }

    bool element::find_styles_changes(const std::function<void(const position&)>& redraw_box, styles_update& update)
    {
        if(css().get_display() == display_inline_text)
        {
            return false;
        }

        bool ret = false;

        if(requires_styles_update())
        {
            const size_t  first_changed_render    = update.changed_renders.size();
            const pixel_t old_outline_extent      = css().outline_extent();
            const margins old_text_shadow_extents = css().text_shadow_extents();

            auto process_boxes = [&](const std::shared_ptr<element>& el, const auto& self) -> void {
                for(const auto& weak_ri : el->m_renders)
                {
                    auto ri = weak_ri.lock();
                    if(ri)
                    {
                        ri->get_rendering_boxes(redraw_box);
                        update.changed_renders.push_back(ri);
                    }
                }
                if(el->css().get_display() == display_contents)
                {
                    for(const auto& child : el->m_children)
                    {
                        self(child, self);
                    }
                }
            };
            process_boxes(shared_from_this(), process_boxes);
            if(css().get_display() != display_contents)
            {
                for(const auto& el : m_children)
                {
                    process_boxes(el, process_boxes);
                }
            }

            update.changed_elements.push_back(shared_from_this());

            const size_t old_children = m_children.size();
            std::string  old_layout;
            if(!update.layout_changed)
            {
                old_layout = css().layout_signature();
            }

            struct saved_style
            {
                element::ptr  el;
                style_display display;
                bool          paint_stacking_context;
            };
            std::vector<saved_style> old_states;
            if(!update.render_tree_changed)
            {
                const auto save_states = [&](const auto& self, const element::ptr& el) -> void {
                    const auto& style = el->css();
                    old_states.push_back(
                        {el, style.get_display(), style.get_opacity() < 1.0f || !style.get_mask().is_empty()});
                    for(const auto& child : el->m_children)
                    {
                        self(self, child);
                    }
                };
                save_states(save_states, shared_from_this());
            }
            refresh_styles();
            compute_styles();

            for(const auto& saved : old_states)
            {
                const auto& style = saved.el->css();
                if(style.get_display() != saved.display)
                {
                    update.render_tree_changed = true;
                }
                // Opacity and mask are paint-only, but they determine whether the element creates a stacking
                // context. Refresh the stacking tree if that changed instead of laying out again.
                if((style.get_opacity() < 1.0f || !style.get_mask().is_empty()) != saved.paint_stacking_context)
                {
                    update.stacking_changed = true;
                }
            }
            if(m_children.size() != old_children)
            {
                // ::before/::after elements can be added or removed by refresh_styles (content: none).
                update.render_tree_changed = true;
            }
            if(!update.layout_changed && css().layout_signature() != old_layout)
            {
                update.layout_changed = true;
            }
            const margins new_text_shadow_extents = css().text_shadow_extents();
            const bool    text_shadow_changed     = new_text_shadow_extents.left != old_text_shadow_extents.left ||
                                                    new_text_shadow_extents.right != old_text_shadow_extents.right ||
                                                    new_text_shadow_extents.top != old_text_shadow_extents.top ||
                                                    new_text_shadow_extents.bottom != old_text_shadow_extents.bottom;
            if(text_shadow_changed)
            {
                update.bounds_changed = true;
            }
            if(!update.render_tree_changed && (css().outline_extent() != old_outline_extent || text_shadow_changed))
            {
                // Outlines and text shadows are painted outside the element's boxes. The old area was reported above;
                // also report the new area so paint-only changes are fully repainted and erased cleanly.
                for(size_t i = first_changed_render; i < update.changed_renders.size(); i++)
                {
                    update.changed_renders[i]->get_rendering_boxes(redraw_box);
                }
            }
            ret = true;
        }
        for(auto& el : m_children)
        {
            if(el->find_styles_changes(redraw_box, update))
            {
                ret = true;
            }
        }
        return ret;
    }

    element::ptr element::_add_before_after(int type, const style& /*style*/)
    {
        element::ptr el;
        if(type == 0)
        {
            el = std::make_shared<el_before>(get_document());
            m_children.insert(m_children.begin(), el);
        } else
        {
            el = std::make_shared<el_after>(get_document());
            m_children.insert(m_children.end(), el);
        }
        el->parent(shared_from_this());
        return el;
    }

    bool element::is_block_formatting_context() const
    {
        // HTML buttons and fieldsets establish their own formatting context.
        if(is_one_of(tag(), _button_, _fieldset_))
        {
            return true;
        }
        // A multi-column container establishes an independent block formatting context.
        // https://drafts.csswg.org/css-multicol-1/#the-multi-column-model
        if(m_css->is_multicol_container())
        {
            return true;
        }
        if(m_css->get_display() == display_block)
        {
            auto par = layout_parent();
            if(par && is_one_of(par->css().get_display(), display_inline_flex, display_flex, display_grid,
                                display_inline_grid))
            {
                return true;
            }
        }
        if(m_css->get_display() == display_inline_block || m_css->get_display() == display_table_cell ||
           m_css->get_display() == display_inline_flex || m_css->get_display() == display_flex ||
           m_css->get_display() == display_grid || m_css->get_display() == display_inline_grid ||
           m_css->get_display() == display_table_caption || is_root() || m_css->get_float() != float_none ||
           m_css->get_position() == element_position_absolute || m_css->get_position() == element_position_fixed ||
           (is_block_box() &&
            (is_scrollable_overflow(m_css->get_overflow_x()) || is_scrollable_overflow(m_css->get_overflow_y()))))
        {
            return true;
        }
        return false;
    }

    std::string litehtml::element::get_counter_value(const std::string& counter_name)
    {
        std::map<string_id, int>::iterator i;
        if(find_counter(_id(counter_name), i))
        {
            return std::to_string(i->second);
        }
        return "0";
    }

    std::string litehtml::element::get_counters_value(const string_vector& parameters)
    {
        std::string result;
        if(parameters.size() >= 2)
        {
            const string_id counter_name_id = _id(parameters[0]);
            std::string     delims          = parameters[1];
            litehtml::trim(delims, "\"'");

            string_vector values;

            element::ptr current = shared_from_this();
            while(current != nullptr)
            {
                auto map_iterator = current->m_counter_values.find(counter_name_id);
                if(map_iterator != current->m_counter_values.end())
                {
                    values.push_back(std::to_string(map_iterator->second));
                }
                current = current->parent();
            }
            if(values.empty())
            {
                // if no counter is found, instance one with value '0'
                shared_from_this()->m_counter_values[counter_name_id] = 0;
                result                                                = "0";
            } else
            {
                std::reverse(values.begin(), values.end());
                litehtml::join_string(result, values, delims);
            }
        }
        return result;
    }

    bool litehtml::element::find_counter(string_id counter_name_id, std::map<string_id, int>::iterator& map_iterator)
    {
        element::ptr current = shared_from_this();

        while(current != nullptr)
        {
            map_iterator = current->m_counter_values.find(counter_name_id);
            if(map_iterator != current->m_counter_values.end())
            {
                return true;
            }

            // on each level, search previous siblings too
            std::vector<element::ptr> siblings = current->get_siblings_before();
            std::reverse(siblings.begin(), siblings.end());
            for(const element::ptr& sibling : siblings)
            {
                map_iterator = sibling->m_counter_values.find(counter_name_id);
                if(map_iterator != sibling->m_counter_values.end())
                {
                    return true;
                }
            }
            current = current->parent();
        }

        return false;
    }

    std::vector<element::ptr> litehtml::element::get_siblings_before() const
    {
        std::vector<element::ptr> siblings;
        if(parent() != nullptr)
        {
            for(const element::ptr& sybling : parent()->children())
            {
                if(sybling == shared_from_this())
                {
                    break;
                }
                siblings.push_back(sybling);
            }
        }
        return siblings;
    }

    void litehtml::element::parse_counter_tokens(const string_vector& tokens, int default_value,
                                                 const std::function<void(string_id, int)>& handler) const
    {
        int pos = 0;
        while(pos < static_cast<int>(tokens.size()))
        {
            const std::string& name  = tokens[pos];
            int                value = default_value;
            if(pos < static_cast<int>(tokens.size()) - 1 && litehtml::is_number(tokens[pos + 1], false))
            {
                value  = atoi(tokens[pos + 1].c_str());
                pos   += 2;
            } else
            {
                pos += 1;
            }
            handler(_id(name), value);
        }
    }

    void litehtml::element::increment_counter(const string_id& counter_name_id, int increment)
    {
        std::map<string_id, int>::iterator i;
        if(find_counter(counter_name_id, i))
        {
            i->second = i->second + increment;
        } else
        {
            // if counter is not found, initialize one on this element
            m_counter_values[counter_name_id] = increment;
        }
    }

    void litehtml::element::reset_counter(const string_id& counter_name_id, int value)
    {
        m_counter_values[counter_name_id] = value;
    }

    pixel_t litehtml::element::v_scroll(pixel_t dy) const
    {
        if(m_renders.empty())
        {
            return 0_px;
        }
        auto ri_el = m_renders.front().lock();
        if(!ri_el)
        {
            return 0_px;
        }
        return ri_el->v_scroll(dy);
    }

    pixel_t litehtml::element::h_scroll(pixel_t dx) const
    {
        if(m_renders.empty())
        {
            return 0_px;
        }
        auto ri_el = m_renders.front().lock();
        if(!ri_el)
        {
            return 0_px;
        }
        return ri_el->h_scroll(dx);
    }

    void litehtml::element::run_on_renderers(const std::function<bool(const std::shared_ptr<render_item>&)>& func)
    {
        for(const auto& weak_ri : m_renders)
        {
            auto ri = weak_ri.lock();
            if(ri)
            {
                if(!func(ri))
                {
                    break;
                }
            }
        }
    }

    const background* element::get_background(bool /*own_only*/) LITEHTML_RETURN_FUNC(nullptr);

    void          element::add_style(const style& /*style*/) LITEHTML_EMPTY_FUNC;
    void          element::select_all(const css_selector& /*selector*/, elements_list& /*res*/) LITEHTML_EMPTY_FUNC;
    elements_list element::select_all(const css_selector& /*selector*/) LITEHTML_RETURN_FUNC(elements_list());
    elements_list element::select_all(const std::string& /*selector*/) LITEHTML_RETURN_FUNC(elements_list());
    element::ptr  element::select_one(const css_selector& /*selector*/) LITEHTML_RETURN_FUNC(nullptr);
    element::ptr  element::select_one(const std::string& /*selector*/) LITEHTML_RETURN_FUNC(nullptr);
    element::ptr  element::find_adjacent_sibling(const element::ptr& /*el*/, const css_selector& /*selector*/,
                                                 bool /*apply_pseudo*/ /*= true*/, bool* /*is_pseudo*/ /*= 0*/)
        LITEHTML_RETURN_FUNC(nullptr);
    element::ptr element::find_sibling(const element::ptr& /*el*/, const css_selector& /*selector*/,
                                       bool /*apply_pseudo*/ /*= true*/, bool* /*is_pseudo*/ /*= 0*/)
        LITEHTML_RETURN_FUNC(nullptr);
    bool element::is_nth_last_child(const element::ptr& /*el*/, int /*num*/, int /*off*/, bool /*of_type*/,
                                    const css_selector::vector& /*selector_list*/) const LITEHTML_RETURN_FUNC(false);
    bool element::is_nth_child(const element::ptr&, int /*num*/, int /*off*/, bool /*of_type*/,
                               const css_selector::vector& /*selector_list*/) const LITEHTML_RETURN_FUNC(false);
    bool element::is_only_child(const element::ptr& /*el*/, bool /*of_type*/) const LITEHTML_RETURN_FUNC(false);
    void element::get_content_size(size& /*sz*/, pixel_t /*max_width*/) LITEHTML_EMPTY_FUNC;
    bool element::appendChild(const ptr& /*el*/) LITEHTML_RETURN_FUNC(false);
    bool element::removeChild(const ptr& /*el*/) LITEHTML_RETURN_FUNC(false);
    void element::clearRecursive() LITEHTML_EMPTY_FUNC;
    string_id   element::id() const LITEHTML_RETURN_FUNC(empty_id);
    string_id   element::tag() const LITEHTML_RETURN_FUNC(empty_id);
    const char* element::get_tagName() const LITEHTML_RETURN_FUNC("");
    void        element::set_tagName(const char* /*tag*/) LITEHTML_EMPTY_FUNC;
    void        element::set_data(const char* /*data*/) LITEHTML_EMPTY_FUNC;
    void        element::set_attr(const char* /*name*/, const char* /*val*/) LITEHTML_EMPTY_FUNC;
    void        element::remove_attr(const char* /*name*/) LITEHTML_EMPTY_FUNC;
    void        element::apply_stylesheet(const litehtml::css& /*stylesheet*/) LITEHTML_EMPTY_FUNC;
    void        element::refresh_styles(bool /*recursive*/) LITEHTML_EMPTY_FUNC;
    void        element::on_click() LITEHTML_EMPTY_FUNC;
    void        element::compute_styles(bool /*recursive*/) LITEHTML_EMPTY_FUNC;
    const char* element::get_attr(const char* /*name*/, const char* def /*= 0*/) const LITEHTML_RETURN_FUNC(def);
    bool        element::is_white_space() const LITEHTML_RETURN_FUNC(false);
    bool        element::is_space() const LITEHTML_RETURN_FUNC(false);
    bool        element::is_comment() const LITEHTML_RETURN_FUNC(false);
    bool        element::is_body() const LITEHTML_RETURN_FUNC(false);
    bool        element::is_break() const LITEHTML_RETURN_FUNC(false);
    bool        element::is_text() const LITEHTML_RETURN_FUNC(false);
    bool        element::allows_soft_wrap_before() const LITEHTML_RETURN_FUNC(false);

    bool               element::can_be_focused() const LITEHTML_RETURN_FUNC(false);
    std::optional<int> element::tab_index() const
    {
        return std::nullopt;
    }
    bool element::is_inert() const
    {
        if(get_attr("inert"))
        {
            return true;
        }
        auto par = parent();
        while(par)
        {
            if(par->get_attr("inert"))
            {
                return true;
            }
            par = par->parent();
        }
        return false;
    }

    bool element::is_checked() const
    {
        return get_attr("checked") != nullptr;
    }

    bool element::is_placeholder_shown() const
    {
        return false;
    }

    bool element::is_disabled() const
    {
        if(get_attr("disabled"))
        {
            return true;
        }
        for(auto par = parent(); par; par = par->parent())
        {
            if(par->tag() == _fieldset_ && par->get_attr("disabled"))
            {
                return true;
            }
        }
        return false;
    }

    control_type element::get_control_type() const
    {
        return control_type::none;
    }

    pixel_t element::centered_text_line_height() const
    {
        return 0_px;
    }

    bool element::accepts_keyboard_input() const
    {
        switch(get_control_type())
        {
        case control_type::text:
        case control_type::number:
        case control_type::password:
        case control_type::search:
        case control_type::textarea:
        case control_type::select:
            return true;
        default:
            return false;
        }
    }

    control_data element::get_control_data() const
    {
        return {};
    }

    bool element::update_focused(const control_data& /*data*/)
    {
        return false;
    }

    bool element::on_mouse_over() LITEHTML_RETURN_FUNC(false);
    bool element::on_mouse_leave() LITEHTML_RETURN_FUNC(false);
    bool element::on_lbutton_down() LITEHTML_RETURN_FUNC(false);
    bool element::on_lbutton_down_at(pixel_t /*x*/, pixel_t /*y*/)
    {
        return on_lbutton_down();
    }
    bool    element::can_scroll_content(pixel_t /*dy*/) const LITEHTML_RETURN_FUNC(false);
    bool    element::can_scroll_content() const LITEHTML_RETURN_FUNC(false);
    pixel_t element::scroll_content(pixel_t /*dy*/) LITEHTML_RETURN_FUNC(0_px);
    bool    element::on_lbutton_up(const bool /*is_click*/) LITEHTML_RETURN_FUNC(false);
    bool    element::set_pseudo_class(string_id /*cls*/, bool /*add*/) LITEHTML_RETURN_FUNC(false);
    bool    element::set_class(const char* /*pclass*/, bool /*add*/) LITEHTML_RETURN_FUNC(false);
    bool    element::is_replaced() const LITEHTML_RETURN_FUNC(false);
    bool    element::has_intrinsic_ratio() const LITEHTML_RETURN_FUNC(true);
    void element::draw(uint_ptr /*hdc*/, pixel_t /*x*/, pixel_t /*y*/, const position* /*clip*/,
                       const clipping* /*clip_chain*/, const std::shared_ptr<render_item>& /*ri*/) LITEHTML_EMPTY_FUNC;
    void element::draw_outline(uint_ptr /*hdc*/, pixel_t /*x*/, pixel_t /*y*/, const position* /*clip*/,
                               const clipping* /*clip_chain*/, const std::shared_ptr<render_item>& /*ri*/)
    {
    }

    void element::draw_background(uint_ptr /*hdc*/, pixel_t /*x*/, pixel_t /*y*/, const position* /*clip*/,
                                  const clipping* /*clip_chain*/,
                                  const std::shared_ptr<render_item>& /*ri*/) LITEHTML_EMPTY_FUNC;
    void element::draw_inline_box_background(uint_ptr /*hdc*/, size_t /*box_index*/, pixel_t /*x*/, pixel_t /*y*/,
                                             const position* /*clip*/, const clipping* /*clip_chain*/,
                                             const std::shared_ptr<render_item>& /*ri*/) LITEHTML_EMPTY_FUNC;
    void element::get_text(std::string& /*text*/) const LITEHTML_EMPTY_FUNC;
    void element::parse_attributes() LITEHTML_EMPTY_FUNC;
    int  element::select(const css_selector::vector& /*selector_list*/, bool /*apply_pseudo*/)
        LITEHTML_RETURN_FUNC(select_no_match);
    int element::select(const std::string& /*selector*/) LITEHTML_RETURN_FUNC(select_no_match);
    int element::select(const css_selector& /*selector*/, bool /*apply_pseudo*/) LITEHTML_RETURN_FUNC(select_no_match);
    int element::select(const css_element_selector& /*selector*/, bool /*apply_pseudo*/)
        LITEHTML_RETURN_FUNC(select_no_match);
    element::ptr element::find_ancestor(const css_selector& /*selector*/, bool /*apply_pseudo*/, bool* /*is_pseudo*/)
        LITEHTML_RETURN_FUNC(nullptr);

} // namespace litehtml
