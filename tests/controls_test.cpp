#include "litehtml/document.h"
#include "litehtml/el_button.h"
#include "litehtml/el_input.h"
#include "litehtml/el_label.h"
#include "litehtml/el_optgroup.h"
#include "litehtml/el_option.h"
#include "litehtml/el_select.h"
#include "litehtml/el_textarea.h"
#include "litehtml/render_item.h"
#include "grid_test_container.h"
#include <algorithm>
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

    class controls_container : public grid_test_container
    {
      public:
        struct focus_event
        {
            litehtml::element::ptr el;
            std::string            id;
            litehtml::control_type type;
            litehtml::control_data data;
        };

        struct change_event
        {
            litehtml::element::ptr el;
            std::string            id;
            litehtml::control_data data;
        };

        struct border_event
        {
            litehtml::borders  borders;
            litehtml::position pos;
        };

        struct text_event
        {
            std::string         text;
            litehtml::web_color color;
            litehtml::position  pos;
        };

        struct fill_event
        {
            litehtml::position        pos;
            litehtml::border_radiuses radius;
            litehtml::web_color       color;
        };

        struct marker_event
        {
            litehtml::position pos;
            litehtml::position clip;
        };

        struct control_draw_event
        {
            litehtml::position pos;
            bool               checked;
            bool               disabled;
        };

        litehtml::position::vector                 redraws;
        std::vector<focus_event>                   focus_events;
        std::vector<change_event>                  changes;
        std::vector<litehtml::form_data>           submits;
        std::vector<litehtml::select_control_data> popups;
        std::vector<border_event>                  border_draws;
        std::vector<text_event>                    text_draws;
        std::vector<fill_event>                    solid_fills;
        std::vector<marker_event>                  marker_draws;
        std::vector<control_draw_event>            checkbox_draws;
        std::vector<control_draw_event>            radio_draws;
        litehtml::size                             checkbox_size{13, 13};
        litehtml::size                             radio_size{13, 13};
        litehtml::element::ptr                     override_element;
        litehtml::text_control_data                override_data;
        bool                                       override_active = false;

        const std::function<void(const litehtml::position&)> redraw = [this](const litehtml::position& box) {
            redraws.push_back(box);
        };

        void clear()
        {
            redraws.clear();
            focus_events.clear();
            changes.clear();
            submits.clear();
            popups.clear();
            text_draws.clear();
            solid_fills.clear();
            marker_draws.clear();
            checkbox_draws.clear();
            radio_draws.clear();
        }

        litehtml::size get_checkbox_size() const override
        {
            return checkbox_size;
        }

        litehtml::size get_radio_size() const override
        {
            return radio_size;
        }

        void on_focus_change(const litehtml::element::ptr& el, const char* element_id, litehtml::control_type type,
                             const litehtml::control_data& data) override
        {
            focus_events.push_back({el, element_id ? element_id : "", type, data});
        }

        void get_text_data(const litehtml::element::ptr& el, litehtml::text_control_data& data) override
        {
            if(override_active && el == override_element)
            {
                data = override_data;
            }
        }

        void on_change(const litehtml::element::ptr& el, const char* element_id,
                       const litehtml::control_data& data) override
        {
            changes.push_back({el, element_id ? element_id : "", data});
        }

        void on_submit(const litehtml::form_data& data) override
        {
            submits.push_back(data);
        }

        bool show_select_popup(const litehtml::element::ptr& /*el*/, const char* /*element_id*/,
                               const litehtml::select_control_data& data) override
        {
            popups.push_back(data);
            return true;
        }

        void draw_borders(litehtml::uint_ptr /*hdc*/, const litehtml::borders& borders, const litehtml::position& pos,
                          bool /*root*/, const litehtml::clipping* /*clip*/) override
        {
            border_draws.push_back({borders, pos});
        }

        void draw_text(litehtml::uint_ptr /*hdc*/, const char* text,
                       const litehtml::draw_text_opt& opt) override
        {
            text_draws.push_back({text, opt.color, opt.pos});
        }

        void draw_solid_fill(litehtml::uint_ptr /*hdc*/, const litehtml::background_layer& layer,
                             const litehtml::web_color& color, const litehtml::clipping* /*clip*/) override
        {
            solid_fills.push_back({layer.border_box, layer.border_radius, color});
        }

        void draw_combobox_marker(litehtml::uint_ptr /*hdc*/, const litehtml::position& pos,
                                  const litehtml::web_color& /*color*/, const litehtml::clipping* clip) override
        {
            marker_draws.push_back({pos, clip ? clip->pos() : litehtml::position{}});
        }

        void draw_checkbox(litehtml::uint_ptr /*hdc*/, const litehtml::position& pos, bool checked, bool disabled,
                           const litehtml::clipping* /*clip*/) override
        {
            checkbox_draws.push_back({pos, checked, disabled});
        }

        void draw_radio(litehtml::uint_ptr /*hdc*/, const litehtml::position& pos, bool checked, bool disabled,
                        const litehtml::clipping* /*clip*/) override
        {
            radio_draws.push_back({pos, checked, disabled});
        }
    };

    class custom_submit_control : public litehtml::html_tag
    {
      public:
        using html_tag::html_tag;
        bool reset_called = false;

        bool is_submit_control() const override
        {
            return true;
        }
        void reset() override
        {
            reset_called = true;
        }
        void append_form_fields(std::vector<litehtml::form_field>& fields, bool submitted) override
        {
            if(submitted)
            {
                fields.push_back({get_attr("name", ""), "custom"});
            }
        }
    };

    class custom_option : public litehtml::html_tag
    {
        bool m_selected = false;

      public:
        using html_tag::html_tag;
        bool is_checked() const override
        {
            return m_selected;
        }
        void set_selected(bool selected) override
        {
            m_selected = selected;
        }
        std::optional<litehtml::select_option_data> get_option_data() const override
        {
            litehtml::select_option_data data;
            data.value = get_attr("value", "");
            get_text(data.label);
            data.selected = m_selected;
            data.disabled = is_disabled();
            return data;
        }
    };

    class extension_container : public controls_container
    {
      public:
        std::shared_ptr<custom_submit_control> submit_control;
        litehtml::element::ptr                 create_element(const char* tag, const litehtml::string_map& attrs,
                                                              const litehtml::document::ptr& doc) override
        {
            if(attrs.count("data-plain") != 0)
            {
                return std::make_shared<litehtml::html_tag>(doc);
            }
            if(attrs.count("data-custom") != 0)
            {
                if(std::string(tag) == "input")
                {
                    submit_control = std::make_shared<custom_submit_control>(doc);
                    return submit_control;
                }
                if(std::string(tag) == "option")
                {
                    return std::make_shared<custom_option>(doc);
                }
            }
            return nullptr;
        }
    };

    bool matches(const litehtml::element::ptr& el, const char* selector)
    {
        return el->select(selector) != litehtml::select_no_match;
    }

    void click_at(const litehtml::document::ptr& doc, controls_container& container, int x, int y)
    {
        doc->on_lbutton_down(x, y, x, y, container.redraw);
        doc->on_lbutton_up(x, y, x, y, container.redraw);
    }

    void click_box(const litehtml::document::ptr& doc, controls_container& container, const litehtml::element::ptr& el)
    {
        const litehtml::position pos = el->get_placement();
        click_at(doc, container, static_cast<int>(pos.x + pos.width / 2), static_cast<int>(pos.y + pos.height / 2));
    }

    litehtml::text_control_data text_data(const litehtml::element::ptr& el)
    {
        return std::get<litehtml::text_control_data>(el->get_control_data());
    }

    const controls_container::text_event* find_text_draw(const controls_container& container, const std::string& text)
    {
        auto it = std::find_if(container.text_draws.begin(), container.text_draws.end(),
                               [&](const auto& event) { return event.text == text; });
        return it == container.text_draws.end() ? nullptr : &*it;
    }

    size_t count_text_draws(const controls_container& container, const std::string& text)
    {
        return static_cast<size_t>(std::count_if(container.text_draws.begin(), container.text_draws.end(),
                                                 [&](const auto& event) { return event.text == text; }));
    }

    std::string field_value(const litehtml::form_data& data, const std::string& name)
    {
        for(const auto& field : data.fields)
        {
            if(field.name == name)
            {
                return field.value;
            }
        }
        return {};
    }

    bool has_field(const litehtml::form_data& data, const std::string& name)
    {
        for(const auto& field : data.fields)
        {
            if(field.name == name)
            {
                return true;
            }
        }
        return false;
    }
} // namespace

