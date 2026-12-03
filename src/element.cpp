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
            if(used_style->m_selector->is_media_valid())
            {
                int res = select(*(used_style->m_selector), true);
                if((res == select_no_match && used_style->m_used) || (res != select_no_match && !used_style->m_used))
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
            const size_t  first_changed_render = update.changed_renders.size();
            const pixel_t old_outline_extent   = css().outline_extent();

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

            std::vector<std::pair<element::ptr, style_display>> old_displays;
            if(!update.render_tree_changed)
            {
                const auto save_displays = [&](const auto& self, const element::ptr& el) -> void {
                    old_displays.emplace_back(el, el->css().get_display());
                    for(const auto& child : el->m_children)
                    {
                        self(self, child);
                    }
                };
                save_displays(save_displays, shared_from_this());
            }
            refresh_styles();
            compute_styles();

            for(const auto& old_display : old_displays)
            {
                if(old_display.first->css().get_display() != old_display.second)
                {
                    update.render_tree_changed = true;
                    break;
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
            if(!update.render_tree_changed && css().outline_extent() != old_outline_extent)
            {
                // The outline is painted outside the element's boxes. The old area was reported above;
                // also report the new outline area so a paint-only outline change is fully repainted.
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
        if(tag() == _button_)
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
    pixel_t element::scroll_content(pixel_t /*dy*/) LITEHTML_RETURN_FUNC(0_px);
    bool    element::on_lbutton_up(const bool /*is_click*/) LITEHTML_RETURN_FUNC(false);
    bool    element::set_pseudo_class(string_id /*cls*/, bool /*add*/) LITEHTML_RETURN_FUNC(false);
    bool    element::set_class(const char* /*pclass*/, bool /*add*/) LITEHTML_RETURN_FUNC(false);
    bool    element::is_replaced() const LITEHTML_RETURN_FUNC(false);
    void element::draw(uint_ptr /*hdc*/, pixel_t /*x*/, pixel_t /*y*/, const position* /*clip*/,
                       const clipping* /*clip_chain*/, const std::shared_ptr<render_item>& /*ri*/) LITEHTML_EMPTY_FUNC;
    void element::draw_background(uint_ptr /*hdc*/, pixel_t /*x*/, pixel_t /*y*/, const position* /*clip*/,
                                  const clipping* /*clip_chain*/,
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
