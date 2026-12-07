#ifndef LITEHTML_EL_BUTTON_H
#define LITEHTML_EL_BUTTON_H

#include "controls.h"
#include "document.h"
#include "html_tag.h"
#include <optional>

namespace litehtml
{
    enum class button_type
    {
        button,
        reset,
        submit
    };

    class el_button : public html_tag
    {
      public:
        explicit el_button(const document::ptr& doc);

        bool         can_be_focused() const override;
        control_type get_control_type() const override;
        bool         centers_in_flow_content() const override
        {
            return true;
        }

        void parse_attributes() override;
        void on_click() override;

        bool                      is_submit_control() const override;
        void                      append_form_fields(std::vector<form_field>& fields, bool submitted) override;
        std::optional<form_field> create_form_field();

        std::string dump_get_name() override;

      private:
        button_type m_type = button_type::submit;
        std::string m_name;
        std::string m_value;
    };
} // namespace litehtml

#endif // LITEHTML_EL_BUTTON_H