int main()
{
    using namespace litehtml;
    bool ok = true;

    {
        extension_container container;
        const auto          doc =
            document::createFromString("<form id=f><input data-custom name=custom><input data-plain name=ignored>"
                                       "<button id=explicit name=native value=button>Submit</button></form>"
                                       "<form id=plain data-plain></form>",
                                       &container);
        const auto form  = doc->root()->select_one("#f");
        ok              &= check(doc->submit_form(form) && container.submits.size() == 1,
                                 "a custom submit control should participate in implicit form submission");
        if(!container.submits.empty())
        {
            ok &= check(container.submits.back().fields.size() == 1 &&
                            field_value(container.submits.back(), "custom") == "custom",
                        "virtual form fields should include the custom implicit submitter and skip plain inputs");
        }
        container.clear();
        ok &= check(doc->submit_form(form, doc->root()->select_one("#explicit")) && container.submits.size() == 1,
                    "explicit submission should still succeed with a custom default submitter");
        if(!container.submits.empty())
        {
            ok &= check(!has_field(container.submits.back(), "custom") &&
                            field_value(container.submits.back(), "native") == "button",
                        "only the actual submitter should append submit fields");
        }
        form->reset();
        ok &= check(container.submit_control && container.submit_control->reset_called,
                    "form reset should dispatch to custom controls");
        container.clear();
        ok &= check(!doc->submit_form(nullptr) && !doc->submit_form(doc->root()->select_one("#plain")) &&
                        container.submits.empty(),
                    "null and plain elements named form must not report successful submission");
    }

    {
        extension_container container;
        const auto          doc = document::createFromString(
            "<select id=s name=choice><optgroup label=Group data-plain>"
            "<option value=native>Native</option><option data-custom value=custom>Custom</option>"
            "<option data-plain value=ignored>Ignored</option></optgroup></select>",
            &container);
        const auto select = doc->root()->select_one("#s");
        auto       data   = std::get<select_control_data>(select->get_control_data());
        const bool valid_options =
            data.groups.size() == 1 && data.groups[0].label == "Group" && data.groups[0].options.size() == 2;
        ok &= check(valid_options, "custom options should supply data while plain options are ignored");
        if(valid_options)
        {
            ok &= check(data.groups[0].options[0].selected && !data.groups[0].options[1].selected &&
                            data.groups[0].options[1].value == "custom" &&
                            data.groups[0].options[1].label == "Custom" && data.groups[0].options[1].index == 1,
                        "option dispatch should preserve default selection, labels, values, and indexing");
            data.groups[0].options[0].selected = false;
            data.groups[0].options[1].selected = true;
            ok &= check(select->update_focused(data), "custom option selection should update through virtual dispatch");
            std::vector<form_field> fields;
            select->append_form_fields(fields, false);
            ok &= check(fields.size() == 1 && fields[0].name == "choice" && fields[0].value == "custom",
                        "a selected custom option should supply its form value");
            select->reset();
            data  = std::get<select_control_data>(select->get_control_data());
            ok   &= check(data.groups[0].options[0].selected && !data.groups[0].options[1].selected,
                          "reset should restore the first dropdown option through virtual selection");
        }
    }

    // Element mapping.
    {
        controls_container container;
        const auto         doc =
            document::createFromString("<form id=f><input id=t><input id=c type=checkbox><textarea id=ta></textarea>"
                                       "<select id=s><optgroup id=g label=g><option id=o>A</option></optgroup></select>"
                                       "<label id=l>L</label><button id=b>B</button></form>",
                                       &container);
        const auto t  = doc->root()->select_one("#t");
        const auto c  = doc->root()->select_one("#c");
        const auto ta = doc->root()->select_one("#ta");
        const auto s  = doc->root()->select_one("#s");
        const auto o  = doc->root()->select_one("#o");
        const auto g  = doc->root()->select_one("#g");
        const auto l  = doc->root()->select_one("#l");
        const auto b  = doc->root()->select_one("#b");

        ok &= check(dynamic_cast<el_input*>(t.get()) != nullptr, "input should create el_input");
        ok &= check(dynamic_cast<el_input*>(c.get()) != nullptr &&
                        static_cast<el_input*>(c.get())->type() == input_type::checkbox,
                    "input type=checkbox should be parsed");
        ok &= check(dynamic_cast<el_textarea*>(ta.get()) != nullptr, "textarea should create el_textarea");
        ok &= check(dynamic_cast<el_select*>(s.get()) != nullptr, "select should create el_select");
        ok &= check(dynamic_cast<el_option*>(o.get()) != nullptr, "option should create el_option");
        ok &= check(dynamic_cast<el_optgroup*>(g.get()) != nullptr, "optgroup should create el_optgroup");
        ok &= check(dynamic_cast<el_label*>(l.get()) != nullptr, "label should create el_label");
        ok &= check(dynamic_cast<el_button*>(b.get()) != nullptr, "button should create el_button");
    }

    // Default boxes and basic control state.
    {
        controls_container container;
        const auto         doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}</style>"
            "<form id=f action='/submit' method='post'>"
            "<input id=t name=text value='hello'>"
            "<input id=pw name=password type=password value=secret>"
            "<input id=num name=number type=number value=5>"
            "<input id=search name=search type=search value=q>"
            "<input id=btn type=button value=Click>"
            "<input id=img type=image src=missing.png alt=Go>"
            "<input id=cb name=check type=checkbox>"
            "<input id=r1 name=radio value=one type=radio>"
            "<input id=r2 name=radio value=two type=radio>"
            "<input id=hid name=hidden type=hidden value=secret>"
            "<textarea id=ta name=area>line1</textarea>"
            "<select id=sel name=sel><option value=a>A</option><option value=b selected>B</option></select>"
            "<input id=sub name=go type=submit value='Send'>"
            "<input id=res type=reset value=Reset>"
            "<label id=lab for=cb style='display:inline-block;width:40px;height:20px'>check</label>"
            "</form>",
            &container);
        doc->render(800);

        const auto form = doc->root()->select_one("#f");
        const auto t    = doc->root()->select_one("#t");
        const auto cb   = doc->root()->select_one("#cb");
        const auto r1   = doc->root()->select_one("#r1");
        const auto r2   = doc->root()->select_one("#r2");
        const auto hid  = doc->root()->select_one("#hid");
        const auto ta   = doc->root()->select_one("#ta");
        const auto sel  = doc->root()->select_one("#sel");
        const auto sub  = doc->root()->select_one("#sub");
        const auto res  = doc->root()->select_one("#res");
        const auto lab  = doc->root()->select_one("#lab");

        ok &= check(t && cb && r1 && r2 && hid && ta && sel && sub && res && lab, "all test controls should exist");
        ok &= check(t->get_placement().width > 0_px && t->get_placement().height > 0_px,
                    "text input should get a default box");
        ok &= check(cb->get_placement().width > 0_px && cb->get_placement().height > 0_px,
                    "checkbox should get a default box");
        ok &= check(ta->get_placement().width > 0_px && ta->get_placement().height > 0_px,
                    "textarea should get a default box");
        ok &= check(sel->get_placement().width > 0_px && sel->get_placement().height > 0_px,
                    "select should get a default box");
        ok &= check(text_data(t).text == "hello", "the input value attribute should initialize the text state");
        ok &= check(text_data(ta).text == "line1", "the textarea initial text should be captured from its content");
        ok &= check(matches(doc->root()->select_one("#sel option:last-child"), "option:checked"),
                    "the selected option should match :checked");

        doc->draw(0, 0, 0, nullptr);
        ok &= check(true, "drawing the controls should not crash");

        // Checkbox toggling and radio group exclusivity.
        container.clear();
        click_box(doc, container, cb);
        ok &= check(matches(cb, "input:checked"), "clicking a checkbox should set :checked");
        ok &= check(container.changes.size() == 1 && container.changes.back().id == "cb" &&
                        std::get<bool>(container.changes.back().data),
                    "clicking a checkbox should report on_change with bool true");
        ok &= check(!container.redraws.empty(),
                    "toggling a checkbox should request a redraw without relying on :checked CSS");

        container.redraws.clear();
        click_box(doc, container, cb);
        ok &= check(!matches(cb, "input:checked"), "clicking a checked checkbox should clear :checked");
        ok &= check(container.changes.size() == 2 && !std::get<bool>(container.changes.back().data),
                    "unchecking should report on_change with bool false");
        ok &= check(!container.redraws.empty(),
                    "unchecking a checkbox should request a redraw without relying on :checked CSS");

        container.redraws.clear();
        click_box(doc, container, r1);
        ok &= check(matches(r1, "input:checked") && !matches(r2, "input:checked"), "selecting a radio should check it");
        ok &= check(!container.redraws.empty(),
                    "selecting a radio should request a redraw without relying on :checked CSS");

        container.redraws.clear();
        click_box(doc, container, r2);
        ok &= check(!matches(r1, "input:checked") && matches(r2, "input:checked"),
                    "selecting another radio should uncheck the group");
        ok &= check(!container.redraws.empty(),
                    "switching radios should request a redraw without relying on :checked CSS");

        doc->draw(0, 0, 0, nullptr);
        ok &= check(true, "drawing checked controls should not crash");

        // Label activation via for=.
        container.clear();
        click_box(doc, container, lab);
        ok &= check(matches(cb, "input:checked"), "clicking a label should activate its control");

        // Text editing through update_focused and container-provided text data.
        container.clear();
        ok &= check(doc->set_focus(t, true, container.redraw), "the text input should be focusable");
        ok &= check(container.focus_events.size() == 1 && container.focus_events.back().id == "t" &&
                        container.focus_events.back().type == control_type::text &&
                        std::get<text_control_data>(container.focus_events.back().data).text == "hello",
                    "focus change should pass the text control type and data");

        text_control_data text;
        text.text            = "abc";
        text.caret           = 3;
        text.selection_start = 1;
        text.selection_end   = 2;
        ok &= check(doc->update_focused(text, container.redraw), "update_focused should accept the focused element");
        ok &= check(text_data(t).text == "abc" && text_data(t).caret == 3 && text_data(t).selection_start == 1 &&
                        text_data(t).selection_end == 2,
                    "update_focused should store the text state");
        ok &= check(container.changes.size() == 1 && container.changes.back().id == "t",
                    "a text value change should report on_change");
        ok &= check(!container.redraws.empty(), "update_focused should request a redraw");

        const auto change_count = container.changes.size();
        text.caret              = 1;
        text.selection_start = text.selection_end = 1;
        ok &= check(doc->update_focused(text, container.redraw), "a caret-only update should be accepted");
        ok &= check(container.changes.size() == change_count, "a caret-only update should not report on_change");

        container.override_element   = t;
        container.override_data      = text;
        container.override_data.text = "overridden";
        container.override_active    = true;
        container.clear();
        ok                        &= check(doc->submit_form(form), "submitting a form should succeed");
        ok                        &= check(container.submits.size() == 1, "on_submit should be called once");
        ok                        &= check(field_value(container.submits.back(), "text") == "overridden",
                                           "form value should come from get_text_data");
        container.override_active  = false;

        // Textarea updates.
        container.clear();
        ok                   &= check(doc->set_focus(ta, true, container.redraw), "textarea should be focusable");
        text.text             = "x\ny";
        text.caret            = 3;
        text.selection_start = text.selection_end = 0;
        ok &= check(doc->update_focused(text, container.redraw), "textarea update_focused should be accepted");
        ok &= check(text_data(ta).text == "x\ny", "textarea should store the updated text");
        doc->draw(0, 0, 0, nullptr);
        ok &= check(true, "drawing an edited textarea should not crash");

        // Select popup and applying the chosen option.
        container.clear();
        click_box(doc, container, sel);
        ok &= check(container.popups.size() == 1 && container.focus_events.back().type == control_type::select,
                    "clicking a select should request a popup and focus it");
        auto select_data = container.popups.back();
        bool found_b     = false;
        for(auto& group : select_data.groups)
        {
            for(auto& option : group.options)
            {
                option.selected = option.value == "a";
                found_b         = found_b || option.selected;
            }
        }
        ok &= check(found_b, "the select popup data should contain the options");
        ok &= check(doc->update_focused(select_data, container.redraw), "applying a select choice should succeed");
        ok &= check(!container.changes.empty() && container.changes.back().id == "sel",
                    "changing the select should report on_change");
        container.clear();
        ok &= check(doc->submit_form(form) && field_value(container.submits.back(), "sel") == "a",
                    "the select should use the applied choice");

        // Reset restores initial values.
        container.clear();
        click_box(doc, container, res);
        ok &= check(!container.redraws.empty(), "reset should request a redraw of the changed controls");
        ok &= check(text_data(t).text == "hello", "reset should restore the input value");
        ok &= check(text_data(ta).text == "line1", "reset should restore the textarea value");
        ok &= check(!matches(cb, "input:checked"), "reset should restore the checkbox state");
        ok &= check(matches(doc->root()->select_one("#sel option:last-child"), "option:checked"),
                    "reset should restore the selected option");
    }

    // Listbox selects: multiple or size > 1 render as rows and are selected in place.
    {
        controls_container container;
        const auto         doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}</style>"
            "<form id=f>"
            "<select id=lm name=lm multiple>"
            "<option value=a>A</option><option value=b>B</option><option value=c selected>C</option>"
            "<option value=d disabled>D</option><option value=e>E</option></select>"
            "<select id=ls name=ls size=3>"
            "<option value=x>X</option><option value=y>Y</option><option value=z>Z</option></select>"
            "<select id=lm2 name=lm2 multiple size=2>"
            "<option value=p>P</option><option value=q>Q</option>"
            "<option value=r>R</option><option value=s>S</option></select>"
            "</form>",
            &container);
        doc->render(800);

        const auto lm  = doc->root()->select_one("#lm");
        const auto ls  = doc->root()->select_one("#ls");
        const auto lm2 = doc->root()->select_one("#lm2");

        const auto selected_values = [](const element::ptr& el) {
            std::vector<std::string> values;
            for(const auto& group : std::static_pointer_cast<el_select>(el)->select_data().groups)
            {
                for(const auto& option : group.options)
                {
                    if(option.selected)
                    {
                        values.push_back(option.value);
                    }
                }
            }
            return values;
        };
        const auto pitch     = lm->css().line_height().computed_value + 1_px;
        const auto click_row = [&](const element::ptr& el, int row) {
            const auto pos = el->get_placement();
            click_at(doc, container, static_cast<int>(pos.x + 5_px),
                     static_cast<int>(pos.y + pixel_t(row) * pitch + pitch / 2_px));
        };
        const auto scroll_at = [&](const element::ptr& el, pixel_t dy) {
            const auto pos = el->get_placement();
            return doc->on_scroll(0_px, dy, pos.x + 5_px, pos.y + 5_px, pos.x + 5_px, pos.y + 5_px);
        };

        ok &= check(std::static_pointer_cast<el_select>(lm)->select_data().size == 4,
                    "a multiple select should default to 4 visible rows");
        ok &= check(lm->get_placement().height == 4 * pitch, "a multiple select should be as tall as its visible rows");
        ok &= check(std::static_pointer_cast<el_select>(lm2)->select_data().size == 2,
                    "the size attribute should set the visible rows");
        ok &= check(std::static_pointer_cast<el_select>(ls)->select_data().size == 3,
                    "a sized single select should use its visible row count");
        ok &= check(ls->get_placement().height == 3 * pitch, "a sized select should be as tall as its rows");
        ok &= check(selected_values(lm) == std::vector<std::string>{"c"},
                    "a multiple select should keep only the explicitly selected option");
        ok &= check(selected_values(ls).empty(), "a listbox without a selected option should stay unselected");

        doc->draw(0, 0, 0, nullptr);
        ok &= check(true, "drawing listbox selects should not crash");

        // Multiple listboxes toggle rows; single listboxes replace the selection.
        container.clear();
        click_row(lm, 0);
        ok &= check(selected_values(lm) == std::vector<std::string>{"a", "c"},
                    "clicking a multiple listbox row should toggle it on");
        ok &= check(container.changes.size() == 1 && container.changes.back().id == "lm",
                    "a listbox selection should report on_change");

        click_row(lm, 0);
        ok &= check(selected_values(lm) == std::vector<std::string>{"c"},
                    "clicking a selected multiple row should toggle it off");

        container.clear();
        click_row(lm, 3);
        ok &= check(selected_values(lm) == std::vector<std::string>{"c"} && container.changes.empty(),
                    "clicking a disabled listbox row should do nothing");

        container.clear();
        click_row(ls, 1);
        ok &= check(selected_values(ls) == std::vector<std::string>{"y"},
                    "clicking a single listbox row should select only it");
        click_row(ls, 2);
        ok &= check(selected_values(ls) == std::vector<std::string>{"z"},
                    "clicking another single listbox row should replace the selection");

        // Mouse wheel scrolls the option rows and reveals them for clicks.
        auto scrolled  = scroll_at(lm, 30_px);
        ok            &= check(scrolled.size() == 1 && scrolled.back().dy == pitch,
                               "the wheel should scroll a listbox by the available row height");
        click_row(lm, 0);
        ok &= check(selected_values(lm) == std::vector<std::string>{"b", "c"},
                    "clicking after scrolling should select the revealed row");

        scrolled  = scroll_at(lm, -30_px);
        ok       &= check(scrolled.size() == 1 && scrolled.back().dy == -pitch,
                          "scrolling up should move back to the first row");
        ok       &= check(scroll_at(lm, 100_px).size() == 1, "scrolling down should be clamped to the last row");
        ok       &= check(scroll_at(lm, 10_px).empty(), "a listbox at the bottom should not consume more scrolling");

        // Revealing an option from the keyboard adjusts the visible rows.
        auto* const widget = dynamic_cast<el_select*>(lm.get());
        widget->scroll_option_into_view(0);
        container.clear();
        click_row(lm, 0);
        ok &= check(selected_values(lm) == std::vector<std::string>{"a", "b", "c"},
                    "revealing the first option should reset the visible rows");

        widget->scroll_option_into_view(4);
        container.clear();
        click_row(lm, 0);
        ok &= check(selected_values(lm) == std::vector<std::string>{"a", "c"},
                    "revealing the last option should scroll the rows");
    }

    // The active listbox option is outlined only while it is not selected.
    {
        controls_container container;
        const auto         doc =
            document::createFromString("<style>body{margin:0;font-size:16px;line-height:20px}</style>"
                                       "<select id=lm multiple size=4><option>one</option><option selected>two</option>"
                                       "<option>three</option><option>four</option></select>",
                                       &container);
        doc->render(800);

        const auto lm  = doc->root()->select_one("#lm");
        auto*      el  = dynamic_cast<el_select*>(lm.get());
        ok            &= check(el != nullptr, "the listbox select should exist");
        ok            &= check(doc->set_focus(lm, true, container.redraw), "the listbox should be focusable");

        const auto outline_count = [&container]() {
            return static_cast<size_t>(std::count_if(container.border_draws.begin(), container.border_draws.end(),
                                                     [](const controls_container::border_event& draw) {
                                                         return draw.borders.top.width == 2_px &&
                                                                draw.borders.top.color ==
                                                                    litehtml::web_color(16, 16, 16);
                                                     }));
        };

        el->set_active_option(0);
        container.border_draws.clear();
        doc->draw(0, 0, 0, nullptr);
        ok &= check(outline_count() == 1, "an active unselected option should draw an outline");

        el->set_active_option(1);
        container.border_draws.clear();
        doc->draw(0, 0, 0, nullptr);
        ok &= check(outline_count() == 0, "an active selected option should not draw an outline");
    }

    // Attribute-mapped sizes must survive a focus style refresh.
    {
        controls_container container;
        const auto         doc = document::createFromString("<style>body{margin:0;font-size:16px;line-height:20px}"
                                                            "textarea:focus{background:#eef}</style>"
                                                            "<textarea id=ta rows=4 cols=30>text</textarea>",
                                                            &container);
        doc->render(800);

        const auto ta            = doc->root()->select_one("#ta");
        const auto size_before   = ta->get_placement();
        const auto height_before = ta->css().get_height().to_string();
        const auto width_before  = ta->css().get_width().to_string();
        ok                    &= check(doc->set_focus(ta, true, container.redraw), "the textarea should be focusable");
        const auto size_after  = ta->get_placement();
        ok &=
            check(size_after.height == size_before.height, "focusing a textarea must not change its rows-based height");
        ok &= check(size_after.width == size_before.width, "focusing a textarea must not change its cols-based width");
        ok &= check(ta->css().get_height().to_string() == height_before,
                    "focusing a textarea must keep the height declaration from the rows attribute");
        ok &= check(ta->css().get_width().to_string() == width_before,
                    "focusing a textarea must keep the width declaration from the cols attribute");
        ok &= check(ta->css().get_bg().m_color == web_color(238, 238, 255), "the :focus style should still be applied");
    }

    // Author rules still win over presentational attributes after a refresh.
    {
        controls_container container;
        const auto         doc =
            document::createFromString("<style>body{margin:0;font-size:16px;line-height:20px}"
                                       "textarea{height:120px;width:250px}textarea:focus{color:#00f}</style>"
                                       "<textarea id=ta rows=2 cols=10>text</textarea>",
                                       &container);
        doc->render(800);

        const auto ta  = doc->root()->select_one("#ta");
        ok            &= check(doc->set_focus(ta, true, container.redraw), "the textarea should be focusable");
        // The master stylesheet gives textareas box-sizing:border-box, padding:2px and border:1px,
        // so the placement (the content box) is the border box minus 6px in both directions.
        ok &= check(ta->get_placement().height == 114_px, "author height must win over the rows attribute");
        ok &= check(ta->get_placement().width == 244_px, "author width must win over the cols attribute");
    }

    // Form submission order and implicit submitter.
    {
        controls_container container;
        const auto         doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}</style>"
            "<form id=f action='/submit' method='POST' enctype='multipart/form-data' target='_blank'>"
            "<input id=t name=text value='hello'>"
            "<input id=cb name=check type=checkbox checked>"
            "<input id=cb2 name=unchecked type=checkbox>"
            "<input id=r1 name=radio value=one type=radio checked>"
            "<input id=hid name=hidden type=hidden value=secret>"
            "<textarea id=ta name=area>line1</textarea>"
            "<select id=sel name=sel><option value=a>A</option><option value=b selected>B</option></select>"
            "<input id=sub name=go type=submit value='Send'>"
            "<input id=res type=reset value=Reset>"
            "</form>",
            &container);
        doc->render(800);

        const auto form = doc->root()->select_one("#f");
        container.clear();
        ok               &= check(doc->submit_form(form), "form submission should succeed");
        ok               &= check(container.submits.size() == 1, "one submission should be recorded");
        const auto& data  = container.submits.back();
        ok &= check(data.action == "/submit" && data.method == "post" && data.enctype == "multipart/form-data" &&
                        data.target == "_blank",
                    "form attributes should be copied to form_data");
        ok &= check(data.fields.size() == 7, "all successful controls should be collected");
        ok &= check(field_value(data, "text") == "hello", "text field should be collected");
        ok &= check(field_value(data, "check") == "on", "checked checkbox should be collected");
        ok &= check(!has_field(data, "unchecked"), "unchecked checkbox should be omitted");
        ok &= check(field_value(data, "radio") == "one", "checked radio should be collected");
        ok &= check(field_value(data, "hidden") == "secret", "hidden input should be collected");
        ok &= check(field_value(data, "area") == "line1", "textarea should be collected");
        ok &= check(field_value(data, "sel") == "b", "select should be collected");
        ok &= check(field_value(data, "go") == "Send", "the implicit submit button should be collected");
    }

    // Button submission and focus removal notification.
    {
        controls_container container;
        const auto doc = document::createFromString("<style>body{margin:0;font-size:16px;line-height:20px}</style>"
                                                    "<form id=f action='/go'>"
                                                    "<input id=t name=text value=hello>"
                                                    "<button id=b name=button value=value>Go</button>"
                                                    "</form>",
                                                    &container);
        doc->render(800);

        const auto form = doc->root()->select_one("#f");
        const auto b    = doc->root()->select_one("#b");
        container.clear();
        click_box(doc, container, b);
        ok &= check(container.submits.size() == 1 && field_value(container.submits.back(), "button") == "value",
                    "clicking a button should submit the form");
        ok &= check(container.focus_events.back().el == b, "the button should receive focus");

        container.clear();
        ok &= check(doc->set_focus(nullptr, false, container.redraw), "focus should be removable");
        ok &= check(container.focus_events.size() == 1 && !container.focus_events.back().el,
                    "removing the focus should notify the container with a null element");
    }

    // A button lays its content out instead of flattening it into a label.
    {
        controls_container container;
        const auto         doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}</style>"
            "<button id=b><img src=dot.png alt=Send><span id=s>Send <strong>now</strong></span></button>"
            "<button id=multi>a<br>b</button>"
            "<button id=single>a b</button>",
            &container);
        doc->render(800);

        const auto b      = doc->root()->select_one("#b");
        const auto s      = doc->root()->select_one("#s");
        const auto multi  = doc->root()->select_one("#multi");
        const auto single = doc->root()->select_one("#single");

        ok &= check(b && s && multi && single, "the button and its content should create elements");
        ok &= check(b && !b->is_replaced() && multi && !multi->is_replaced() && single && !single->is_replaced(),
                    "buttons should lay out their content instead of acting as replaced controls");
        ok &= check(s && s->parent() == b, "the span should stay inside the button");
        ok &= check(multi && single && multi->get_placement().height > single->get_placement().height,
                    "a line break inside a button should lay out two lines");
    }

    // Clicking the content of a submit button submits the form through the button.
    {
        controls_container container;
        const auto         doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}</style>"
            "<form id=f action='/go'>"
            "<button id=b name=button value=value><span id=s>Go <strong>now</strong></span></button>"
            "</form>",
            &container);
        doc->render(800);

        const auto b   = doc->root()->select_one("#b");
        const auto box = b ? b->get_placement() : position{};
        const int  x   = static_cast<int>(box.x + box.width / 2);
        const int  y   = static_cast<int>(box.y + box.height / 2);

        container.clear();
        doc->on_lbutton_down(x, y, x, y, container.redraw);
        const auto over  = doc->get_over_element();
        ok              &= check(over && over.get() != b.get() && over->is_ancestor(b),
                                 "the button content should be hit instead of the button itself");
        doc->on_lbutton_up(x, y, x, y, container.redraw);

        ok &= check(container.submits.size() == 1 && field_value(container.submits.back(), "button") == "value",
                    "clicking content inside a button should submit the form");
        ok &= check(!container.focus_events.empty() && container.focus_events.back().el == b,
                    "clicking content inside a button should focus the button");
    }

    // Placeholder rendering, ::placeholder styles and :placeholder-shown.
    {
        controls_container container;
        const auto         doc = document::createFromString("<style>body{margin:0;font-size:16px;line-height:20px}"
                                                            "input::placeholder{color:rgb(0,128,0)}"
                                                            "textarea::placeholder{color:rgb(0,0,255)}</style>"
                                                            "<input id=t placeholder='Type here'>"
                                                            "<input id=v placeholder='Type here' value='abc'>"
                                                            "<input id=pw type=password placeholder='Secret'>"
                                                            "<input id=num type=number placeholder='Number'>"
                                                            "<input id=cb type=checkbox placeholder='Check'>"
                                                            "<textarea id=ta placeholder='Notes'></textarea>",
                                                            &container);
        doc->render(800);

        const auto t = doc->root()->select_one("#t");

        container.clear();
        doc->draw(0, 0, 0, nullptr);

        const auto* placeholder  = find_text_draw(container, "Type here");
        ok                      &= check(placeholder != nullptr, "an empty text input should draw its placeholder");
        ok                      &= check(placeholder && placeholder->color == web_color(0, 128, 0),
                                         "input::placeholder colour should be applied");
        ok &= check(count_text_draws(container, "Type here") == 1, "only the empty input should draw the placeholder");
        ok &= check(find_text_draw(container, "abc") != nullptr, "a filled input should draw its value");
        ok &= check(find_text_draw(container, "Secret") != nullptr, "a password placeholder should not be masked");
        ok &= check(find_text_draw(container, "Number") == nullptr, "a number input should not draw a placeholder");
        ok &= check(find_text_draw(container, "Check") == nullptr, "a checkbox should not draw a placeholder");
        const auto* notes  = find_text_draw(container, "Notes");
        ok                &= check(notes != nullptr, "an empty textarea should draw its placeholder");
        ok &= check(notes && notes->color == web_color(0, 0, 255), "textarea::placeholder colour should be applied");

        ok &= check(matches(t, "input:placeholder-shown"),
                    "an empty input with a placeholder should match :placeholder-shown");
        ok &= check(!matches(doc->root()->select_one("#v"), "input:placeholder-shown"),
                    "a filled input should not match :placeholder-shown");
        ok &= check(matches(doc->root()->select_one("#ta"), "textarea:placeholder-shown"),
                    "an empty textarea with a placeholder should match :placeholder-shown");

        ok &= check(doc->set_focus(t, true, container.redraw), "the placeholder input should be focusable");
        text_control_data text;
        text.text   = "hello";
        text.caret  = 5;
        ok         &= check(static_cast<el_input*>(t.get())->update_focused(text),
                            "hiding the placeholder should report a style change");
        ok &= check(!matches(t, "input:placeholder-shown"), "a filled input should stop matching :placeholder-shown");
        container.clear();
        doc->draw(0, 0, 0, nullptr);
        ok &= check(find_text_draw(container, "Type here") == nullptr, "the placeholder should hide while typing");
        ok &= check(find_text_draw(container, "hello") != nullptr, "the typed value should be drawn");

        text.text.clear();
        text.caret  = 0;
        ok         &= check(static_cast<el_input*>(t.get())->update_focused(text),
                            "showing the placeholder should report a style change");
        ok &= check(matches(t, "input:placeholder-shown"), "clearing the value should restore :placeholder-shown");
        container.clear();
        doc->draw(0, 0, 0, nullptr);
        ok &= check(find_text_draw(container, "Type here") != nullptr,
                    "clearing the value should restore the placeholder");
    }

    // UA placeholder colour and focus-dependent ::placeholder rules.
    {
        controls_container container;
        const auto         doc = document::createFromString("<style>body{margin:0;font-size:16px;line-height:20px}"
                                                            "input:focus::placeholder{color:rgb(1,2,3)}</style>"
                                                            "<input id=t placeholder='Default'>",
                                                            &container);
        doc->render(800);

        const auto t = doc->root()->select_one("#t");

        container.clear();
        doc->draw(0, 0, 0, nullptr);
        const auto* default_draw  = find_text_draw(container, "Default");
        ok                       &= check(default_draw != nullptr, "the UA placeholder should be drawn");
        ok                       &= check(default_draw && default_draw->color == web_color(169, 169, 169),
                                          "the master stylesheet should give the placeholder the darkgray colour");

        ok &= check(doc->set_focus(t, true, container.redraw), "the input should be focusable");
        container.clear();
        doc->draw(0, 0, 0, nullptr);
        const auto* focused_draw  = find_text_draw(container, "Default");
        ok                       &= check(focused_draw && focused_draw->color == web_color(1, 2, 3),
                                          "input:focus::placeholder should override the UA colour");
    }

    // text-indent shifts text-like input content, caret and selection inside the content box.
    {
        controls_container container;
        const auto         doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}"
            "input{display:block;box-sizing:border-box;width:120px;height:30px;margin:0 0 4px 0;"
            "padding:4px 6px;border:1px solid #000;font-size:16px;color:rgb(10,20,30)}"
            "#pct{box-sizing:content-box;width:100px;padding:4px 0;text-indent:10%}"
            "#ph,#val{text-indent:10px}"
            "#neg{text-indent:-5px}"
            "#sel,#long{width:100px;padding:0;text-indent:10px}"
            "</style>"
            "<input id=ph placeholder='Alpha'>"
            "<input id=val value='Beta text'>"
            "<input id=pct value='Gamma'>"
            "<input id=neg value='Delta'>"
            "<input id=sel value='abcdef'>"
            "<input id=long value='abcdefghijklmnopqrst' placeholder='Long placeholder'>",
            &container);
        doc->render(800);

        const auto ph   = doc->root()->select_one("#ph");
        const auto val  = doc->root()->select_one("#val");
        const auto pct  = doc->root()->select_one("#pct");
        const auto neg  = doc->root()->select_one("#neg");
        const auto sel  = doc->root()->select_one("#sel");
        const auto lng  = doc->root()->select_one("#long");

        container.clear();
        doc->draw(0, 0, 0, nullptr);

        const auto* ph_draw  = find_text_draw(container, "Alpha");
        const auto* val_draw = find_text_draw(container, "Beta text");
        const auto* pct_draw = find_text_draw(container, "Gamma");
        const auto* neg_draw = find_text_draw(container, "Delta");
        ok &= check(ph_draw && ph_draw->pos.x == ph->get_placement().x + 10_px,
                    "a placeholder must be shifted by the input's text-indent inside its padding");
        ok &= check(val_draw && val_draw->pos.x == val->get_placement().x + 10_px,
                    "a typed value must be shifted by the input's text-indent");
        ok &= check(pct_draw && pct_draw->pos.x == pct->get_placement().x + 10_px,
                    "a percentage text-indent must resolve against the content width");
        ok &= check(neg_draw && neg_draw->pos.x == neg->get_placement().x - 5_px,
                    "a negative text-indent must shift the value left");

        ok &= check(doc->set_focus(sel, true, container.redraw), "the indented input should be focusable");
        text_control_data text;
        text.text            = "abcdef";
        text.caret           = 3;
        text.selection_start = 1;
        text.selection_end   = 3;
        doc->update_focused(text, container.redraw);
        container.clear();
        doc->draw(0, 0, 0, nullptr);

        const auto sel_box = sel->get_placement();
        const auto* sel_draw = find_text_draw(container, "abcdef");
        ok &= check(sel_draw && sel_draw->pos.x == sel_box.x + 10_px,
                    "focused input text must include text-indent in its position");
        const controls_container::fill_event* selection_fill = nullptr;
        const controls_container::fill_event* caret_fill     = nullptr;
        for(const auto& fill : container.solid_fills)
        {
            if(fill.color == web_color(0, 120, 215, 96) && fill.pos.width > 1_px)
            {
                selection_fill = &fill;
            }
            if(fill.color == web_color(10, 20, 30) && fill.pos.width == 1_px)
            {
                caret_fill = &fill;
            }
        }
        ok &= check(selection_fill && selection_fill->pos.x == sel_box.x + 18_px &&
                        selection_fill->pos.width == 16_px,
                    "the selection highlight must be shifted by the input's text-indent");
        ok &= check(caret_fill && caret_fill->pos.x == sel_box.x + 34_px,
                    "the caret must be shifted by the input's text-indent");

        ok &= check(doc->set_focus(lng, true, container.redraw), "the long indented input should be focusable");
        text.text            = "abcdefghijklmnopqrst";
        text.caret           = text.text.size();
        text.selection_start = text.selection_end = text.caret;
        doc->update_focused(text, container.redraw);
        container.clear();
        doc->draw(0, 0, 0, nullptr);

        const auto lng_box = lng->get_placement();
        const auto* long_draw = find_text_draw(container, "abcdefghijklmnopqrst");
        const controls_container::fill_event* long_caret = nullptr;
        for(const auto& fill : container.solid_fills)
        {
            if(fill.color == web_color(10, 20, 30) && fill.pos.width == 1_px)
            {
                long_caret = &fill;
            }
        }
        ok &= check(long_draw && long_draw->pos.x == lng_box.x - 63_px,
                    "scrolling a long value must include the text-indent in the content offset");
        ok &= check(long_caret && long_caret->pos.x == lng_box.x + 97_px,
                    "the caret at the end of a scrolled value must stay at the right content edge");

        text.text.clear();
        text.caret           = 0;
        text.selection_start = text.selection_end = 0;
        doc->update_focused(text, container.redraw);
        container.clear();
        doc->draw(0, 0, 0, nullptr);
        const auto* restored_placeholder = find_text_draw(container, "Long placeholder");
        ok &= check(restored_placeholder && restored_placeholder->pos.x == lng_box.x + 10_px,
                    "restoring a placeholder after scrolling must reset the scroll and keep the indent");
    }

    // Native checkbox/radio drawing delegates the full CSS border box to the container;
    // the container performs the centered-square/circle geometry for stretched controls.
    {
        controls_container container;
        const auto         doc = document::createFromString(
            "<style>body{margin:0;font-size:16px;line-height:20px}"
            "input[type=checkbox],input[type=radio]{display:block;margin:0;width:100px;height:40px}"
            "#tall,#tallr{width:40px;height:100px}</style>"
            "<input id=cb type=checkbox>"
            "<input id=rc type=radio>"
            "<input id=cb2 type=checkbox checked>"
            "<input id=rc2 type=radio checked>"
            "<input id=tall type=checkbox>"
            "<input id=tallr type=radio>",
            &container);
        doc->render(800);
        container.clear();
        container.border_draws.clear();
        doc->draw(0, 0, 0, nullptr);

        const auto has_draw = [](const std::vector<controls_container::control_draw_event>& draws, const position& box,
                                 bool checked, bool disabled) {
            return std::any_of(draws.begin(), draws.end(), [&](const auto& draw) {
                return draw.pos == box && draw.checked == checked && draw.disabled == disabled;
            });
        };

        ok &= check(container.checkbox_draws.size() == 3 && container.radio_draws.size() == 3,
                    "all auto checkbox/radio controls should ask the container to draw");
        ok &= check(has_draw(container.checkbox_draws, position(0_px, 0_px, 100_px, 40_px), false, false) &&
                        has_draw(container.checkbox_draws, position(0_px, 80_px, 100_px, 40_px), true, false) &&
                        has_draw(container.checkbox_draws, position(0_px, 160_px, 40_px, 100_px), false, false),
                    "checkbox draw callbacks should receive full CSS border boxes with checked state");
        ok &= check(has_draw(container.radio_draws, position(0_px, 40_px, 100_px, 40_px), false, false) &&
                        has_draw(container.radio_draws, position(0_px, 120_px, 100_px, 40_px), true, false) &&
                        has_draw(container.radio_draws, position(0_px, 260_px, 40_px, 100_px), false, false),
                    "radio draw callbacks should receive full CSS border boxes with checked state");
        ok &= check(container.border_draws.empty() && container.solid_fills.empty(),
                    "native controls should not paint CSS borders/backgrounds by default");
    }

    // appearance supports only none/auto, defaults to auto, and follows CSS-wide keywords.
    {
        controls_container container;
        const auto         doc =
            document::createFromString("<style>"
                                       "body{margin:0}"
                                       "#none{appearance:none}"
                                       "#auto{appearance:auto}"
                                       "#legacy{appearance:checkbox}"
                                       "#none_then_legacy{appearance:none;appearance:textfield}"
                                       "#legacy_then_none{appearance:textfield;appearance:none}"
                                       "#parent{appearance:none}"
                                       "#inherit{appearance:inherit}"
                                       "#initial{appearance:initial}"
                                       "#unset{appearance:unset}"
                                       "</style>"
                                       "<input id=default type=checkbox>"
                                       "<input id=none type=checkbox>"
                                       "<input id=auto type=checkbox>"
                                       "<input id=legacy type=checkbox>"
                                       "<input id=none_then_legacy type=checkbox>"
                                       "<input id=legacy_then_none type=checkbox>"
                                       "<div id=parent>"
                                       "<input id=inherit type=checkbox>"
                                       "<input id=initial type=checkbox>"
                                       "<input id=unset type=checkbox>"
                                       "</div>"
                                       "<div id=noncontrol style='appearance:none;width:37px;height:19px'></div>",
                                       &container);
        doc->render(800);
        const auto appearance_of = [&](const char* selector) {
            return doc->root()->select_one(selector)->css().get_appearance();
        };
        ok &= check(appearance_of("#default") == appearance_auto, "appearance should default to auto");
        ok &= check(appearance_of("#none") == appearance_none, "appearance:none should be parsed");
        ok &= check(appearance_of("#auto") == appearance_auto, "appearance:auto should be parsed");
        ok &= check(appearance_of("#legacy") == appearance_auto, "legacy appearance keywords should be ignored");
        ok &= check(appearance_of("#none_then_legacy") == appearance_none,
                    "an invalid legacy appearance value should not override an earlier valid value");
        ok &= check(appearance_of("#legacy_then_none") == appearance_none,
                    "a valid appearance value after an ignored legacy value should apply");
        ok &= check(appearance_of("#inherit") == appearance_none,
                    "appearance:inherit should take the parent's computed value");
        ok &= check(appearance_of("#initial") == appearance_auto && appearance_of("#unset") == appearance_auto,
                    "appearance:initial and unset should reset to auto");
        const auto noncontrol = doc->root()->select_one("#noncontrol");
        ok &= check(noncontrol && noncontrol->css().get_appearance() == appearance_none &&
                        noncontrol->get_placement().width == 37_px && noncontrol->get_placement().height == 19_px,
                    "appearance on a non-control should not change its layout");
    }

    // appearance:none suppresses native container drawing; CSS styles it, and without CSS it is invisible.
    {
        controls_container container;
        const auto         doc = document::createFromString(
            "<style>"
            "body{margin:0;font:16px/20px sans-serif}"
            "input:not([type=checkbox]):not([type=radio]),select,textarea,button{display:block;margin:0;padding:0;"
            "box-sizing:border-box;border:1px solid #000;background:#fff;color:#000;font:16px/20px sans-serif}"
            "input[type=checkbox],input[type=radio]{display:block;margin:0;width:40px;height:40px;box-sizing:border-"
            "box}"
            ".auto{appearance:auto}"
            ".none{appearance:none}"
            ".boxed{border:1px solid #000;background:#fff}"
            "#wide_none{width:100px;height:40px;border-radius:50%;border:1px solid #000;background:#fff}"
            "select{width:240px;height:32px}"
            "textarea{width:120px;height:48px}"
            "</style>"
            "<input id=cb_auto class=auto type=checkbox checked>"
            "<input id=cb_auto_unchecked class=auto type=checkbox>"
            "<input id=cb_auto_disabled class=auto type=checkbox checked disabled>"
            "<input id=radio_auto class=auto type=radio checked>"
            "<input id=radio_auto_unchecked class=auto type=radio>"
            "<input id=radio_auto_disabled class=auto type=radio disabled>"
            "<input id=legacy style='appearance:textfield' type=checkbox checked>"
            "<input id=cb_none class=none type=checkbox checked>"
            "<input id=radio_none class=none type=radio checked>"
            "<input id=cb_none_css class='none boxed' type=checkbox checked>"
            "<input id=radio_none_css class='none boxed' type=radio checked>"
            "<input id=wide_none class='none' type=checkbox checked>"
            "<input id=txt_none class=none value=Hello>"
            "<input id=ph_none class=none placeholder=Hint>"
            "<textarea id=ta_none class=none>Notes</textarea>"
            "<button id=btn_none class=none>Action</button>"
            "<select id=sel_none class=none><option>One</option><option selected>Selected</option></select>"
            "<select id=sel_auto class=auto><option>One</option><option selected>Selected</option></select>"
            "<select id=list_none class=none multiple size=2><option selected>Alpha</option>"
            "<option>Beta</option></select>",
            &container);
        doc->render(800);
        container.clear();
        container.border_draws.clear();
        doc->draw(0, 0, 0, nullptr);

        const auto find_border = [&](const position& box) -> const controls_container::border_event* {
            const auto it = std::find_if(container.border_draws.begin(), container.border_draws.end(),
                                         [&](const auto& draw) { return draw.pos == box; });
            return it == container.border_draws.end() ? nullptr : &*it;
        };
        const auto has_fill = [&](const position& box) {
            return std::any_of(container.solid_fills.begin(), container.solid_fills.end(),
                               [&](const auto& fill) { return fill.pos == box; });
        };
        const auto has_control_draw = [&](const std::vector<controls_container::control_draw_event>& draws,
                                          const element::ptr& el, bool checked, bool disabled) {
            auto box = el->get_placement();
            box.round();
            return std::any_of(draws.begin(), draws.end(), [&](const auto& draw) {
                return draw.pos == box && draw.checked == checked && draw.disabled == disabled;
            });
        };
        const auto boxed_border_box = [](const element::ptr& el) {
            const auto content = el->get_placement();
            return position(content.x - 1_px, content.y - 1_px, content.width + 2_px, content.height + 2_px);
        };

        const auto cb_auto              = doc->root()->select_one("#cb_auto");
        const auto cb_auto_unchecked    = doc->root()->select_one("#cb_auto_unchecked");
        const auto cb_auto_disabled     = doc->root()->select_one("#cb_auto_disabled");
        const auto radio_auto           = doc->root()->select_one("#radio_auto");
        const auto radio_auto_unchecked = doc->root()->select_one("#radio_auto_unchecked");
        const auto radio_auto_disabled  = doc->root()->select_one("#radio_auto_disabled");
        const auto legacy               = doc->root()->select_one("#legacy");
        const auto cb_none              = doc->root()->select_one("#cb_none");
        const auto radio_none           = doc->root()->select_one("#radio_none");
        const auto cb_none_css          = doc->root()->select_one("#cb_none_css");
        const auto radio_none_css       = doc->root()->select_one("#radio_none_css");
        const auto wide_none            = doc->root()->select_one("#wide_none");
        const auto sel_none             = doc->root()->select_one("#sel_none");
        const auto sel_auto             = doc->root()->select_one("#sel_auto");

        ok &= check(cb_auto && cb_auto_unchecked && cb_auto_disabled && radio_auto && radio_auto_unchecked &&
                        radio_auto_disabled && legacy && cb_none && radio_none && cb_none_css && radio_none_css &&
                        wide_none && sel_none && sel_auto,
                    "appearance test controls should exist");

        ok &= check(container.checkbox_draws.size() == 4 &&
                        has_control_draw(container.checkbox_draws, cb_auto, true, false) &&
                        has_control_draw(container.checkbox_draws, cb_auto_unchecked, false, false) &&
                        has_control_draw(container.checkbox_draws, cb_auto_disabled, true, true) &&
                        has_control_draw(container.checkbox_draws, legacy, true, false),
                    "appearance:auto should draw every checkbox with its checked/disabled state");
        ok &= check(container.radio_draws.size() == 3 &&
                        has_control_draw(container.radio_draws, radio_auto, true, false) &&
                        has_control_draw(container.radio_draws, radio_auto_unchecked, false, false) &&
                        has_control_draw(container.radio_draws, radio_auto_disabled, false, true),
                    "appearance:auto should draw every radio with its checked/disabled state");

        const auto cb_none_box     = cb_none->get_placement();
        const auto radio_none_box  = radio_none->get_placement();
        ok                        &= check(find_border(cb_none_box) == nullptr && !has_fill(cb_none_box) &&
                                               find_border(radio_none_box) == nullptr && !has_fill(radio_none_box),
                                           "unstyled appearance:none checkbox/radio should be invisible");

        const auto cb_css_box    = boxed_border_box(cb_none_css);
        const auto radio_css_box = boxed_border_box(radio_none_css);
        ok &= check(find_border(cb_css_box) && has_fill(cb_css_box) && find_border(radio_css_box) &&
                        has_fill(radio_css_box),
                    "appearance:none checkbox/radio should use author CSS border and background");
        ok &= check(container.checkbox_draws.size() == 4 && container.radio_draws.size() == 3,
                    "appearance:none controls should not invoke native container drawing");

        const auto  wide_box  = boxed_border_box(wide_none);
        const auto* wide_bdr  = find_border(wide_box);
        ok                   &= check(wide_bdr && has_fill(wide_box) && wide_bdr->borders.left.width == 1_px &&
                                          wide_bdr->borders.top.width == 1_px,
                                      "appearance:none should paint the full CSS border box");
        if(wide_bdr)
        {
            const auto has_radius = [&](pixel_t x, pixel_t y) {
                const auto& r = wide_bdr->borders.radius;
                return r.top_left_x == x && r.top_left_y == y && r.top_right_x == x && r.top_right_y == y &&
                       r.bottom_right_x == x && r.bottom_right_y == y && r.bottom_left_x == x && r.bottom_left_y == y;
            };
            ok &= check(has_radius(50_px, 20_px),
                        "appearance:none checkbox radius should resolve against the full CSS box");
        }

        ok &= check(container.marker_draws.size() == 1,
                    "appearance:none should suppress the combobox marker while auto keeps it");
        ok &= check(find_text_draw(container, "Hello") != nullptr,
                    "appearance:none should preserve text input value drawing");
        ok &=
            check(find_text_draw(container, "Hint") != nullptr, "appearance:none should preserve placeholder drawing");
        ok &= check(find_text_draw(container, "Notes") != nullptr,
                    "appearance:none should preserve textarea text drawing");
        ok &= check(find_text_draw(container, "Action") != nullptr,
                    "appearance:none should preserve button content drawing");
        ok &= check(find_text_draw(container, "Alpha") != nullptr && find_text_draw(container, "Beta") != nullptr,
                    "appearance:none should preserve listbox option rows");

        std::vector<pixel_t> selected_widths;
        for(const auto& draw : container.text_draws)
        {
            if(draw.text == "Selected")
            {
                selected_widths.push_back(draw.pos.width);
            }
        }
        ok &= check(selected_widths.size() == 2, "both auto and none comboboxes should draw the selected label");
        if(selected_widths.size() == 2)
        {
            const auto full_width   = std::max(selected_widths[0], selected_widths[1]);
            const auto narrow_width = std::min(selected_widths[0], selected_widths[1]);
            ok &= check(sel_none && full_width == sel_none->get_placement().width && full_width - narrow_width == 22_px,
                        "appearance:none combobox text should use the full content width without an arrow "
                        "reservation");
        }
    }

    // Built-in styles alone must leave appearance:none controls invisible.
    {
        controls_container container;
        const auto         doc =
            document::createFromString("<input id=cb style='appearance:none' type=checkbox checked>"
                                       "<input id=r style='appearance:none' type=radio checked>"
                                       "<input id=cb_disabled style='appearance:none' type=checkbox checked disabled>"
                                       "<input id=r_disabled style='appearance:none' type=radio checked disabled>",
                                       &container);
        doc->render(800);
        container.clear();
        container.border_draws.clear();
        doc->draw(0, 0, 0, nullptr);

        const auto cb          = doc->root()->select_one("#cb");
        const auto r           = doc->root()->select_one("#r");
        const auto cb_disabled = doc->root()->select_one("#cb_disabled");
        const auto r_disabled  = doc->root()->select_one("#r_disabled");
        ok &= check(cb && r && cb_disabled && r_disabled, "unstyled appearance controls should exist");
        ok &= check(container.checkbox_draws.empty() && container.radio_draws.empty(),
                    "appearance:none should not call the native control draw callbacks");
        ok &= check(container.border_draws.empty(), "unstyled appearance:none controls should not paint borders");
        const auto has_fill = [&](const element::ptr& el) {
            const auto box = el->get_placement();
            return std::any_of(container.solid_fills.begin(), container.solid_fills.end(),
                               [&](const auto& fill) { return fill.pos == box; });
        };
        ok &= check(cb && r && cb_disabled && r_disabled && !has_fill(cb) && !has_fill(r) && !has_fill(cb_disabled) &&
                        !has_fill(r_disabled),
                    "unstyled appearance:none controls should not paint a background");
        ok &= check(cb && r && cb->get_placement().width == 13_px && cb->get_placement().height == 13_px &&
                        r->get_placement().width == 13_px && r->get_placement().height == 13_px &&
                        cb_disabled->get_placement().width == 13_px && cb_disabled->get_placement().height == 13_px &&
                        r_disabled->get_placement().width == 13_px && r_disabled->get_placement().height == 13_px,
                    "appearance:none should still use the default container size");
    }

    // Default checkbox/radio sizes come from the container, with per-axis CSS overrides.
    {
        controls_container container;
        container.checkbox_size = {20_px, 30_px};
        container.radio_size    = {24_px, 24_px};
        const auto doc = document::createFromString("<style>body{margin:0}input{display:inline-block}</style>"
                                                    "<input id=cb_default type=checkbox>"
                                                    "<input id=cb_width style='width:50px' type=checkbox>"
                                                    "<input id=cb_height style='height:60px' type=checkbox>"
                                                    "<input id=cb_both style='width:70px;height:80px' type=checkbox>"
                                                    "<input id=r_default type=radio>"
                                                    "<input id=r_width style='width:52px' type=radio>"
                                                    "<input id=r_height style='height:64px' type=radio>"
                                                    "<input id=r_both style='width:74px;height:86px' type=radio>",
                                                    &container);
        doc->render(800);

        const auto box  = [&](const char* selector) { return doc->root()->select_one(selector)->get_placement(); };
        ok             &= check(box("#cb_default").width == 20_px && box("#cb_default").height == 30_px,
                                "checkbox default size should come from get_checkbox_size");
        ok             &= check(box("#cb_width").width == 50_px && box("#cb_width").height == 30_px,
                                "CSS width should override only the checkbox default width");
        ok             &= check(box("#cb_height").width == 20_px && box("#cb_height").height == 60_px,
                                "CSS height should override only the checkbox default height");
        ok             &= check(box("#cb_both").width == 70_px && box("#cb_both").height == 80_px,
                                "CSS width/height should override both checkbox defaults");
        ok             &= check(box("#r_default").width == 24_px && box("#r_default").height == 24_px,
                                "radio default size should come from get_radio_size");
        ok             &= check(box("#r_width").width == 52_px && box("#r_width").height == 24_px,
                                "CSS width should override only the radio default width");
        ok             &= check(box("#r_height").width == 24_px && box("#r_height").height == 64_px,
                                "CSS height should override only the radio default height");
        ok             &= check(box("#r_both").width == 74_px && box("#r_both").height == 86_px,
                                "CSS width/height should override both radio defaults");
    }

    // Controls are sized by their CSS box: border-box sizes, min/max bounds and no
    // aspect-ratio coupling between width and height.
    {
        controls_container container;
        const auto         doc =
            document::createFromString("<style>body{margin:0;font-size:16px}"
                                       "input,button{display:block;margin:0;padding:5px 8px;border:1px solid #000}"
                                       "input,button{box-sizing:border-box}"
                                       "#box{width:300px}"
                                       "#in{width:100%;height:32px}"
                                       "#minh{min-height:40px;width:100px}"
                                       "#minh_fixed{min-height:40px;width:100px;height:20px}"
                                       "#maxw{width:200px;max-width:100px;height:20px}"
                                       "#no_ratio{width:640px;height:auto;font-size:16px}"
                                       "</style>"
                                       "<div id=box><input id=in value=x></div>"
                                       "<button id=minh>Min</button>"
                                       "<button id=minh_fixed>Min</button>"
                                       "<input id=maxw value=m>"
                                       "<input id=no_ratio value=r>"
                                       "<button id=label>Submit</button>",
                                       &container);
        doc->render(800);

        const auto in         = doc->root()->select_one("#in");
        const auto minh       = doc->root()->select_one("#minh");
        const auto minh_fixed = doc->root()->select_one("#minh_fixed");
        const auto maxw       = doc->root()->select_one("#maxw");
        const auto no_ratio   = doc->root()->select_one("#no_ratio");
        const auto label      = doc->root()->select_one("#label");

        ok &= check(in && minh && minh_fixed && maxw && no_ratio && label, "sizing controls should exist");
        // 300px wide container, box-sizing:border-box, 8px paddings and 1px borders on each side.
        ok &= check(in->get_placement().width == 282_px, "a border-box input must not add its padding to the width");
        ok &= check(in->get_placement().height == 20_px, "a border-box input must not add its padding to the height");
        ok &= check(minh->get_placement().height == 28_px, "min-height must apply to a control with an auto height");
        ok &= check(minh_fixed->get_placement().height == 28_px, "min-height must win over a smaller height");
        ok &= check(maxw->get_placement().width == 82_px, "max-width must clamp a definite width");
        ok &= check(no_ratio->get_placement().height == 16_px,
                    "the width of a control must not scale its intrinsic height");
        ok &= check(label->get_placement().width == 48_px,
                    "a button content width must be the label width (6 chars * 8px, no extra padding)");
    }

    // A combobox sizes itself from its intrinsic line height plus padding and borders,
    // so author padding must not collapse the content box and clip its label.
    {
        controls_container container;
        const auto         doc = document::createFromString(
            "<style>body{margin:0;font-size:16px}"
            "select{display:block;font-size:14px;padding:6px 10px;border:1px solid #333;font-family:inherit}"
            "#fixed{height:32px}</style>"
            "<select id=auto><option>Select Category</option><option>.NET</option></select>"
            "<select id=fixed><option>Select Category</option></select>",
            &container);
        doc->render(800);

        const auto auto_sel  = doc->root()->select_one("#auto");
        const auto fixed_sel = doc->root()->select_one("#fixed");
        ok &= check(auto_sel && auto_sel->get_placement().height == 14_px && auto_sel->get_render_item() &&
                        auto_sel->get_render_item()->height() == 28_px,
                    "a padded select must keep the full intrinsic line height in its content box");
        ok &= check(fixed_sel && fixed_sel->get_placement().height == 18_px && fixed_sel->get_render_item() &&
                        fixed_sel->get_render_item()->height() == 32_px,
                    "an explicit select height must still override the intrinsic auto height");
    }

    // The combobox marker ignores padding: it is anchored to the padding-box right edge and
    // centred in the border box, like Chrome's native menulist marker.
    {
        controls_container container;
        const auto         doc =
            document::createFromString("<style>body{margin:0;font-size:16px}"
                                       "select{display:block;box-sizing:border-box;width:200px;height:40px;margin:0;"
                                       "border:1px solid #000;font-family:inherit}"
                                       "#p0{padding:0}"
                                       "#pr{padding:0 30px 0 0}"
                                       "#pt{padding:20px 0 0 0}"
                                       "#pb{padding:0 0 20px 0}"
                                       "#pl{padding:0 0 0 30px}</style>"
                                       "<select id=p0><option>A</option></select>"
                                       "<select id=pr><option>A</option></select>"
                                       "<select id=pt><option>A</option></select>"
                                       "<select id=pb><option>A</option></select>"
                                       "<select id=pl><option>A</option></select>",
                                       &container);
        doc->render(800);
        container.clear();
        doc->draw(0, 0, 0, nullptr);

        ok &= check(container.marker_draws.size() == 5, "every combobox should draw one marker");
        if(container.marker_draws.size() == 5)
        {
            const char*        ids[] = {"#p0", "#pr", "#pt", "#pb", "#pl"};
            litehtml::position base_padding{};
            litehtml::position base_border{};
            for(size_t i = 0; i < 5; ++i)
            {
                const auto sel  = doc->root()->select_one(ids[i]);
                const auto ri   = sel ? sel->get_render_item() : nullptr;
                ok             &= check(sel && ri, "padded select controls should render");
                if(!sel || !ri)
                {
                    continue;
                }

                litehtml::position padding_box  = sel->get_placement();
                padding_box                    += ri->get_paddings();
                litehtml::position border_box   = padding_box;
                border_box                     += ri->get_borders();

                const auto& marker = container.marker_draws[i];
                ok &= check(marker.clip == padding_box, "the combobox marker clip must cover the padding box");
                ok &= check(marker.pos.x >= padding_box.x && marker.pos.right() <= padding_box.right() &&
                                marker.pos.y >= padding_box.y && marker.pos.bottom() <= padding_box.bottom(),
                            "the combobox marker must stay inside the padding box");

                if(i == 0)
                {
                    base_padding = padding_box;
                    base_border  = border_box;
                } else
                {
                    const auto& base  = container.marker_draws[0];
                    ok               &= check(marker.pos.x - padding_box.right() == base.pos.x - base_padding.right(),
                                              "padding must not shift the combobox marker horizontally");
                    ok               &= check(marker.pos.y - border_box.y == base.pos.y - base_border.y,
                                              "padding must not shift the combobox marker vertically");
                }
            }
        }
    }

    // Zero computed font sizes are valid CSS and must not pass a null font to the container.
    {
        controls_container container;
        const auto         doc = document::createFromString(
            "<style>body{margin:0;font-size:16px}"
            "input,textarea,select{display:block;width:200px;height:40px;font-size:0;margin-bottom:4px}"
            "</style>"
            "<input id=value value='value text'>"
            "<input id=placeholder placeholder='placeholder text'>"
            "<input id=button type=button value='button text'>"
            "<textarea id=notes>textarea text</textarea>"
            "<select id=choice><option selected>select text</option></select>",
            &container);
        doc->render(800);
        const auto value = doc->root()->select_one("#value");
        ok &= check(value && value->css().get_font_size() == 0_px && value->css().get_font() == 0,
                    "font-size:0 controls should compute a null font");
        container.clear();
        doc->draw(0, 0, 0, nullptr);
        ok &= check(container.text_draws.empty(),
                    "zero-font controls should skip text drawing instead of passing a null font");
    }

    if(ok)
    {
        std::cout << "All controls tests passed\n";
    }
    return ok ? 0 : 1;
}
