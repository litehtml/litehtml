#ifndef LITEHTML_STYLE_H
#define LITEHTML_STYLE_H

#include "background.h"
#include "box_shadow.h"
#include "css_length.h"
#include "transform.h"
#include "css_grid.h"
#include "css_position.h"
#include "css_quotes.h"
#include "css_scrollbar.h"
#include "css_tokenizer.h"
#include "gradient.h"
#include "svg_paint.h"
#include "web_color.h"
#include <algorithm>
#include <cstdint>
#include <functional>
#include <optional>
#include <stdexcept>

namespace litehtml
{
    struct invalid
    {
    }; // indicates "not found" condition in style::get_property
    struct inherit
    {
    }; // "inherit" was specified as the value of this property
    struct initial_value
    {
    }; // "initial" was specified as the value of this property
    struct unset_value
    {
    }; // "unset" was specified as the value of this property

    // https://drafts.csswg.org/css-cascade-5/#cascade-sort
    // Cascade scopes (origins and other separately sorted sources) in ascending precedence. Declarations from
    // different scopes are compared only by scope, so cascade layers stay local to their own stylesheet tree.
    enum cascade_scope : std::uint32_t
    {
        cascade_scope_user_agent = 0,
        cascade_scope_presentational_hints,
        cascade_scope_author,
        cascade_scope_inline,
        cascade_scope_user,
    };

    struct property_value
        : variant<invalid, inherit, initial_value, unset_value, int, std::optional<int>, int_vector, css_length,
                  length_vector, float, web_color, color_vector, std::vector<image>, std::string,
                  std::vector<std::string>, size_vector, css_token_vector, grid_track_list, grid_track_size,
                  grid_line, grid_template_areas, css_quotes, svg_paint, text_shadow_vector, transform_vector,
                  scrollbar_colors, css_aspect_ratio>
    {
        bool                     m_important = false;
        bool                     m_has_var   = false; // css_token_vector, parsing is delayed because of var()
        std::optional<string_id> m_var_shorthand;
        // Declaration order within the style. It keeps shorthand/longhand cascade order when
        // styles are combined and when var() declarations are parsed later.
        std::uint32_t m_order = 0;
        // Cascade origin and cascade layer of the declaration, see style::m_cascade_scope and
        // style::m_cascade_rank.
        std::uint32_t m_cascade_scope = cascade_scope_author;
        std::uint32_t m_cascade_rank  = 0;

        property_value() = default;
        template <class T>
        property_value(const T& val, bool important, bool has_var = false) :
            base(val),
            m_important(important),
            m_has_var(has_var)
        {
        }
    };

    class html_tag;

    // Compact sorted flat map for CSS properties on a style block. Most rules and elements hold
    // 1-16 properties; a contiguous sorted vector avoids per-node hash-table allocations and
    // keeps find_property() and ~style() L1-cache-friendly.
    class props_map
    {
      public:
        using value_type     = std::pair<string_id, property_value>;
        using container_type = std::vector<value_type>;
        using iterator       = container_type::iterator;
        using const_iterator = container_type::const_iterator;

        iterator begin() noexcept
        {
            return m_entries.begin();
        }
        iterator end() noexcept
        {
            return m_entries.end();
        }
        const_iterator begin() const noexcept
        {
            return m_entries.begin();
        }
        const_iterator end() const noexcept
        {
            return m_entries.end();
        }
        bool empty() const noexcept
        {
            return m_entries.empty();
        }
        std::size_t size() const noexcept
        {
            return m_entries.size();
        }
        void clear() noexcept
        {
            m_entries.clear();
        }
        void reserve(std::size_t n)
        {
            m_entries.reserve(n);
        }

        iterator find(string_id key) noexcept
        {
            auto it = lower_bound_key(m_entries.begin(), m_entries.end(), key);
            return (it != m_entries.end() && it->first == key) ? it : m_entries.end();
        }

        const_iterator find(string_id key) const noexcept
        {
            auto it = lower_bound_key(m_entries.begin(), m_entries.end(), key);
            return (it != m_entries.end() && it->first == key) ? it : m_entries.end();
        }

        std::size_t count(string_id key) const noexcept
        {
            return find(key) != m_entries.end() ? 1 : 0;
        }

        property_value& at(string_id key)
        {
            auto it = find(key);
            if(it == m_entries.end())
            {
                throw std::out_of_range("props_map::at");
            }
            return it->second;
        }

        const property_value& at(string_id key) const
        {
            auto it = find(key);
            if(it == m_entries.end())
            {
                throw std::out_of_range("props_map::at");
            }
            return it->second;
        }

