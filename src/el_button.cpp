#include "el_button.h"
#include "document.h"
#include "html.h"

namespace litehtml
{
    namespace
    {
        element::ptr find_form_ancestor(const element::ptr& el)
        {
            for(auto par = el ? el->parent() : nullptr; par; par = par->parent())
            {
                if(par->tag() == _form_)
                {
                    return par;
                }
            }
            return nullptr;
        }
    } // namespace

    el_button::el_button(const document::ptr& doc) :
        html_tag(doc)
    {
        m_css->set_display(display_inline_block);
    }

    void el_button::parse_attributes()
    {
        html_tag::parse_attributes();

        m_name  = get_attr("name", "");
        m_value = get_attr("value", "");

        const auto type = lowcase(get_attr("type", "submit"));
        if(type == "reset")
        {
            m_type = button_type::reset;
        } else if(type == "button")
        {
            m_type = button_type::button;
        } else
        {
            m_type = button_type::submit;
        }
    }

    bool el_button::can_be_focused() const
    {
        return !is_inert() && !is_disabled();
    }

    control_type el_button::get_control_type() const
    {
        switch(m_type)
        {
        case button_type::reset:
            return control_type::reset;
        case button_type::submit:
            return control_type::submit;
        default:
            return control_type::button;
        }
    }

    bool el_button::is_submit_control() const
    {
        return m_type == button_type::submit;
    }

    std::optional<form_field> el_button::create_form_field()
    {
        if(m_name.empty())
        {
            return std::nullopt;
        }
        return litehtml::form_field{m_name, m_value};
    }

    void el_button::on_click()
    {
        if(is_inert() || is_disabled())
        {
            return;
        }
        if(auto form = find_form_ancestor(shared_from_this()))
        {
            if(m_type == button_type::submit)
            {
                get_document()->submit_form(form, shared_from_this());
            } else if(m_type == button_type::reset)
            {
                form->reset();
            }
        }
        html_tag::on_click();
    }

    void el_button::append_form_fields(std::vector<form_field>& fields, bool submitted)
    {
        if(submitted)
        {
            if(const auto field = create_form_field())
            {
                fields.push_back(*field);
            }
        }
    }

    std::string el_button::dump_get_name()
    {
        return "button";
    }
} // namespace litehtml