        property_value& operator[](string_id key)
        {
            auto it = lower_bound_key(m_entries.begin(), m_entries.end(), key);
            if(it != m_entries.end() && it->first == key)
            {
                return it->second;
            }
            return m_entries.emplace(it, key, property_value{})->second;
        }

        iterator erase(iterator pos)
        {
            return m_entries.erase(pos);
        }

        std::size_t erase(string_id key)
        {
            auto it = find(key);
            if(it == m_entries.end())
            {
                return 0;
            }
            m_entries.erase(it);
            return 1;
        }

      private:
        template <class Iter> static Iter lower_bound_key(Iter first, Iter last, string_id key) noexcept
        {
            const auto n = last - first;
            if(n <= 8)
            {
                while(first != last && first->first < key)
                {
                    ++first;
                }
                return first;
            }
            return std::lower_bound(first, last, key, [](const value_type& a, string_id k) { return a.first < k; });
        }

        container_type m_entries;
    };

    // Parsed value of one <mask-layer> in the mask shorthand.
    struct mask_layer_value
    {
        image      source;
        css_length position_x{0, css_units_percentage};
        css_length position_y{0, css_units_percentage};
        css_size   size{css_length::predef_value(background_size_auto), css_length::predef_value(background_size_auto)};
        background_repeat repeat    = background_repeat_repeat;
        int               origin    = mask_box_border;
        int               clip      = mask_box_border;
        mask_mode         mode      = mask_mode_match_source;
        mask_composite    composite = mask_composite_add;
    };

    struct raw_declaration;

    // represents a style block, eg. "color: black; display: inline"
    class style
    {
      public:
        using ptr    = std::shared_ptr<style>;
        using vector = std::vector<style::ptr>;

      private:
        props_map     m_properties;
        std::uint32_t m_next_order = 0;
        // Set when a direction-sensitive logical inline property (margin-inline-start, ...) is stored.
        // find_property() then has to consult the logical counterpart of a physical property.
        bool m_has_logical_inline = false;
        // Set while at least one declaration still contains a var() reference.
        bool m_has_var_properties = false;
        // Set when any background/mask layer longhand is stored. Elements without one keep the
        // layer lists empty, which background::get_layer()/mask::get_layer() treat as the initial values.
        bool                                   m_has_background_layers = false;
        bool                                   m_has_mask_layers       = false;
        static std::map<string_id, css_values> m_valid_values;

      public:
        // Cascade data of the rules being parsed or combined: the origin scope of the declarations and their
        // position in the flattened cascade layer order (see css::sort_selectors). A higher rank means the layer
        // comes later, so it wins for normal declarations and loses for !important ones. Every declaration added
        // to this style is stamped with these values.
        std::uint32_t m_cascade_scope = cascade_scope_author;
        std::uint32_t m_cascade_rank  = 0;

        void add(const css_token_vector& tokens, const std::string& baseurl = "",
                 document_container* container = nullptr, document_mode mode = no_quirks_mode);
        void add(const std::string& txt, const std::string& baseurl = "", document_container* container = nullptr,
                 document_mode mode = no_quirks_mode);
        void add_declarations(std::vector<raw_declaration>& decls, const std::string& baseurl = "",
                              document_container* container = nullptr, document_mode mode = no_quirks_mode);

        void add_property(string_id name, const css_token_vector& tokens, const std::string& baseurl = "",
                          bool important = false, document_container* container = nullptr);
        void add_property(string_id name, const std::string& val, const std::string& baseurl = "",
                          bool important = false, document_container* container = nullptr);

        const property_value* find_property(string_id name) const;
        const property_value* find_property(string_id name, css_direction direction) const;
        const property_value& get_property(string_id name) const;

        bool empty() const
        {
            return m_properties.empty();
        }
        bool has_background_layers() const
        {
            return m_has_background_layers;
        }
        bool has_mask_layers() const
        {
            return m_has_mask_layers;
        }

        void combine(const style& src);
        // Adds only the declarations of src for which keep returns true. Used by pseudo-elements
        // that accept a limited set of properties, such as ::selection.
        void combine(const style& src, const std::function<bool(string_id)>& keep);
        void clear()
        {
            m_properties.clear();
            m_next_order            = 0;
            m_has_logical_inline    = false;
            m_has_var_properties    = false;
            m_has_background_layers = false;
            m_has_mask_layers       = false;
        }

        void subst_vars(const html_tag* el);

      private:
        void inherit_property(string_id name, bool important);
        void add_property_value(string_id name, const css_token_vector& tokens, const std::string& baseurl,
                                bool important, document_container* container);
        void add_css_wide_keyword(string_id name, const property_value& value);

        void parse_background(const css_token_vector& tokens, const std::string& baseurl, bool important,
                              document_container* container);
        bool parse_bg_layer(const css_token_vector& tokens, document_container* container, background& bg,
                            bool final_layer);
        // parse the value of background-image property, which is comma-separated list of <bg-image>s
        void parse_background_image(const css_token_vector& tokens, const std::string& baseurl, bool important,
                                    document_container* container);

        // parse comma-separated list of keywords
        void parse_keyword_comma_list(string_id name, const css_token_vector& tokens, bool important);
        void parse_background_position(const css_token_vector& tokens, bool important);
        void parse_background_size(const css_token_vector& tokens, bool important);

        void parse_mask(const css_token_vector& tokens, const std::string& baseurl, bool important,
                        document_container* container);
        bool parse_mask_layer(const css_token_vector& tokens, document_container* container, mask_layer_value& layer);
        void parse_mask_image(const css_token_vector& tokens, const std::string& baseurl, bool important,
                              document_container* container);
        void parse_mask_position(const css_token_vector& tokens, bool important);
        void parse_mask_size(const css_token_vector& tokens, bool important);

        void parse_border(const css_token_vector& tokens, bool important, document_container* container);
        void parse_border_side(string_id name, const css_token_vector& tokens, bool important,
                               document_container* container);
        void parse_border_radius(const css_token_vector& tokens, bool important);
        void parse_outline(const css_token_vector& tokens, bool important, document_container* container);
        void parse_box_shadow(const css_token_vector& tokens, bool important, document_container* container);
        void parse_text_shadow(const css_token_vector& tokens, bool important, document_container* container);
        void parse_transform_origin(const css_token_vector& tokens, bool important);

        bool parse_list_style_image(const css_token& tok, std::string& url);
        void parse_list_style(const css_token_vector& tokens, const std::string& baseurl, bool important);

        void parse_font(css_token_vector tokens, bool important);
        void parse_text_decoration(const css_token_vector& tokens, bool important, document_container* container);
        bool parse_text_decoration_color(const css_token& token, bool important, document_container* container);
        void parse_text_decoration_line(const css_token_vector& tokens, bool important);

        void parse_text_emphasis(const css_token_vector& tokens, bool important, document_container* container);
        bool parse_text_emphasis_color(const css_token& token, bool important, document_container* container);
        void parse_text_emphasis_position(const css_token_vector& tokens, bool important);

        void parse_flex_flow(const css_token_vector& tokens, bool important);
        void parse_flex(const css_token_vector& tokens, bool important);
        void parse_align_self(string_id name, const css_token_vector& tokens, bool important);
        void parse_align_content(string_id name, const css_token_vector& tokens, bool important);
        void parse_grid(string_id name, const css_token_vector& tokens, bool important);
        void parse_columns(const css_token_vector& tokens, bool important);
        void parse_column_rule(const css_token_vector& tokens, bool important, document_container* container);

        std::vector<string_id> ordered_property_names() const;
        void                   add_parsed_property(string_id name, const property_value& propval);
        void add_length_property(string_id name, const css_token& val, const css_values& keywords, int options,
                                 bool important);
        void add_sizing_property(string_id name, const css_token& val, const css_values& keywords, bool important);
        template <class T> void add_four_properties(string_id top_name, T val[4], int n, bool important);
        void                    remove_property(string_id name, bool important);
    };

    // True for the properties the ::selection pseudo-element can style: color, background-color
    // and text-decoration (the longhands it expands to).
    bool is_selection_property(string_id name);

    bool parse_url(const css_token& token, std::string& url);
    bool parse_length(const css_token& tok, css_length& length, int options, css_values keywords = {});
    bool parse_angle(const css_token& tok, float& angle, bool percents_allowed = false);
    bool parse_bg_position(const css_token_vector& tokens, int& index, css_length& x, css_length& y,
                           bool convert_keywords_to_percents);

    template <typename Enum>
    bool parse_keyword(const css_token& tok, Enum& val, css_values keywords, int first_keyword_value = 0)
    {
        auto idx = keywords.value_index(tok.ident());
        if(!idx.has_value())
        {
            return false;
        }
        val = static_cast<Enum>(first_keyword_value + *idx);
        return true;
    }

} // namespace litehtml

#endif // LITEHTML_STYLE_H
