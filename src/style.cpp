#include "css_values.h"
#include "gradient.h"
#include "html.h"
#include "style.h"
#include "css_parser.h"
#include "internal.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <set>
#include "html_tag.h"
#include "document.h"

// All functions here assume that whitespace have been removed.

namespace litehtml
{

    bool parse_bg_image(const css_token& token, image& bg_image, document_container* container);
    bool parse_bg_position_size(const css_token_vector& tokens, int& index, css_length& x, css_length& y,
                                css_size& size);
    bool parse_bg_size(const css_token_vector& tokens, int& index, css_size& size);
    bool parse_two_lengths(const css_token_vector& tokens, css_length len[2], int options);
    template <class T, class... Args>
    int  parse_1234_values(const css_token_vector& tokens, T result[4], bool (*func)(const css_token&, T&, Args...),
                           Args... args);
    int  parse_1234_lengths(const css_token_vector& tokens, css_length len[4], int options, css_values keywords = {});
    bool parse_border_width(const css_token& tok, css_length& width);
    bool parse_outline_color(const css_token& tok, web_color& color, document_container* container);
    bool parse_font_family(const css_token_vector& tokens, std::string& font_family);
    bool parse_font_weight(const css_token& tok, css_length& weight);

    // Browsers cap the used value of column-count; a larger count only creates degenerate columns.
    constexpr double max_column_count = 10000;

    namespace
    {
        struct inline_property_mapping
        {
            string_id left;
            string_id right;
            string_id start;
            string_id end;
        };

        constexpr inline_property_mapping inline_properties[] = {
            {_padding_left_,      _padding_right_,      _padding_inline_start_,      _padding_inline_end_     },
            {_margin_left_,       _margin_right_,       _margin_inline_start_,       _margin_inline_end_      },
            {_left_,              _right_,              _inset_inline_start_,        _inset_inline_end_       },
            {_border_left_,       _border_right_,       _border_inline_start_,       _border_inline_end_      },
            {_border_left_width_, _border_right_width_, _border_inline_start_width_, _border_inline_end_width_},
            {_border_left_style_, _border_right_style_, _border_inline_start_style_, _border_inline_end_style_},
            {_border_left_color_, _border_right_color_, _border_inline_start_color_, _border_inline_end_color_},
        };

        bool is_logical_inline_property(string_id name)
        {
            for(const auto& property : inline_properties)
            {
                if(name == property.start || name == property.end)
                {
                    return true;
                }
            }
            return false;
        }

        bool is_background_layer_property(string_id name)
        {
            return is_one_of(name, _background_image_, _background_image_baseurl_, _background_position_x_,
                             _background_position_y_, _background_size_, _background_repeat_, _background_attachment_,
                             _background_origin_, _background_clip_);
        }

        bool is_mask_layer_property(string_id name)
        {
            return is_one_of(name, _mask_image_, _mask_image_baseurl_, _mask_position_x_, _mask_position_y_,
                             _mask_size_, _mask_repeat_, _mask_origin_, _mask_clip_, _mask_mode_, _mask_composite_);
        }

        string_id logical_inline_for_physical(string_id name, css_direction direction)
        {
            for(const auto& property : inline_properties)
            {
                if(name == property.left)
                {
                    return direction == css_direction_rtl ? property.end : property.start;
                }
                if(name == property.right)
                {
                    return direction == css_direction_rtl ? property.start : property.end;
                }
            }
            return name;
        }

        string_id logical_property_alias(string_id name)
        {
            for(const auto& property : inline_properties)
            {
                if(name == property.start)
                {
                    return property.left;
                }
                if(name == property.end)
                {
                    return property.right;
                }
            }
            switch(name)
            {
            case _padding_block_start_:
                return _padding_top_;
            case _padding_block_end_:
                return _padding_bottom_;

            case _margin_block_start_:
                return _margin_top_;
            case _margin_block_end_:
                return _margin_bottom_;

            case _inset_block_start_:
                return _top_;
            case _inset_block_end_:
                return _bottom_;

            case _inline_size_:
                return _width_;
            case _block_size_:
                return _height_;
            case _min_inline_size_:
                return _min_width_;
            case _max_inline_size_:
                return _max_width_;
            case _min_block_size_:
                return _min_height_;
            case _max_block_size_:
                return _max_height_;

            case _border_block_start_:
                return _border_top_;
            case _border_block_end_:
                return _border_bottom_;

            case _border_block_start_width_:
                return _border_top_width_;
            case _border_block_start_style_:
                return _border_top_style_;
            case _border_block_start_color_:
                return _border_top_color_;
            case _border_block_end_width_:
                return _border_bottom_width_;
            case _border_block_end_style_:
                return _border_bottom_style_;
            case _border_block_end_color_:
                return _border_bottom_color_;

            default:
                return name;
            }
        }

        struct logical_property_pair
        {
            string_id first;
            string_id second;
            // true for shorthands whose whole value applies to both sides (border-inline, border-block);
            // false for 1-2 value pairs (padding-inline, margin-inline, inset-block, border-inline-width...).
            bool whole_value = false;
        };

        std::optional<logical_property_pair> logical_property_pair_of(string_id name)
        {
            switch(name)
            {
            case _padding_inline_:
                return logical_property_pair{_padding_inline_start_, _padding_inline_end_};
            case _padding_block_:
                return logical_property_pair{_padding_top_, _padding_bottom_};
            case _margin_inline_:
                return logical_property_pair{_margin_inline_start_, _margin_inline_end_};
            case _margin_block_:
                return logical_property_pair{_margin_top_, _margin_bottom_};
            case _inset_inline_:
                return logical_property_pair{_inset_inline_start_, _inset_inline_end_};
            case _inset_block_:
                return logical_property_pair{_top_, _bottom_};

            case _border_inline_width_:
                return logical_property_pair{_border_inline_start_width_, _border_inline_end_width_};
            case _border_inline_style_:
                return logical_property_pair{_border_inline_start_style_, _border_inline_end_style_};
            case _border_inline_color_:
                return logical_property_pair{_border_inline_start_color_, _border_inline_end_color_};
            case _border_block_width_:
                return logical_property_pair{_border_top_width_, _border_bottom_width_};
            case _border_block_style_:
                return logical_property_pair{_border_top_style_, _border_bottom_style_};
            case _border_block_color_:
                return logical_property_pair{_border_top_color_, _border_bottom_color_};

            case _border_inline_:
                return logical_property_pair{_border_inline_start_, _border_inline_end_, true};
            case _border_block_:
                return logical_property_pair{_border_top_, _border_bottom_, true};

            default:
                return std::nullopt;
            }
        }

        int parse_css_integer_clamped(const css_token& token)
        {
            if(token.repr.empty())
            {
                const auto value = static_cast<double>(token.n.number);
                if(!std::isfinite(value))
                {
                    return value < 0 ? std::numeric_limits<int>::min() : std::numeric_limits<int>::max();
                }
                if(value <= static_cast<double>(std::numeric_limits<int>::min()))
                {
                    return std::numeric_limits<int>::min();
                }
                if(value >= static_cast<double>(std::numeric_limits<int>::max()))
                {
                    return std::numeric_limits<int>::max();
                }
                return static_cast<int>(value);
            }

            const auto& repr     = token.repr;
            size_t      pos      = 0;
            const bool  negative = repr[pos] == '-';
            if(repr[pos] == '+' || repr[pos] == '-')
            {
                ++pos;
            }
            const auto limit =
                negative ? static_cast<std::uint64_t>(std::numeric_limits<int>::max()) + 1
                         : static_cast<std::uint64_t>(std::numeric_limits<int>::max());
            std::uint64_t value = 0;
            for(; pos < repr.size(); ++pos)
            {
                const auto digit = static_cast<unsigned>(repr[pos] - '0');
                if(value > (limit - digit) / 10)
                {
                    return negative ? std::numeric_limits<int>::min() : std::numeric_limits<int>::max();
                }
                value = value * 10 + digit;
            }
            if(negative)
            {
                return value == limit ? std::numeric_limits<int>::min() : -static_cast<int>(value);
            }
            return static_cast<int>(value);
        }
    } // namespace

    std::map<string_id, css_values> style::m_valid_values = {
        {_display_,                style_display_strings               },
        {_visibility_,             visibility_strings                  },
        {_pointer_events_,         pointer_events_strings              },
        {_position_,               element_position_strings            },
        {_float_,                  element_float_strings               },
        {_clear_,                  element_clear_strings               },
        {_appearance_,             appearance_strings                  },
        {_box_sizing_,             box_sizing_strings                  },
        {_direction_,              css_direction_strings               },

        {_text_align_,             text_align_strings                  },
        {_text_overflow_,          text_overflow_strings               },
        {_vertical_align_,         vertical_align_strings              },
        {_text_transform_,         text_transform_strings              },
        {_white_space_,            white_space_strings                 },
        {_overflow_wrap_,          overflow_wrap_strings               },
        {_word_break_,             word_break_strings                  },

        {_font_style_,             font_style_strings                  },
        {_font_variant_,           font_variant_strings                },
        {_font_weight_,            font_weight_strings                 },

        {_list_style_type_,        list_style_type_strings             },
        {_list_style_position_,    list_style_position_strings         },

        {_border_left_style_,      border_style_strings                },
        {_border_right_style_,     border_style_strings                },
        {_border_top_style_,       border_style_strings                },
        {_border_bottom_style_,    border_style_strings                },
        {_border_collapse_,        border_collapse_strings             },
        {_table_layout_,           table_layout_strings                },
        {_empty_cells_,            empty_cells_strings                 },

        // these 4 properties are comma-separated lists of keywords, see parse_keyword_comma_list
        {_background_attachment_,  background_attachment_strings       },
        {_background_repeat_,      background_repeat_strings           },
        {_background_clip_,        background_box_strings              },
        {_background_origin_,      background_box_strings              },

        {_mask_repeat_,            background_repeat_strings           },
        {_mask_origin_,            mask_box_strings                    },
        {_mask_clip_,              mask_clip_strings                   },
        {_mask_mode_,              mask_mode_strings                   },
        {_mask_composite_,         mask_composite_strings              },

        {_flex_direction_,         flex_direction_strings              },
        {_flex_wrap_,              flex_wrap_strings                   },
        {_grid_auto_flow_,         grid_auto_flow_strings              },
        {_justify_content_,        flex_justify_content_strings        },
        {_align_content_,          flex_align_content_strings          },
        {_align_items_,            flex_align_items_strings            },
        {_align_self_,             flex_align_items_strings            },

        {_caption_side_,           caption_side_strings                },
        {_mix_blend_mode_,         mix_blend_mode_strings              },
        {_object_fit_,             object_fit_strings                  },
        {_container_type_,         container_type_strings              },

        {_box_decoration_break_,   box_decoration_break_strings        },
        {_column_fill_,            column_fill_strings                 },
        {_column_span_,            column_span_strings                 },
        {_column_rule_style_,      border_style_strings                },

        {_text_decoration_style_,  style_text_decoration_style_strings },
        {_text_emphasis_position_, style_text_emphasis_position_strings},
    };

    std::map<string_id, std::vector<string_id>> shorthands = {
        {_font_,                {_font_style_, _font_variant_, _font_weight_, _font_size_, _line_height_, _font_family_}  },

        {_background_,
         {_background_color_, _background_position_x_, _background_position_y_, _background_repeat_,
          _background_attachment_, _background_image_, _background_image_baseurl_, _background_size_,
          _background_origin_, _background_clip_}                                                                         },

        {_mask_,
         {_mask_image_, _mask_image_baseurl_, _mask_position_x_, _mask_position_y_, _mask_size_, _mask_repeat_,
          _mask_origin_, _mask_clip_, _mask_mode_, _mask_composite_}                                                      },

        {_list_style_,          {_list_style_image_, _list_style_image_baseurl_, _list_style_position_, _list_style_type_}},

        {_margin_,              {_margin_top_, _margin_right_, _margin_bottom_, _margin_left_}                            },
        {_padding_,             {_padding_top_, _padding_right_, _padding_bottom_, _padding_left_}                        },
        {_inset_,               {_top_, _right_, _bottom_, _left_}                                                        },

        {_border_width_,        {_border_top_width_, _border_right_width_, _border_bottom_width_, _border_left_width_}    },
        {_border_style_,        {_border_top_style_, _border_right_style_, _border_bottom_style_, _border_left_style_}    },
        {_border_color_,        {_border_top_color_, _border_right_color_, _border_bottom_color_, _border_left_color_}    },
        {_border_top_,          {_border_top_width_, _border_top_style_, _border_top_color_}                              },
        {_border_right_,        {_border_right_width_, _border_right_style_, _border_right_color_}                        },
        {_border_bottom_,       {_border_bottom_width_, _border_bottom_style_, _border_bottom_color_}                     },
        {_border_left_,         {_border_left_width_, _border_left_style_, _border_left_color_}                           },
        {_border_inline_start_,
         {_border_inline_start_width_, _border_inline_start_style_, _border_inline_start_color_}                          },
        {_border_inline_end_,   {_border_inline_end_width_, _border_inline_end_style_, _border_inline_end_color_}         },
        {_border_,
         {_border_top_width_, _border_right_width_, _border_bottom_width_, _border_left_width_, _border_top_style_,
          _border_right_style_, _border_bottom_style_, _border_left_style_, _border_top_color_, _border_right_color_,
          _border_bottom_color_, _border_left_color_}                                                                     },

        {_outline_,             {_outline_width_, _outline_style_, _outline_color_}                                       },

        {_box_shadow_,
         {_box_shadow_color_, _box_shadow_offset_, _box_shadow_blur_, _box_shadow_spread_, _box_shadow_position_}         },

        {_flex_,                {_flex_grow_, _flex_shrink_, _flex_basis_}                                                },
        {_flex_flow_,           {_flex_direction_, _flex_wrap_}                                                           },

        {_grid_,
         {_grid_template_rows_, _grid_template_columns_, _grid_template_areas_, _grid_auto_rows_, _grid_auto_columns_,
          _grid_auto_flow_}                                                                                               },
        {_grid_template_,       {_grid_template_rows_, _grid_template_columns_, _grid_template_areas_}                    },
        {_grid_area_,           {_grid_row_start_, _grid_column_start_, _grid_row_end_, _grid_column_end_}                },
        {_grid_column_,         {_grid_column_start_, _grid_column_end_}                                                  },
        {_grid_row_,            {_grid_row_start_, _grid_row_end_}                                                        },
        {_gap_,                 {_row_gap_, _column_gap_}                                                                 },
        {_overflow_,            {_overflow_x_, _overflow_y_}                                                              },

        {_text_decoration_,
         {_text_decoration_color_, _text_decoration_line_, _text_decoration_style_, _text_decoration_thickness_}          },
        {_text_emphasis_,       {_text_emphasis_style_, _text_emphasis_color_}                                            },

        {_columns_,             {_column_count_, _column_width_}                                                          },
        {_column_rule_,         {_column_rule_width_, _column_rule_style_, _column_rule_color_}                           },
    };

    void style::add(const std::string& txt, const std::string& baseurl, document_container* container,
                    document_mode mode)
    {
        auto tokens = normalize(txt, f_componentize);
        add(tokens, baseurl, container, mode);
    }

    // https://drafts.csswg.org/css-values-4/#deprecated-quirky-length
    static bool accepts_quirky_length(string_id name)
    {
        return is_one_of(name, _background_position_, _border_spacing_, _border_width_, _border_top_width_,
                         _border_right_width_, _border_bottom_width_, _border_left_width_, _bottom_, _font_size_,
                         _height_, _left_, _margin_, _margin_top_, _margin_right_, _margin_bottom_, _margin_left_,
                         _max_height_, _max_width_, _min_height_, _min_width_, _padding_, _padding_top_,
                         _padding_right_, _padding_bottom_, _padding_left_, _right_, _text_indent_, _top_,
                         _vertical_align_, _width_);
    }

    void style::add(const css_token_vector& tokens, const std::string& baseurl, document_container* container,
                    document_mode mode)
    {
        raw_declaration::vector decls;
        raw_rule::vector        rules;
        css_parser::borrow_tokens(tokens).consume_style_block_contents(decls, rules);
        if(!rules.empty())
        {
            css_parse_error("rule inside a style block");
        }
        add_declarations(decls, baseurl, container, mode);
    }

    void style::add_declarations(raw_declaration::vector& decls, const std::string& baseurl,
                                 document_container* container, document_mode mode)
    {
        // Parse each declaration
        for(auto& decl : decls)
        {
            remove_whitespace(decl.value);
            // Note: decl.value is already componentized, see consume_qualified_rule and consume_style_block_contents.
            // Note: decl.value may be empty.
            std::string     name = decl.name.substr(0, 2) == "--" ? decl.name : lowcase(decl.name);
            const string_id id   = _id(name);
            if(mode == quirks_mode && accepts_quirky_length(id))
            {
                // In quirks mode a bare number is a px length in these properties, but not inside a function.
                for(auto& tok : decl.value)
                {
                    if(tok.type == NUMBER)
                    {
                        tok.type    = DIMENSION;
                        tok.unit()  = "px";
                        tok.repr   += "px";
                    }
                }
            }
            add_property(id, decl.value, baseurl, decl.important, container);
        }
    }

    bool has_var(const css_token_vector& tokens)
    {
        for(auto& tok : tokens)
        {
            if(tok.type == CV_FUNCTION && lowcase(tok.name()) == "var")
            {
                return true;
            }
            if(tok.is_component_value() && has_var(tok.value))
            {
                return true;
            }
        }
        return false;
    }

    void style::inherit_property(string_id name, bool important)
    {
        auto atomic_properties = at(shorthands, name);
        if(!atomic_properties.empty())
        {
            for(auto atomic : atomic_properties)
            {
                add_parsed_property(atomic, property_value(inherit(), important));
            }
        } else
        {
            add_parsed_property(name, property_value(inherit(), important));
        }
    }

    void style::add_length_property(string_id name, const css_token& val, const css_values& keywords, int options,
                                    bool important)
    {
        css_length length;
        if(length.from_token(val, options, keywords))
        {
            add_parsed_property(name, property_value(length, important));
        }
    }

    void style::add_sizing_property(string_id name, const css_token& val, const css_values& keywords, bool important)
    {
        if(val.type == CV_FUNCTION && lowcase(val.name()) == "fit-content")
        {
            css_length argument;
            if(val.value.size() == 1 && argument.from_token(val.value[0], f_length_percentage | f_positive))
            {
                css_length length;
                length.set_fit_content(argument);
                add_parsed_property(name, property_value(length, important));
            }
            return;
        }
        add_length_property(name, val, keywords, f_length_percentage | f_positive, important);
    }

    // `value` is a list of component values with all whitespace tokens removed, including those inside component values
    void style::add_css_wide_keyword(string_id name, const property_value& value)
    {
        if(name == _background_position_ || name == _mask_position_)
        {
            const bool background = name == _background_position_;
            add_parsed_property(background ? _background_position_x_ : _mask_position_x_, value);
            add_parsed_property(background ? _background_position_y_ : _mask_position_y_, value);
            return;
        }
        if(name == _border_radius_)
        {
            for(const auto corner : {_border_top_left_radius_x_, _border_top_left_radius_y_,
                                     _border_top_right_radius_x_, _border_top_right_radius_y_,
                                     _border_bottom_right_radius_x_, _border_bottom_right_radius_y_,
                                     _border_bottom_left_radius_x_, _border_bottom_left_radius_y_})
            {
                add_parsed_property(corner, value);
            }
            return;
        }
        if(name == _border_radius_x_ || name == _border_radius_y_)
        {
            const auto suffix = name == _border_radius_x_ ? "-x" : "-y";
            for(const auto side : {_border_top_left_radius_, _border_top_right_radius_, _border_bottom_right_radius_,
                                   _border_bottom_left_radius_})
            {
                add_parsed_property(_id(_s(side) + suffix), value);
            }
            return;
        }
        if(is_one_of(name, _border_top_left_radius_, _border_top_right_radius_, _border_bottom_right_radius_,
                     _border_bottom_left_radius_))
        {
            add_parsed_property(_id(_s(name) + "-x"), value);
            add_parsed_property(_id(_s(name) + "-y"), value);
            return;
        }
        if(name == _border_spacing_)
        {
            add_parsed_property(__litehtml_border_spacing_x_, value);
            add_parsed_property(__litehtml_border_spacing_y_, value);
            return;
        }
        const auto& longhands = at(shorthands, name);
        if(longhands.empty())
        {
            add_parsed_property(name, value);
            return;
        }
        for(auto longhand : longhands)
        {
            add_parsed_property(longhand, value);
        }
    }

    void style::add_property(string_id name, const css_token_vector& value, const std::string& baseurl,
                             bool important, document_container* container)
    {
        if(name == _grid_gap_)
        {
            name = _gap_;
        } else if(name == _grid_row_gap_)
        {
            name = _row_gap_;
        } else if(name == _grid_column_gap_)
        {
            name = _column_gap_;
        } else if(name == _word_wrap_)
        {
            name = _overflow_wrap_;
        }

        if(value.size() == 1 && value[0].type == IDENT && _s(name).substr(0, 2) != "--")
        {
            const std::string ident = value[0].ident();
            if(ident == "initial" || ident == "unset")
            {
                const auto alias = logical_property_alias(name);
                const bool inline_logical =
                    alias != name && logical_inline_for_physical(alias, css_direction_ltr) == name;
                const auto mapped = inline_logical ? name : alias;
                // parse_grid already expands grid/grid-template CSS-wide keywords to concrete initial values.
                if(!inline_logical && !logical_property_pair_of(mapped).has_value() &&
                   !is_one_of(mapped, _grid_, _grid_template_))
                {
                    const property_value keyword = ident == "initial" ? property_value(initial_value{}, important)
                                                                      : property_value(unset_value{}, important);
                    add_css_wide_keyword(mapped, keyword);
                    return;
                }
            }
        }
        add_property_value(name, value, baseurl, important, container);
    }

    void style::add_property_value(string_id name, const css_token_vector& value, const std::string& baseurl,
                                   bool important, document_container* container)
    {
        if(name == _grid_gap_)
        {
            name = _gap_;
        } else if(name == _grid_row_gap_)
        {
            name = _row_gap_;
        } else if(name == _grid_column_gap_)
        {
            name = _column_gap_;
        } else if(name == _word_wrap_)
        {
            name = _overflow_wrap_;
        }

        const auto alias = logical_property_alias(name);
        if(alias != name && logical_inline_for_physical(alias, css_direction_ltr) == name)
        {
            if(is_one_of(name, _border_inline_start_, _border_inline_end_) && has_var(value))
            {
                property_value pending(value, important, true);
                pending.m_var_shorthand = name;
                for(auto longhand : shorthands.at(name))
                {
                    add_parsed_property(longhand, pending);
                }
                return;
            }
            style parsed;
            parsed.add_property(alias, value, baseurl, important, container);
            for(const auto& parsed_name : parsed.ordered_property_names())
            {
                add_parsed_property(logical_inline_for_physical(parsed_name, css_direction_ltr),
                                    parsed.m_properties.at(parsed_name));
            }
            return;
        }
        name = alias;

        if(const auto pair = logical_property_pair_of(name))
        {
            const auto add_side = [&](string_id side, const css_token_vector& val) {
                if(pair->whole_value)
                {
                    if(has_var(value))
                    {
                        // A border shorthand expands to several longhands; store the pending value for each.
                        property_value pending(value, important, true);
                        pending.m_var_shorthand = name;
                        for(auto longhand : shorthands.at(side))
                        {
                            add_parsed_property(longhand, pending);
                        }
                    } else
                    {
                        add_property(side, value, baseurl, important, container);
                    }
                } else if(has_var(val))
                {
                    property_value pending(val, important, true);
                    pending.m_var_shorthand = name;
                    add_parsed_property(side, pending);
                } else
                {
                    add_property(side, val, baseurl, important, container);
                }
            };

            if(pair->whole_value || has_var(value))
            {
                // A var() may expand to two values, so keep the whole list on both sides and split it
                // after substitution.
                add_side(pair->first, value);
                add_side(pair->second, value);
            } else if(value.size() == 1)
            {
                add_side(pair->first, value);
                add_side(pair->second, value);
            } else if(value.size() == 2)
            {
                add_side(pair->first, css_token_vector{value[0]});
                add_side(pair->second, css_token_vector{value[1]});
            }
            // Any other component count is invalid and ignored.
            return;
        }
        // Note: empty value is a valid value for a custom property.
        if(value.empty() && _s(name).substr(0, 2) != "--")
        {
            return;
        }

        if(has_var(value))
        {
            if(is_one_of(name, _grid_, _grid_template_, _grid_area_, _grid_column_, _grid_row_, _gap_, _columns_,
                         _column_rule_, _overflow_))
            {
                property_value pending(value, important, true);
                pending.m_var_shorthand = name;
                for(auto longhand : shorthands.at(name))
                {
                    add_parsed_property(longhand, pending);
                }
                return;
            }
            return add_parsed_property(name, property_value(value, important, true));
        }

        // valid only if value contains a single token
        css_token val = value.size() == 1 ? value[0] : css_token();
        // nonempty if value is a single identifier
        std::string ident = val.ident();

        if(ident == "inherit")
        {
            return inherit_property(name, important);
        }
        if(name == _background_color_ && is_one_of(ident, "initial", "unset"))
        {
            // background-color is not inherited, so both CSS-wide keywords reset it to transparent.
            return add_parsed_property(name, property_value(web_color::transparent, important));
        }
        if(name == _aspect_ratio_ && is_one_of(ident, "initial", "unset"))
        {
            return add_parsed_property(name, property_value(css_aspect_ratio{}, important));
        }
        if(name == _direction_ && ident == "unset")
        {
            return inherit_property(name, important);
        }
        if(name == _direction_ && ident == "initial")
        {
            return add_parsed_property(name, property_value(static_cast<int>(css_direction_ltr), important));
        }
        if(name == _text_align_ && ident == "unset")
        {
            return inherit_property(name, important);
        }
        if(name == _text_align_ && ident == "initial")
        {
            return add_parsed_property(name, property_value(static_cast<int>(text_align_start), important));
        }

        int         idx[4];
        web_color   clr[4];
        css_length  len[4];
        std::string str;

        switch(name)
        {
        case _overflow_:
        case _overflow_x_:
        case _overflow_y_:
            {
                if(value.size() > (name == _overflow_ ? 2U : 1U))
                {
                    break;
                }
                const auto parse_overflow = [](const std::string& keyword) -> std::optional<int> {
                    return keyword == "overlay" ? std::optional<int>{overflow_auto}
                                                : css_values(overflow_strings).value_index(keyword);
                };
                const auto first  = is_one_of(ident, "initial", "unset") ? std::optional<int>{overflow_visible}
                                                                         : parse_overflow(value.front().ident());
                const auto second = value.size() == 2 ? parse_overflow(value[1].ident()) : first;
                if(first && second)
                {
                    add_parsed_property(name == _overflow_ ? _overflow_x_ : name, property_value(*first, important));
                    if(name == _overflow_)
                    {
                        add_parsed_property(_overflow_y_, property_value(*second, important));
                    }
                }
                break;
            }

        case _transform_:
            {
                constexpr double kPi = 3.14159265358979323846;

                auto parse_angle_rad = [&](const css_token& tok, double& rad) -> bool {
                    if(tok.type == NUMBER && pixel_t(tok.n.number) == 0_px)
                    {
                        rad = 0.0;
                        return true;
                    }
                    if(tok.type == DIMENSION && std::isfinite(tok.n.number))
                    {
                        switch(_id(lowcase(tok.unit())))
                        {
                        case _deg_:
                            rad = static_cast<double>(tok.n.number) * kPi / 180.0;
                            return true;
                        case _rad_:
                            rad = static_cast<double>(tok.n.number);
                            return true;
                        case _grad_:
                            rad = static_cast<double>(tok.n.number) * kPi / 200.0;
                            return true;
                        case _turn_:
                            rad = static_cast<double>(tok.n.number) * 2.0 * kPi;
                            return true;
                        default:
                            return false;
                        }
                    }
                    return false;
                };
                auto parse_scale_factor = [](const css_token& tok, double& out) -> bool {
                    if(tok.type == NUMBER && std::isfinite(tok.n.number))
                    {
                        out = static_cast<double>(tok.n.number);
                        return true;
                    }
                    if(tok.type == PERCENTAGE && std::isfinite(tok.n.number))
                    {
                        out = static_cast<double>(tok.n.number) / 100.0;
                        return true;
                    }
                    return false;
                };

                transform_vector ops;
                if(!is_one_of(ident, "none", "initial", "unset"))
                {
                    if(value.size() > 32)
                    {
                        return;
                    }
                    for(const auto& function : value)
                    {
                        if(function.type != CV_FUNCTION)
                        {
                            return;
                        }
                        const auto   function_name = lowcase(function.name());
                        const auto&  args          = function.value;
                        transform_op op;
                        if(function_name == "translate")
                        {
                            if(args.size() != 1 && (args.size() != 3 || args[1].type != COMMA))
                            {
                                return;
                            }
                            op.type = transform_translate;
                            if(!op.tx.from_token(args[0], f_length_percentage) ||
                               (args.size() == 3 && !op.ty.from_token(args[2], f_length_percentage)))
                            {
                                return;
                            }
                        } else if(function_name == "translatex" || function_name == "translatey")
                        {
                            if(args.size() != 1)
                            {
                                return;
                            }
                            op.type = transform_translate;
                            if(!(function_name == "translatex" ? op.tx : op.ty)
                                    .from_token(args[0], f_length_percentage))
                            {
                                return;
                            }
                        } else if(function_name == "translate3d")
                        {
                            css_length tz(0);
                            if(args.size() != 5 || args[1].type != COMMA || args[3].type != COMMA ||
                               !op.tx.from_token(args[0], f_length_percentage) ||
                               !op.ty.from_token(args[2], f_length_percentage) || !tz.from_token(args[4], f_length))
                            {
                                return;
                            }
                            op.type = transform_translate;
                        } else if(function_name == "rotate" || function_name == "rotatez")
                        {
                            if(args.size() != 1 || !parse_angle_rad(args[0], op.a))
                            {
                                return;
                            }
                            op.type = transform_rotate;
                        } else if(function_name == "scale")
                        {
                            if(args.size() != 1 && (args.size() != 3 || args[1].type != COMMA))
                            {
                                return;
                            }
                            op.type = transform_scale;
                            if(!parse_scale_factor(args[0], op.a))
                            {
                                return;
                            }
                            op.b = op.a;
                            if(args.size() == 3 && !parse_scale_factor(args[2], op.b))
                            {
                                return;
                            }
                        } else if(function_name == "scalex")
                        {
                            op.type = transform_scale;
                            op.b    = 1.0;
                            if(args.size() != 1 || !parse_scale_factor(args[0], op.a))
                            {
                                return;
                            }
                        } else if(function_name == "scaley")
                        {
                            op.type = transform_scale;
                            op.a    = 1.0;
                            if(args.size() != 1 || !parse_scale_factor(args[0], op.b))
                            {
                                return;
                            }
                        } else if(function_name == "skew")
                        {
                            if(args.size() != 1 && (args.size() != 3 || args[1].type != COMMA))
                            {
                                return;
                            }
                            op.type = transform_skew;
                            op.b    = 0.0;
                            if(!parse_angle_rad(args[0], op.a) || (args.size() == 3 && !parse_angle_rad(args[2], op.b)))
                            {
                                return;
                            }
                        } else if(function_name == "skewx")
                        {
                            op.type = transform_skew;
                            op.b    = 0.0;
                            if(args.size() != 1 || !parse_angle_rad(args[0], op.a))
                            {
                                return;
                            }
                        } else if(function_name == "skewy")
                        {
                            op.type = transform_skew;
                            op.a    = 0.0;
                            if(args.size() != 1 || !parse_angle_rad(args[0], op.b))
                            {
                                return;
                            }
                        } else if(function_name == "matrix")
                        {
                            if(args.size() != 11)
                            {
                                return;
                            }
                            double vals[6];
                            for(int k = 0; k < 6; ++k)
                            {
                                if(k > 0 && args[k * 2 - 1].type != COMMA)
                                {
                                    return;
                                }
                                if(args[k * 2].type != NUMBER || !std::isfinite(args[k * 2].n.number))
                                {
                                    return;
                                }
                                vals[k] = static_cast<double>(args[k * 2].n.number);
                            }
                            op.type = transform_matrix_op;
                            op.a    = vals[0];
                            op.b    = vals[1];
                            op.c    = vals[2];
                            op.d    = vals[3];
                            op.e    = vals[4];
                            op.f    = vals[5];
                        } else
                        {
                            return;
                        }
                        ops.push_back(op);
                    }
                }
                add_parsed_property(name, property_value(ops, important));
                return;
            }
        case _transform_origin_:
            parse_transform_origin(value, important);
            return;
            //  =============================  SINGLE KEYWORD  =============================

        case _appearance_:
            if(ident == "initial" || ident == "unset")
            {
                add_parsed_property(name, property_value(static_cast<int>(appearance_auto), important));
            } else if(auto index = m_valid_values.at(name).value_index(ident); index.has_value())
            {
                add_parsed_property(name, property_value(*index, important));
            }
            break;

        case _display_:
        case _visibility_:
        case _pointer_events_:
        case _position_:
        case _float_:
        case _clear_:
        case _box_sizing_:
        case _box_decoration_break_:
        case _direction_:

        case _text_align_:
        case _text_overflow_:
        case _text_transform_:
        case _white_space_:
        case _overflow_wrap_:
        case _word_break_:

        case _font_style_:
        case _font_variant_:
        case _text_decoration_style_:

        case _list_style_type_:
        case _list_style_position_:

        case _border_top_style_:
        case _border_bottom_style_:
        case _border_left_style_:
        case _border_right_style_:
        case _border_collapse_:
        case _table_layout_:
        case _empty_cells_:

        case _column_fill_:
        case _column_span_:
        case _column_rule_style_:

        case _flex_direction_:
        case _flex_wrap_:

        case _caption_side_:
        case _container_type_:
        case _mix_blend_mode_:
        case _object_fit_:

            if(auto index = m_valid_values.at(name).value_index(ident); index.has_value())
            {
                add_parsed_property(name, property_value(*index, important));
            }
            break;

        // baseline | sub | super | top | text-top | middle | bottom | text-bottom | <length-percentage>
        // https://www.w3.org/TR/CSS21/visudet.html#propdef-vertical-align
        case _vertical_align_:
            if(auto index = m_valid_values.at(name).value_index(ident); index.has_value())
            {
                add_parsed_property(name, property_value(*index, important));
            } else if(css_length offset; offset.from_token(val, f_length_percentage, css_values()))
            {
                // Raises (positive) or lowers the box by the length, or by the percentage of its
                // line-height (css_properties::get_vertical_align_shift()). It computes to the
                // baseline for the alignment itself, which table cells use (CSS 2.1 17.5.3).
                add_parsed_property(name, property_value(offset, important));
            }
            break;

            //  =============================  LENGTH  =============================

        case _grid_auto_flow_:
            {
                bool has_direction = false;
                bool dense         = false;
                bool column        = false;
                bool valid         = true;
                for(const auto& token : value)
                {
                    const auto keyword = token.ident();
                    if(keyword == "dense" && !dense)
                    {
                        dense = true;
                    } else if((keyword == "row" || keyword == "column") && !has_direction)
                    {
                        has_direction = true;
                        column        = keyword == "column";
                    } else
                    {
                        valid = false;
                        break;
                    }
                }
                if(valid)
                {
                    const auto flow = dense ? (column ? grid_auto_flow_column_dense : grid_auto_flow_row_dense)
                                            : (column ? grid_auto_flow_column : grid_auto_flow_row);
                    add_parsed_property(name, property_value(static_cast<int>(flow), important));
                }
            }
            break;

        // auto | <integer>  https://developer.mozilla.org/en-US/docs/Web/CSS/z-index#formal_syntax
        case _z_index_:
            if(ident == "auto")
            {
                add_parsed_property(name, property_value(std::optional<int>{}, important));
            } else if(val.type == NUMBER && val.n.number_type == css_number_integer)
            {
                add_parsed_property(name,
                                    property_value(std::optional<int>{parse_css_integer_clamped(val)}, important));
            }
            break;

        // <opacity-value> = <number> | <percentage>
        // https://drafts.csswg.org/css-color-4/#propdef-opacity
        case _opacity_:
            if(val.type == NUMBER)
            {
                add_parsed_property(name, property_value(static_cast<float>(val.n.number), important));
            } else if(val.type == PERCENTAGE)
            {
                add_parsed_property(name, property_value(static_cast<float>(val.n.number / 100.0), important));
            }
            break;

        // auto || <ratio>
        // https://drafts.csswg.org/css-sizing-4/#aspect-ratio
        case _aspect_ratio_:
            {
                bool             valid       = true;
                bool             auto_seen   = false;
                css_aspect_ratio ratio;
                ratio.auto_ratio = false;
                size_t index     = 0;

                if(index < value.size() && value[index].ident() == "auto")
                {
                    auto_seen = true;
                    ++index;
                }
                if(index < value.size())
                {
                    const auto& number = value[index];
                    if(number.type != NUMBER || !std::isfinite(number.n.number) || number.n.number < 0)
                    {
                        valid = false;
                    } else
                    {
                        ratio.numerator = number.n.number;
                        ratio.specified = true;
                        ++index;
                        if(index < value.size() && value[index].ch == '/')
                        {
                            ++index;
                            if(index >= value.size() || value[index].type != NUMBER ||
                               !std::isfinite(value[index].n.number) || value[index].n.number < 0)
                            {
                                valid = false;
                            } else
                            {
                                ratio.denominator = value[index].n.number;
                                ++index;
                            }
                        }
                    }
                }
                if(valid && index < value.size() && !auto_seen && value[index].ident() == "auto")
                {
                    auto_seen = true;
                    ++index;
                }
                if(index != value.size() || (!auto_seen && !ratio.specified))
                {
                    valid = false;
                }
                if(valid)
                {
                    ratio.auto_ratio = auto_seen;
                    add_parsed_property(name, property_value(ratio, important));
                }
            }
            break;

        // <length-percentage>  https://developer.mozilla.org/en-US/docs/Web/CSS/text-indent#formal_syntax
        case _text_indent_:
            return add_length_property(name, val, css_values(), f_length_percentage, important);

        // <length-percentage [0,∞]>  https://developer.mozilla.org/en-US/docs/Web/CSS/padding-left
        case _padding_left_:
        case _padding_right_:
        case _padding_top_:
        case _padding_bottom_:
            return add_length_property(name, val, css_values(), f_length_percentage | f_positive, important);

        // auto | <length-percentage>  https://developer.mozilla.org/en-US/docs/Web/CSS/left
        case _left_:
        case _right_:
        case _top_:
        case _bottom_:
        case _margin_left_:
        case _margin_right_:
        case _margin_top_:
        case _margin_bottom_:
            {
                constexpr auto auto_val = split_css_values<1>("auto");
                return add_length_property(name, val, auto_val, f_length_percentage, important);
            }

        // auto | min-content | max-content | fit-content | fit-content() | <length-percentage [0,∞]>
        // https://developer.mozilla.org/en-US/docs/Web/CSS/width#formal_syntax
        case _width_:
        case _height_:
        case _min_width_:
        case _min_height_:
            {
                return add_sizing_property(name, val, sizing_auto_strings, important);
            }

        // none | min-content | max-content | fit-content | fit-content() | <length-percentage [0,∞]>
        // https://developer.mozilla.org/en-US/docs/Web/CSS/max-width#formal_syntax
        case _max_width_:
        case _max_height_:
            {
                return add_sizing_property(name, val, sizing_none_strings, important);
            }

        //  normal | <number [0,∞]> | <length-percentage [0,∞]>
        //  https://developer.mozilla.org/en-US/docs/Web/CSS/line-height#formal_syntax
        case _line_height_:
            {
                constexpr auto normal_val = split_css_values<1>("normal");
                return add_length_property(name, val, normal_val, f_number | f_length_percentage | f_positive,
                                           important);
            }

        // font-size = <absolute-size> | <relative-size> | <length-percentage [0,∞]>
        // https://developer.mozilla.org/en-US/docs/Web/CSS/font-size#formal_syntax
        case _font_size_:
            return add_length_property(name, val, font_size_strings, f_length_percentage | f_positive, important);

        // column-width = auto | <length [0,∞]>  https://drafts.csswg.org/css-multicol-1/#column-width
        case _column_width_:
            {
                constexpr auto auto_val = split_css_values<1>("auto");
                return add_length_property(name, val, auto_val, f_length | f_positive, important);
            }

        // column-count = auto | <integer [1,∞]>  https://drafts.csswg.org/css-multicol-1/#column-count
        case _column_count_:
            if(ident == "auto")
            {
                add_parsed_property(name, property_value(0, important));
            } else if(value.size() == 1 && val.type == NUMBER && val.n.number >= 1 &&
                      val.n.number <= max_column_count && std::fabs(val.n.number - std::floor(val.n.number)) < 0.0001f)
            {
                add_parsed_property(name, property_value(static_cast<int>(val.n.number), important));
            }
            break;

        // column-rule-width = <line-width>  https://drafts.csswg.org/css-multicol-1/#column-rule-width
        case _column_rule_width_:
            if(parse_border_width(val, *len))
            {
                add_parsed_property(name, property_value(*len, important));
            }
            break;

        case _margin_:
            {
                constexpr auto auto_val = split_css_values<1>("auto");
                if(int n = parse_1234_lengths(value, len, f_length_percentage, auto_val))
                {
                    add_four_properties(_margin_top_, len, n, important);
                }
            }
            break;

        case _padding_:
            if(int n = parse_1234_lengths(value, len, f_length_percentage | f_positive))
            {
                add_four_properties(_padding_top_, len, n, important);
            }
            break;

        // inset = <length-percentage> | auto {1,4}  https://developer.mozilla.org/en-US/docs/Web/CSS/inset
        case _inset_:
            {
                constexpr auto auto_val = split_css_values<1>("auto");
                if(int n = parse_1234_lengths(value, len, f_length_percentage, auto_val))
                {
                    add_four_properties(_top_, len, n, important);
                }
            }
            break;

            //  =============================  COLOR  =============================

        case _color_:
            if(ident == "currentcolor")
            {
                return inherit_property(name, important);
            }
            // fallthrough
        case _background_color_:
        case _border_top_color_:
        case _border_bottom_color_:
        case _border_left_color_:
        case _border_right_color_:
        case _column_rule_color_:
            if(parse_color(val, *clr, container))
            {
                add_parsed_property(name, property_value(*clr, important));
            }
            break;

        // outline-color = <color> | invert | auto  https://drafts.csswg.org/css-ui/#outline-color
        case _outline_color_:
            if(parse_outline_color(val, *clr, container))
            {
                add_parsed_property(name, property_value(*clr, important));
            }
            break;

        // scrollbar-color = auto | <color>{2}  https://drafts.csswg.org/css-scrollbars-1/#scrollbar-color
        // The first color is the thumb color, the second is the track color.
        case _scrollbar_color_:
            {
                scrollbar_colors colors;
                if(ident == "auto")
                {
                    add_parsed_property(name, property_value(colors, important));
                } else if(value.size() == 2 && parse_color(value[0], colors.thumb, container) &&
                          parse_color(value[1], colors.track, container))
                {
                    colors.auto_colors = false;
                    add_parsed_property(name, property_value(colors, important));
                }
            }
            break;

        // -litehtml-thin-width / -litehtml-default-width: <length> in px only (unitless zero is accepted)
        case __litehtml_thin_width_:
        case __litehtml_default_width_:
            {
                css_length len;
                if(len.from_token(val, f_length | f_positive) && !len.is_expression() &&
                   is_one_of(len.units(), css_units_none, css_units_px))
                {
                    add_parsed_property(name, property_value(len, important));
                }
            }
            break;

        // fill = <paint> = <color> | <url> [none | <color>]? | none
        // https://www.w3.org/TR/SVG2/painting.html#SpecifyingPaint
        // Only the url without a fallback color is supported.
        case _fill_:
            if(value.size() == 1)
            {
                if(ident == "none")
                {
                    add_parsed_property(name, property_value(svg_paint::none(), important));
                } else if(parse_color(val, clr[0], container))
                {
                    add_parsed_property(name, property_value(svg_paint(clr[0]), important));
                } else if(parse_url(val, str))
                {
                    add_parsed_property(name, property_value(svg_paint::from_url(str), important));
                }
            }
            break;

            //  =============================  BACKGROUND  =============================

        case _background_:
            parse_background(value, baseurl, important, container);
            break;

        case _background_image_:
            parse_background_image(value, baseurl, important, container);
            break;

        case _background_position_:
            parse_background_position(value, important);
            break;

        // object-position = <position>  https://drafts.csswg.org/css-images-3/#the-object-position
        case _object_position_:
            {
                css_length x, y;
                int        index = 0;
                if(parse_bg_position(value, index, x, y, true) && index == static_cast<int>(value.size()))
                {
                    add_parsed_property(name, property_value(length_vector{x, y}, important));
                }
            }
            break;

        case _background_size_:
            parse_background_size(value, important);
            break;

        case _background_repeat_:
        case _background_attachment_:
        case _background_origin_:
        case _background_clip_:
            parse_keyword_comma_list(name, value, important);
            break;

            //  =============================  MASK  =============================

        // mask = <mask-layer>#  https://drafts.csswg.org/css-masking-1/#propdef-mask
        case _mask_:
            parse_mask(value, baseurl, important, container);
            break;

        // mask-image = <mask-reference>#  https://drafts.csswg.org/css-masking-1/#propdef-mask-image
        case _mask_image_:
            parse_mask_image(value, baseurl, important, container);
            break;

        // mask-position = <position>#  https://drafts.csswg.org/css-masking-1/#propdef-mask-position
        case _mask_position_:
            parse_mask_position(value, important);
            break;

        // mask-size = <bg-size>#  https://drafts.csswg.org/css-masking-1/#propdef-mask-size
        case _mask_size_:
            parse_mask_size(value, important);
            break;

        case _mask_repeat_:
        case _mask_origin_:
        case _mask_clip_:
        case _mask_mode_:
        case _mask_composite_:
            parse_keyword_comma_list(name, value, important);
            break;

            //  =============================  BORDER  =============================

        case _border_:
            parse_border(value, important, container);
            break;

        case _border_left_:
        case _border_right_:
        case _border_top_:
        case _border_bottom_:
            parse_border_side(name, value, important, container);
            break;

        case _border_width_:
            if(int n = parse_1234_values(value, len, parse_border_width))
            {
                add_four_properties(_border_top_width_, len, n, important);
            }
            break;
        case _border_style_:
            if(int n = parse_1234_values(value, idx, parse_keyword, css_values(border_style_strings), 0))
            {
                add_four_properties(_border_top_style_, idx, n, important);
            }
            break;
        case _border_color_:
            if(int n = parse_1234_values(value, clr, parse_color, container))
            {
                add_four_properties(_border_top_color_, clr, n, important);
            }
            break;

        case _border_top_width_:
        case _border_bottom_width_:
        case _border_left_width_:
        case _border_right_width_:
            if(parse_border_width(val, *len))
            {
                add_parsed_property(name, property_value(*len, important));
            }
            break;

        // border-bottom-left-radius = <length-percentage [0,∞]>{1,2}
        // https://developer.mozilla.org/en-US/docs/Web/CSS/border-bottom-left-radius
        case _border_bottom_left_radius_:
        case _border_bottom_right_radius_:
        case _border_top_right_radius_:
        case _border_top_left_radius_:
            if(parse_two_lengths(value, len, f_length_percentage | f_positive))
            {
                add_parsed_property(_id(_s(name) + "-x"), property_value(len[0], important));
                add_parsed_property(_id(_s(name) + "-y"), property_value(len[1], important));
            }
            break;

        case _border_radius_x_:
        case _border_radius_y_:
            {
                string_id top_left =
                    name == _border_radius_x_ ? _border_top_left_radius_x_ : _border_top_left_radius_y_;

                if(int n = parse_1234_lengths(value, len, f_length_percentage | f_positive))
                {
                    add_four_properties(top_left, len, n, important);
                }
                break;
            }

        case _border_radius_:
            parse_border_radius(value, important);
            break;

        // border-spacing = <length>{1,2}  https://developer.mozilla.org/en-US/docs/Web/CSS/border-spacing
        // Lengths may not be negative.  https://drafts.csswg.org/css2/#separated-borders
        case _border_spacing_:
            if(parse_two_lengths(value, len, f_length | f_positive))
            {
                add_parsed_property(__litehtml_border_spacing_x_, property_value(len[0], important));
                add_parsed_property(__litehtml_border_spacing_y_, property_value(len[1], important));
            }
            break;

            //  =============================  OUTLINE  =============================

        // outline = <'outline-width'> || <'outline-style'> || <'outline-color'>
        // https://drafts.csswg.org/css-ui/#outline
        case _outline_:
            parse_outline(value, important, container);
            break;

        // outline-width = <line-width>  https://drafts.csswg.org/css-ui/#outline-width
        case _outline_width_:
            if(parse_border_width(val, *len))
            {
                add_parsed_property(name, property_value(*len, important));
            }
            break;

        // outline-style = auto | <line-style>  https://drafts.csswg.org/css-ui/#outline-style
        case _outline_style_:
            if(ident == "auto")
            {
                add_parsed_property(name, property_value(static_cast<int>(border_style_auto), important));
            } else if(auto index = css_values(border_style_strings).value_index(ident); index.has_value())
            {
                add_parsed_property(name, property_value(*index, important));
            }
            break;

        // outline-offset = <length>  https://drafts.csswg.org/css-ui/#outline-offset
        case _outline_offset_:
            return add_length_property(name, val, css_values(), f_length, important);

            //  =============================  MULTI-COLUMN  =============================

        // columns = <'column-width'> || <'column-count'>
        // https://drafts.csswg.org/css-multicol-1/#columns
        case _columns_:
            parse_columns(value, important);
            break;

        // column-rule = <'column-rule-width'> || <'column-rule-style'> || <'column-rule-color'>
        // https://drafts.csswg.org/css-multicol-1/#column-rule
        case _column_rule_:
            parse_column_rule(value, important, container);
            break;

            //  =============================  BOX SHADOW  =============================

        // box-shadow = <spread-shadow>#; see parse_box_shadow.
        // https://drafts.csswg.org/css-backgrounds/#box-shadow
        case _box_shadow_:
            parse_box_shadow(value, important, container);
            break;

        case _text_shadow_:
            parse_text_shadow(value, important, container);
            break;

        // box-shadow-color = <color>#  https://drafts.csswg.org/css-backgrounds/#box-shadow-color
        case _box_shadow_color_:
            {
                color_vector colors;
                auto         layers = parse_comma_separated_list(value);
                bool         valid  = !layers.empty();
                for(const auto& layer : layers)
                {
                    web_color color;
                    if(layer.size() != 1 || !parse_color(layer[0], color, container))
                    {
                        valid = false;
                        break;
                    }
                    colors.push_back(color);
                }
                if(valid)
                {
                    add_parsed_property(name, property_value(colors, important));
                }
            }
            break;

        // box-shadow-offset = none | <length>{2}  (per shadow)
        // https://drafts.csswg.org/css-backgrounds/#box-shadow-offset
        case _box_shadow_offset_:
            {
                size_vector offsets;
                if(ident == "none")
                {
                    add_parsed_property(name, property_value(offsets, important));
                    break;
                }
                auto layers = parse_comma_separated_list(value);
                bool valid  = !layers.empty();
                for(const auto& layer : layers)
                {
                    css_length offset[2];
                    if(!parse_two_lengths(layer, offset, f_length))
                    {
                        valid = false;
                        break;
                    }
                    offsets.emplace_back(offset[0], offset[1]);
                }
                if(valid)
                {
                    add_parsed_property(name, property_value(offsets, important));
                }
            }
            break;

        // box-shadow-blur = <length [0,∞]>#  https://drafts.csswg.org/css-backgrounds/#box-shadow-blur
        case _box_shadow_blur_:
        case _box_shadow_spread_:
            {
                const int     options = name == _box_shadow_blur_ ? f_length | f_positive : f_length;
                length_vector lengths;
                auto          layers = parse_comma_separated_list(value);
                bool          valid  = !layers.empty();
                for(const auto& layer : layers)
                {
                    css_length length;
                    if(layer.size() != 1 || !length.from_token(layer[0], options))
                    {
                        valid = false;
                        break;
                    }
                    lengths.push_back(length);
                }
                if(valid)
                {
                    add_parsed_property(name, property_value(lengths, important));
                }
            }
            break;

        // box-shadow-position = [ outset | inset ]#  https://drafts.csswg.org/css-backgrounds/#box-shadow-position
        case _box_shadow_position_:
            {
                int_vector positions;
                auto       layers = parse_comma_separated_list(value);
                bool       valid  = !layers.empty();
                for(const auto& layer : layers)
                {
                    if(layer.size() != 1 || !is_one_of(layer[0].ident(), "outset", "inset"))
                    {
                        valid = false;
                        break;
                    }
                    positions.push_back(layer[0].ident() == "inset" ? 1 : 0);
                }
                if(valid)
                {
                    add_parsed_property(name, property_value(positions, important));
                }
            }
            break;

            //  =============================  LIST  =============================

        case _list_style_image_:
            if(std::string url; parse_list_style_image(val, url))
            {
                add_parsed_property(_list_style_image_, property_value(url, important));
                add_parsed_property(_list_style_image_baseurl_, property_value(baseurl, important));
            }
            break;

        case _list_style_:
            parse_list_style(value, baseurl, important);
            break;

            //  =============================  FONT  =============================

        case _font_:
            parse_font(value, important);
            break;

        case _font_family_:
            if(parse_font_family(value, str))
            {
                add_parsed_property(name, property_value(str, important));
            }
            break;

        case _font_weight_:
            if(parse_font_weight(val, *len))
            {
                add_parsed_property(name, property_value(*len, important));
            }
            break;

        case _text_decoration_:
            parse_text_decoration(value, important, container);
            break;

        case _text_decoration_thickness_:
            add_length_property(name, val, style_text_decoration_thickness_strings, f_length_percentage | f_positive,
                                important);
            break;

        case _text_decoration_color_:
            parse_text_decoration_color(val, important, container);
            break;

        case _text_decoration_line_:
            parse_text_decoration_line(value, important);
            break;

        case _text_emphasis_:
            parse_text_emphasis(value, important, container);
            break;

        case _text_emphasis_style_:
            str = get_repr(value, 0, -1, true);
            add_parsed_property(name, property_value(str, important));
            break;

        case _text_emphasis_color_:
            parse_text_emphasis_color(val, important, container);
            break;

        case _text_emphasis_position_:
            parse_text_emphasis_position(value, important);
            break;

            //  =============================  FLEX  =============================

        case _flex_:
            parse_flex(value, important);
            break;

        case _flex_grow_: // <number [0,∞]>
        case _flex_shrink_:
            if(val.type == NUMBER && val.n.number >= 0)
            {
                add_parsed_property(name, property_value(val.n.number, important));
            }
            break;

        case _flex_basis_:
            add_length_property(name, val, flex_basis_strings, f_length_percentage | f_positive, important);
            break;

        case _flex_flow_:
            parse_flex_flow(value, important);
            break;

        case _justify_content_:
        case _align_content_:
            parse_align_content(name, value, important);
            break;

        case _align_items_:
        case _align_self_:
            parse_align_self(name, value, important);
            break;

        case _justify_items_:
        case _justify_self_:
            {
                auto index = css_values(justify_align_items_strings).value_index(ident);
                if(index.has_value() && (name == _justify_self_ || *index != flex_align_items_auto))
                {
                    add_parsed_property(name, property_value(*index, important));
                } else if(ident == "baseline" && value.size() == 1)
                {
                    add_parsed_property(name, property_value(flex_align_items_baseline, important));
                } else if(value.size() == 2 && value[0].type == IDENT && value[1].type == IDENT)
                {
                    const auto first  = value[0].ident();
                    const auto second = value[1].ident();
                    if((first == "first" || first == "last") && second == "baseline")
                    {
                        add_parsed_property(name, property_value(flex_align_items_baseline |
                                                                     (first == "first" ? flex_align_items_first
                                                                                       : flex_align_items_last),
                                                                 important));
                    } else if(first == "baseline" && (second == "first" || second == "last"))
                    {
                        add_parsed_property(name, property_value(flex_align_items_baseline |
                                                                     (second == "first" ? flex_align_items_first
                                                                                        : flex_align_items_last),
                                                                 important));
                    }
                }
            }
            break;

        case _order_: // <integer>
            if(val.type == NUMBER && val.n.number_type == css_number_integer)
            {
                add_parsed_property(name, property_value(static_cast<int>(val.n.number), important));
            }
            break;

        case _grid_:
        case _grid_template_:
            parse_grid(name, value, important);
            break;

        case _grid_template_areas_:
            {
                grid_template_areas areas;
                if(is_one_of(ident, "initial", "unset") || parse_grid_template_areas(value, areas))
                {
                    add_parsed_property(name, property_value(areas, important));
                }
            }
            break;

        case _grid_template_columns_:
        case _grid_template_rows_:
            {
                grid_track_list tracks;
                if(parse_grid_track_list(value, tracks) && tracks.size() <= 1024)
                {
                    add_parsed_property(name, property_value(tracks, important));
                }
            }
            break;

        case _grid_auto_columns_:
        case _grid_auto_rows_:
            {
                grid_track_list tracks;
                const bool      has_repeat = std::any_of(value.begin(), value.end(), [](const css_token& token) {
                    return token.type == SQUARE_BLOCK ||
                           (token.type == CV_FUNCTION && lowcase(token.name()) == "repeat");
                });
                if(!has_repeat && parse_grid_track_list(value, tracks) && !tracks.empty())
                {
                    add_parsed_property(name, property_value(tracks, important));
                }
            }
            break;

        case _grid_column_start_:
        case _grid_column_end_:
        case _grid_row_start_:
        case _grid_row_end_:
            {
                grid_line line;
                if(parse_grid_line(value, line))
                {
                    add_parsed_property(name, property_value(line, important));
                }
            }
            break;

        case _grid_area_:
            {
                grid_line lines[4];
                size_t    count = 0;
                auto      first = value.begin();
                bool      valid = true;
                for(auto token = value.begin(); token != value.end(); ++token)
                {
                    if(token->ch == '/')
                    {
                        if(count == 3 || !parse_grid_line(css_token_vector(first, token), lines[count]))
                        {
                            valid = false;
                            break;
                        }
                        ++count;
                        first = token + 1;
                    }
                }
                if(valid && parse_grid_line(css_token_vector(first, value.end()), lines[count]))
                {
                    ++count;
                    if(count < 2 && lines[0].name_only)
                    {
                        lines[1] = lines[0];
                    }
                    if(count < 3 && lines[0].name_only)
                    {
                        lines[2] = lines[0];
                    }
                    if(count < 4 && lines[1].name_only)
                    {
                        lines[3] = lines[1];
                    }
                    add_parsed_property(_grid_row_start_, property_value(lines[0], important));
                    add_parsed_property(_grid_column_start_, property_value(lines[1], important));
                    add_parsed_property(_grid_row_end_, property_value(lines[2], important));
                    add_parsed_property(_grid_column_end_, property_value(lines[3], important));
                }
            }
            break;

        case _grid_column_:
        case _grid_row_:
            {
                grid_placement placement;
                if(parse_grid_placement(value, placement))
                {
                    const auto start = name == _grid_column_ ? _grid_column_start_ : _grid_row_start_;
                    const auto end   = name == _grid_column_ ? _grid_column_end_ : _grid_row_end_;
                    add_parsed_property(start, property_value(placement.start, important));
                    add_parsed_property(end, property_value(placement.end, important));
                }
            }
            break;

        case _row_gap_:
        case _column_gap_:
            {
                constexpr auto gap_keywords = split_css_values<1>("normal");
                add_length_property(name, val, gap_keywords, f_length_percentage | f_positive, important);
            }
            break;

        case _gap_:
            {
                constexpr auto gap_keywords = split_css_values<1>("normal");
                css_length     gaps[2];
                if(!value.empty() && value.size() <= 2 &&
                   gaps[0].from_token(value[0], f_length_percentage | f_positive, gap_keywords) &&
                   (value.size() == 1 || gaps[1].from_token(value[1], f_length_percentage | f_positive, gap_keywords)))
                {
                    add_parsed_property(_row_gap_, property_value(gaps[0], important));
                    add_parsed_property(_column_gap_, property_value(value.size() == 1 ? gaps[0] : gaps[1], important));
                }
            }
            break;

            //  =============================  COUNTER, CONTENT  =============================

        case _counter_increment_:
        case _counter_reset_:
            {
                // TODO: parse it properly here
                string_vector strings;
                for(const auto& tok : value)
                {
                    strings.push_back(tok.get_repr(true));
                }
                add_parsed_property(name, property_value(strings, important));
                break;
            }

        case _content_:
            // TODO: parse it properly here
            str = get_repr(value, 0, -1, true);
            add_parsed_property(name, property_value(str, important));
            break;

        case _quotes_:
            {
                // https://drafts.csswg.org/css-content-3/#propdef-quotes
                // auto | none | [<string> <string>]+
                if(value.size() == 1)
                {
                    const auto ident = value[0].ident();
                    if(ident == "auto" || ident == "none")
                    {
                        add_parsed_property(
                            name, property_value(ident == "auto" ? css_quotes() : css_quotes::none(), important));
                    }
                    break;
                }
                if(value.size() < 2 || value.size() % 2 != 0)
                {
                    break; // value must contain one or more pairs of strings
                }
                std::vector<std::string> strings;
                strings.reserve(value.size());
                bool valid = true;
                for(const auto& tok : value)
                {
                    if(tok.type != STRING)
                    {
                        valid = false;
                        break;
                    }
                    strings.push_back(tok.str());
                }
                if(valid)
                {
                    add_parsed_property(name, property_value(css_quotes::from_strings(std::move(strings)), important));
                }
            }
            break;

            //  ==================================  OTHER  ==================================

        case _cursor_:
            str = get_repr(value, 0, -1, true);
            add_parsed_property(name, property_value(str, important));
            break;

        //  =============================  CUSTOM PROPERTY  =============================

        // https://drafts.csswg.org/css-variables-2/#defining-variables
        default:
            if(_s(name).substr(0, 2) == "--" && _s(name).size() >= 3 && (value.empty() || is_declaration_value(value)))
            {
                add_parsed_property(name, property_value(value, important));
            }
        }
    }

    void style::add_property(string_id name, const std::string& value, const std::string& baseurl, bool important,
                             document_container* container)
    {
        auto tokens = normalize(value, f_componentize | f_remove_whitespace);
        add_property(name, tokens, baseurl, important, container);
    }

    // This should be the same as parse_bg_image, but list-style-image is currently a string (not an image).
    bool style::parse_list_style_image(const css_token& tok, std::string& url)
    {
        if(tok.ident() == "none")
        {
            url = "";
            return true;
        }

        return parse_url(tok, url);
    }

    // https://drafts.csswg.org/css-lists/#list-style-property
    // <'list-style-position'> || <'list-style-image'> || <'list-style-type'>
    void style::parse_list_style(const css_token_vector& tokens, const std::string& baseurl, bool important)
    {
        // initial values:  https://developer.mozilla.org/en-US/docs/Web/CSS/list-style#formal_definition
        int         type     = list_style_type_disc;
        int         position = list_style_position_outside;
        std::string image    = ""; // none

        bool type_found     = false;
        bool position_found = false;
        bool image_found    = false;
        int  none_count     = 0;

        for(const auto& token : tokens)
        {
            // "...none is a valid value for both list-style-image and list-style-type. To resolve this ambiguity,
            // a value of none ... must be applied to whichever of the two properties aren’t otherwise set by the
            // shorthand."
            if(token.ident() == "none")
            {
                none_count++;
                continue;
            }
            if(!type_found && parse_keyword(token, type, list_style_type_strings))
            {
                type_found = true;
            } else if(!position_found && parse_keyword(token, position, list_style_position_strings))
            {
                position_found = true;
            } else if(!image_found && parse_list_style_image(token, image))
            {
                image_found = true;
            } else
            {
                return; // syntax error
            }
        }

        switch(none_count)
        {
        case 0:
            break;
        case 1:
            if(type_found && image_found)
            {
                return;
            }
            if(!type_found)
            {
                type = list_style_type_none;
            }
            break;
        case 2:
            if(type_found || image_found)
            {
                return;
            }
            type = list_style_type_none;
            break;
        default:
            return; // syntax error
        }

        add_parsed_property(_list_style_type_, property_value(type, important));
        add_parsed_property(_list_style_position_, property_value(position, important));
        add_parsed_property(_list_style_image_, property_value(image, important));
        add_parsed_property(_list_style_image_baseurl_, property_value(baseurl, important));
    }

    // https://developer.mozilla.org/en-US/docs/Web/CSS/border-radius
    // border-radius = <length-percentage [0,∞]>{1,4} [ / <length-percentage [0,∞]>{1,4} ]?
    void style::parse_border_radius(const css_token_vector& tokens, bool important)
    {
        int i;
        for(i = 0; i < static_cast<int>(tokens.size()) && tokens[i].ch != '/'; i++)
        {
        }

        if(i == static_cast<int>(tokens.size())) // no '/'
        {
            css_length len[4];
            if(int n = parse_1234_lengths(tokens, len, f_length_percentage | f_positive))
            {
                add_four_properties(_border_top_left_radius_x_, len, n, important);
                add_four_properties(_border_top_left_radius_y_, len, n, important);
            }
        } else
        {
            auto raduis_x = slice(tokens, 0, i);
            auto raduis_y = slice(tokens, i + 1);

            css_length rx[4], ry[4];
            int        n = parse_1234_lengths(raduis_x, rx, f_length_percentage | f_positive);
            int        m = parse_1234_lengths(raduis_y, ry, f_length_percentage | f_positive);

            if(n && m)
            {
                add_four_properties(_border_top_left_radius_x_, rx, n, important);
                add_four_properties(_border_top_left_radius_y_, ry, m, important);
            }
        }
    }

    bool parse_border_width(const css_token& token, css_length& w)
    {
        css_length width;
        if(!width.from_token(token, f_length | f_positive, border_width_strings))
        {
            return false;
        }

        if(width.is_predefined())
        {
            width.set_value(border_width_values[width.predef()], css_units_px);
        }

        w = width;
        return true;
    }

    // https://drafts.csswg.org/css-backgrounds/#propdef-border
    // <line-width> || <line-style> || <color>
    // <line-width> = <length [0,∞]> | thin | medium | thick
    // <line-style> = none | hidden | dotted | dashed | solid | double | groove | ridge | inset | outset
    bool parse_border_helper(const css_token_vector& tokens, document_container* container, css_length& width,
                             border_style& style, web_color& color)
    {
        // initial values:  https://developer.mozilla.org/en-US/docs/Web/CSS/border#formal_definition
        css_length   _width = border_width_medium_value;
        border_style _style = border_style_none;
        web_color    _color = web_color::current_color;

        bool width_found = false;
        bool style_found = false;
        bool color_found = false;

        for(const auto& token : tokens)
        {
            if(!width_found && parse_border_width(token, _width))
            {
                width_found = true;
            } else if(!style_found && parse_keyword(token, _style, border_style_strings))
            {
                style_found = true;
            } else if(!color_found && parse_color(token, _color, container))
            {
                color_found = true;
            } else
            {
                return false;
            }
        }

        width = _width;
        style = _style;
        color = _color;
        return true;
    }

    void style::parse_border(const css_token_vector& tokens, bool important, document_container* container)
    {
        css_length   width;
        border_style style;
        web_color    color;

        if(!parse_border_helper(tokens, container, width, style, color))
        {
            return;
        }

        for(auto name : {_border_left_width_, _border_right_width_, _border_top_width_, _border_bottom_width_})
        {
            add_parsed_property(name, property_value(width, important));
        }

        for(auto name : {_border_left_style_, _border_right_style_, _border_top_style_, _border_bottom_style_})
        {
            add_parsed_property(name, property_value(style, important));
        }

        for(auto name : {_border_left_color_, _border_right_color_, _border_top_color_, _border_bottom_color_})
        {
            add_parsed_property(name, property_value(color, important));
        }
    }

    // https://drafts.csswg.org/css-backgrounds/#border-shorthands
    // border-top, border-right, border-bottom, border-left
    void style::parse_border_side(string_id name, const css_token_vector& tokens, bool important,
                                  document_container* container)
    {
        css_length   width;
        border_style style;
        web_color    color;

        if(!parse_border_helper(tokens, container, width, style, color))
        {
            return;
        }

        add_parsed_property(_id(_s(name) + "-width"), property_value(width, important));
        add_parsed_property(_id(_s(name) + "-style"), property_value(style, important));
        add_parsed_property(_id(_s(name) + "-color"), property_value(color, important));
    }

    // https://drafts.csswg.org/css-ui/#outline-color
    // <color> | invert | auto
    bool parse_outline_color(const css_token& tok, web_color& color, document_container* container)
    {
        if(tok.ident() == "invert" || tok.ident() == "auto")
        {
            color = web_color::current_color;
            return true;
        }
        return parse_color(tok, color, container);
    }

    // https://drafts.csswg.org/css-ui/#outline-style
    // auto | <line-style>
    bool parse_outline_style(const css_token& tok, border_style& style)
    {
        if(tok.ident() == "auto")
        {
            style = border_style_auto;
            return true;
        }
        return parse_keyword(tok, style, border_style_strings);
    }

    // https://drafts.csswg.org/css-ui/#outline
    // <'outline-width'> || <'outline-style'> || <'outline-color'>
    bool parse_outline_helper(const css_token_vector& tokens, document_container* container, css_length& width,
                              border_style& style, web_color& color)
    {
        // initial values: https://developer.mozilla.org/en-US/docs/Web/CSS/outline#formal_definition
        css_length   _width = border_width_medium_value;
        border_style _style = border_style_none;
        web_color    _color = web_color::current_color;

        bool width_found = false;
        bool style_found = false;
        bool color_found = false;

        for(const auto& token : tokens)
        {
            if(!width_found && parse_border_width(token, _width))
            {
                width_found = true;
            } else if(!style_found && parse_outline_style(token, _style))
            {
                style_found = true;
            } else if(!color_found && parse_outline_color(token, _color, container))
            {
                color_found = true;
            } else
            {
                return false;
            }
        }

        width = _width;
        style = _style;
        color = _color;
        return true;
    }

    void style::parse_outline(const css_token_vector& tokens, bool important, document_container* container)
    {
        css_length   width;
        border_style style;
        web_color    color;

        if(!parse_outline_helper(tokens, container, width, style, color))
        {
            return;
        }

        add_parsed_property(_outline_width_, property_value(width, important));
        add_parsed_property(_outline_style_, property_value(style, important));
        add_parsed_property(_outline_color_, property_value(color, important));
    }

    // columns = <'column-width'> || <'column-count'>
    // https://drafts.csswg.org/css-multicol-1/#columns
    void style::parse_columns(const css_token_vector& tokens, bool important)
    {
        constexpr auto auto_val = split_css_values<1>("auto");

        if(tokens.empty() || tokens.size() > 2)
        {
            return;
        }

        css_length width = css_length::predef_value(0); // auto
        css_length width_value;
        int        count       = 0; // auto
        int        count_value = 0;
        bool       has_width   = false;
        bool       has_count   = false;
        bool       valid       = true;

        for(const auto& token : tokens)
        {
            if(token.ident() == "auto")
            {
                // auto means whichever of the two is not set yet; both may be auto.
            } else if(!has_count && token.type == NUMBER && token.n.number >= 1 && token.n.number <= max_column_count &&
                      std::fabs(token.n.number - std::floor(token.n.number)) < 0.0001f)
            {
                count_value = static_cast<int>(token.n.number);
                has_count   = true;
            } else if(!has_width && width_value.from_token(token, f_length | f_positive, auto_val))
            {
                has_width = true;
            } else
            {
                valid = false;
                break;
            }
        }

        // Both a length and an integer leave no room for a third value.
        if(!valid || (has_width && has_count && tokens.size() > 2))
        {
            return;
        }

        if(has_width)
        {
            width = width_value;
        }
        if(has_count)
        {
            count = count_value;
        }

        add_parsed_property(_column_width_, property_value(width, important));
        add_parsed_property(_column_count_, property_value(count, important));
    }

    // column-rule = <'column-rule-width'> || <'column-rule-style'> || <'column-rule-color'>
    // https://drafts.csswg.org/css-multicol-1/#column-rule
    void style::parse_column_rule(const css_token_vector& tokens, bool important, document_container* container)
    {
        css_length   width;
        border_style style;
        web_color    color;

        if(!parse_border_helper(tokens, container, width, style, color))
        {
            return;
        }

        add_parsed_property(_column_rule_width_, property_value(width, important));
        add_parsed_property(_column_rule_style_, property_value(style, important));
        add_parsed_property(_column_rule_color_, property_value(color, important));
    }

    void style::parse_box_shadow(const css_token_vector& tokens, bool important, document_container* container)
    {
        size_vector   offsets;
        length_vector blurs;
        length_vector spreads;
        color_vector  colors;
        int_vector    positions;

        auto layers = parse_comma_separated_list(tokens);
        if(layers.empty())
        {
            return;
        }

        // `none` resets every longhand.
        if(layers.size() == 1 && layers[0].size() == 1 && layers[0][0].ident() == "none")
        {
            add_parsed_property(_box_shadow_offset_, property_value(offsets, important));
            add_parsed_property(_box_shadow_blur_, property_value(blurs, important));
            add_parsed_property(_box_shadow_spread_, property_value(spreads, important));
            add_parsed_property(_box_shadow_color_, property_value(colors, important));
            add_parsed_property(_box_shadow_position_, property_value(positions, important));
            return;
        }

        for(const auto& layer : layers)
        {
            css_length lengths[4];
            int        count = 0;
            web_color  color;
            bool       has_color    = false;
            bool       inset        = false;
            bool       has_position = false;

            for(const auto& token : layer)
            {
                if(!has_position && token.type == IDENT && is_one_of(token.ident(), "outset", "inset"))
                {
                    inset        = token.ident() == "inset";
                    has_position = true;
                    continue;
                }
                // The third length is the blur radius, which may not be negative.
                css_length length;
                if(count < 4 && length.from_token(token, count == 2 ? f_length | f_positive : f_length))
                {
                    lengths[count++] = length;
                    continue;
                }
                if(!has_color && parse_color(token, color, container))
                {
                    has_color = true;
                    continue;
                }
                // An invalid shadow invalidates the whole declaration.
                return;
            }

            if(count < 2)
            {
                return;
            }

            offsets.emplace_back(lengths[0], lengths[1]);
            blurs.emplace_back(count > 2 ? lengths[2] : css_length());
            spreads.emplace_back(count > 3 ? lengths[3] : css_length());
            colors.push_back(has_color ? color : web_color::current_color);
            positions.push_back(inset ? 1 : 0);
        }

        add_parsed_property(_box_shadow_offset_, property_value(offsets, important));
        add_parsed_property(_box_shadow_blur_, property_value(blurs, important));
        add_parsed_property(_box_shadow_spread_, property_value(spreads, important));
        add_parsed_property(_box_shadow_color_, property_value(colors, important));
        add_parsed_property(_box_shadow_position_, property_value(positions, important));
    }

    void style::parse_text_shadow(const css_token_vector& tokens, bool important, document_container* container)
    {
        text_shadow_vector shadows;
        auto               layers = parse_comma_separated_list(tokens);
        if(layers.empty())
        {
            return;
        }
        if(layers.size() == 1 && layers[0].size() == 1 && is_one_of(layers[0][0].ident(), "none", "initial", "unset"))
        {
            add_parsed_property(_text_shadow_, property_value(shadows, important));
            return;
        }
        if(layers.size() > 8)
        {
            layers.resize(8);
        }
        for(const auto& layer : layers)
        {
            css_length lengths[3];
            int        count     = 0;
            web_color  color     = web_color::current_color;
            bool       has_color = false;
            for(const auto& token : layer)
            {
                css_length length;
                if(count < 3 && length.from_token(token, count == 2 ? f_length | f_positive : f_length))
                {
                    lengths[count++] = length;
                    continue;
                }
                if(!has_color && parse_color(token, color, container))
                {
                    has_color = true;
                    continue;
                }
                return;
            }
            if(count < 2)
            {
                return;
            }
            text_shadow ts;
            ts.x     = lengths[0];
            ts.y     = lengths[1];
            ts.blur  = count > 2 ? lengths[2] : css_length(0);
            ts.color = has_color ? color : web_color::current_color;
            shadows.push_back(ts);
        }
        add_parsed_property(_text_shadow_, property_value(shadows, important));
    }

    void style::parse_transform_origin(const css_token_vector& tokens, bool important)
    {
        if(tokens.size() == 1 && is_one_of(tokens[0].ident(), "initial", "unset"))
        {
            length_vector def{css_length(50, css_units_percentage), css_length(50, css_units_percentage)};
            add_parsed_property(_transform_origin_, property_value(def, important));
            return;
        }
        if(tokens.empty() || tokens.size() > 2)
        {
            return;
        }
        auto parse_x = [](const css_token& tok, css_length& out) -> bool {
            const auto id = tok.ident();
            if(id == "left")
            {
                out = css_length(0, css_units_percentage);
                return true;
            }
            if(id == "center")
            {
                out = css_length(50, css_units_percentage);
                return true;
            }
            if(id == "right")
            {
                out = css_length(100, css_units_percentage);
                return true;
            }
            return out.from_token(tok, f_length_percentage);
        };
        auto parse_y = [](const css_token& tok, css_length& out) -> bool {
            const auto id = tok.ident();
            if(id == "top")
            {
                out = css_length(0, css_units_percentage);
                return true;
            }
            if(id == "center")
            {
                out = css_length(50, css_units_percentage);
                return true;
            }
            if(id == "bottom")
            {
                out = css_length(100, css_units_percentage);
                return true;
            }
            return out.from_token(tok, f_length_percentage);
        };
        css_length ox(50, css_units_percentage);
        css_length oy(50, css_units_percentage);
        if(tokens.size() == 1)
        {
            const auto id = tokens[0].ident();
            if(is_one_of(id, "top", "bottom"))
            {
                parse_y(tokens[0], oy);
            } else if(!parse_x(tokens[0], ox))
            {
                return;
            }
        } else
        {
            const auto id0 = tokens[0].ident();
            const auto id1 = tokens[1].ident();
            if((is_one_of(id0, "top", "bottom") || is_one_of(id1, "left", "right")) && parse_y(tokens[0], oy) &&
               parse_x(tokens[1], ox))
            {
                // Swapped keyword order (e.g. "top left").
            } else if(!parse_x(tokens[0], ox) || !parse_y(tokens[1], oy))
            {
                return;
            }
        }
        length_vector origin{ox, oy};
        add_parsed_property(_transform_origin_, property_value(origin, important));
    }
    bool parse_length(const css_token& tok, css_length& length, int options, css_values keywords)
    {
        return length.from_token(tok, options, keywords);
    }

    // parses 1 or 2 lengths, but always returns 2 lengths
    bool parse_two_lengths(const css_token_vector& tokens, css_length len[2], int options)
    {
        auto n = tokens.size();
        if(n != 1 && n != 2)
        {
            return false;
        }

        css_length a, b;
        if(!a.from_token(tokens[0], options))
        {
            return false;
        }
        if(n == 1)
        {
            b = a;
        }

        if(n == 2 && !b.from_token(tokens[1], options))
        {
            return false;
        }

        len[0] = a;
        len[1] = b;
        return true;
    }

    // parses 1,2,3 or 4 tokens, returns number of tokens parsed or 0 if error
    template <class T, class... Args>
    int parse_1234_values(const css_token_vector& tokens, T result[4], bool (*parse)(const css_token&, T&, Args...),
                          Args... args)
    {
        if(tokens.size() > 4)
        {
            return 0;
        }

        for(size_t i = 0; i < tokens.size(); i++)
        {
            if(!parse(tokens[i], result[i], args...))
            {
                return 0;
            }
        }
        return static_cast<int>(tokens.size());
    }

    int parse_1234_lengths(const css_token_vector& tokens, css_length len[4], int options, css_values keywords)
    {
        return parse_1234_values(tokens, len, parse_length, options, keywords);
    }

    // This function implements the logic of the kind "if two values are specified, the first one applies to
    // top and bottom, the second one to left and right". Works in conjunction with parse_1234_values.
    template <class T> void style::add_four_properties(string_id top_name, T val[4], int n, bool important)
    {
        // These always go in trbl order, see comment for "CSS property names" in string_id.
        string_id top    = top_name; // top-left for corners
        auto      right  = static_cast<string_id>(top_name + 1);
        auto      bottom = static_cast<string_id>(top_name + 2);
        auto      left   = static_cast<string_id>(top_name + 3);

        // n      4 3 2 1
        // top    0 0 0 0  0
        // right  1 1 1 0  n>1
        // bottom 2 2 0 0  n/3*2
        // left   3 1 1 0  n/2+n/4

        add_parsed_property(top, property_value(val[0], important));
        add_parsed_property(right, property_value(val[n > 1], important));
        add_parsed_property(bottom, property_value(val[n / 3 * 2], important));
        add_parsed_property(left, property_value(val[n / 2 + n / 4], important));
    }

    void style::parse_background(const css_token_vector& tokens, const std::string& baseurl, bool important,
                                 document_container* container)
    {
        auto layers = parse_comma_separated_list(tokens);
        if(layers.empty())
        {
            return;
        }

        web_color          color;
        std::vector<image> images;
        length_vector      x_positions, y_positions;
        size_vector        sizes;
        int_vector         repeats, attachments, origins, clips;

        for(size_t i = 0; i < layers.size(); i++)
        {
            background bg;
            if(!parse_bg_layer(layers[i], container, bg, i == layers.size() - 1))
            {
                return;
            }

            color = bg.m_color;
            images.push_back(bg.m_image[0]);
            x_positions.push_back(bg.m_position_x[0]);
            y_positions.push_back(bg.m_position_y[0]);
            sizes.push_back(bg.m_size[0]);
            repeats.push_back(bg.m_repeat[0]);
            attachments.push_back(bg.m_attachment[0]);
            origins.push_back(bg.m_origin[0]);
            clips.push_back(bg.m_clip[0]);
        }

        add_parsed_property(_background_color_, property_value(color, important));
        add_parsed_property(_background_image_, property_value(images, important));
        add_parsed_property(_background_image_baseurl_, property_value(baseurl, important));
        add_parsed_property(_background_position_x_, property_value(x_positions, important));
        add_parsed_property(_background_position_y_, property_value(y_positions, important));
        add_parsed_property(_background_size_, property_value(sizes, important));
        add_parsed_property(_background_repeat_, property_value(repeats, important));
        add_parsed_property(_background_attachment_, property_value(attachments, important));
        add_parsed_property(_background_origin_, property_value(origins, important));
        add_parsed_property(_background_clip_, property_value(clips, important));
    }

    // https://drafts.csswg.org/css-backgrounds/#typedef-bg-layer
    // <bg-layer> = <bg-image> || <bg-position> [ / <bg-size> ]? || <repeat-style> || <attachment> || <visual-box> ||
    // <visual-box> <final-bg-layer> =  <bg-layer> || <'background-color'>
    bool style::parse_bg_layer(const css_token_vector& tokens, document_container* container, background& bg,
                               bool final_layer)
    {
        bg.m_color      = web_color::transparent;
        bg.m_image      = {image()};
        bg.m_position_x = {css_length(0, css_units_percentage)};
        bg.m_position_y = {css_length(0, css_units_percentage)};
        bg.m_size       = {
            css_size(css_length::predef_value(background_size_auto), css_length::predef_value(background_size_auto))};
        bg.m_repeat     = {background_repeat_repeat};
        bg.m_attachment = {background_attachment_scroll};
        bg.m_origin     = {background_box_padding};
        bg.m_clip       = {background_box_border};

        bool color_found      = false;
        bool image_found      = false;
        bool position_found   = false;
        bool repeat_found     = false;
        bool attachment_found = false;
        bool origin_found     = false;
        bool clip_found       = false;

        for(int i = 0; i < static_cast<int>(tokens.size()); i++)
        {
            if(!color_found && final_layer && parse_color(tokens[i], bg.m_color, container))
            {
                color_found = true;
            } else if(!image_found && parse_bg_image(tokens[i], bg.m_image[0], container))
            {
                image_found = true;
            } else if(!position_found &&
                      parse_bg_position_size(tokens, i, bg.m_position_x[0], bg.m_position_y[0], bg.m_size[0]))
            {
                position_found = true, i--;
            }
            // Note: double keyword <repeat-style> values are not supported yet.
            else if(!repeat_found && parse_keyword(tokens[i], bg.m_repeat[0], background_repeat_strings))
            {
                repeat_found = true;
            } else if(!attachment_found && parse_keyword(tokens[i], bg.m_attachment[0], background_attachment_strings))
            {
                attachment_found = true;
            }
            // If one <visual-box> value is present then it sets both background-origin and background-clip to that
            // value. If two values are present, then the first sets background-origin and the second background-clip.
            else if(!origin_found && parse_keyword(tokens[i], bg.m_origin[0], background_box_strings))
            {
                origin_found = true, bg.m_clip[0] = bg.m_origin[0];
            } else if(!clip_found && parse_keyword(tokens[i], bg.m_clip[0], background_box_strings))
            {
                clip_found = true;
            } else
            {
                return false;
            }
        }
        return true;
    }

    // <bg-position> [ / <bg-size> ]?
    bool parse_bg_position_size(const css_token_vector& tokens, int& index, css_length& x, css_length& y,
                                css_size& size)
    {
        if(!parse_bg_position(tokens, index, x, y, true))
        {
            return false;
        }

        if(at(tokens, index).ch != '/')
        {
            return true; // no [ / <bg-size> ]
        }

        if(!parse_bg_size(tokens, ++index, size))
        {
            index--;      // restore index to point to '/'
            return false; // has '/', but <bg-size> failed to parse
        }

        return true; // both <bg-position> and <bg-size> parsed successfully
    }

    // https://drafts.csswg.org/css-backgrounds/#typedef-bg-size
    // <bg-size> = [ <length-percentage [0,∞]> | auto ]{1,2} | cover | contain
    bool parse_bg_size(const css_token_vector& tokens, int& index, css_size& size)
    {
        css_length a, b;

        if(!a.from_token(at(tokens, index), f_length_percentage | f_positive, background_size_strings))
        {
            return false;
        }

        // cover | contain
        if(a.is_predefined() && a.predef() != background_size_auto)
        {
            size.width = size.height = a;
            index++;
            return true;
        }

        constexpr auto auto_val = split_css_values<1>("auto");
        if(b.from_token(at(tokens, index + 1), f_length_percentage | f_positive, auto_val))
        {
            index += 2;
        } else
        {
            b.predef(background_size_auto); // If only one value is given the second is assumed to be auto.
            index++;
        }

        size.width  = a;
        size.height = b;
        return true;
    }

    bool is_one_of_predef(const css_length& x, int idx1, int idx2)
    {
        return x.is_predefined() && is_one_of(x.predef(), idx1, idx2);
    }

    // https://drafts.csswg.org/css-backgrounds/#typedef-bg-position
    // https://www.w3.org/TR/css-values-4/#position
    // <bg-position> = [ left | center | right | top | bottom | <length-percentage> ] |
    //   [ left | center | right | <length-percentage> ]  [ top | center | bottom | <length-percentage> ]
    // Side-relative values (like bottom 10%) are not supported, so only 1 or 2 values are parsed (not 3 or 4).
    bool parse_bg_position(const css_token_vector& tokens, int& index, css_length& x, css_length& y,
                           bool convert_keywords_to_percents)
    {
        enum
        {
            left   = background_position_left,
            right  = background_position_right,
            top    = background_position_top,
            bottom = background_position_bottom,
            center = background_position_center
        };

        css_length a, b;

        if(!a.from_token(at(tokens, index), f_length_percentage, background_position_strings))
        {
            return false;
        }

        if(!b.from_token(at(tokens, index + 1), f_length_percentage, background_position_strings))
        {
            // If only one value is specified, the second value is assumed to be center.
            b.predef(center);

            // fix wrong order
            if(is_one_of_predef(a, top, bottom))
            {
                std::swap(a, b);
            }

            index++;
        } else // two values
        {
            // try to fix wrong order
            // A pair of keywords can be reordered, while a combination of keyword and length or percentage cannot.
            if((is_one_of_predef(a, top, bottom) && b.is_predefined()) ||
               (a.is_predefined() && is_one_of_predef(b, left, right)))
            {
                std::swap(a, b);
            }

            // check for wrong order
            if(is_one_of_predef(a, top, bottom) || is_one_of_predef(b, left, right))
            {
                return false;
            }

            index += 2;
        }

        if(convert_keywords_to_percents)
        {
            if(a.is_predefined())
            {
                a.set_value(background_position_percentages[a.predef()], css_units_percentage);
            }
            if(b.is_predefined())
            {
                b.set_value(background_position_percentages[b.predef()], css_units_percentage);
            }
        }

        x = a;
        y = b;
        return true;
    }

    void style::parse_background_image(const css_token_vector& tokens, const std::string& baseurl, bool important,
                                       document_container* container)
    {
        auto layers = parse_comma_separated_list(tokens);
        if(layers.empty())
        {
            return;
        }

        std::vector<image> images;

        for(const auto& layer : layers)
        {
            image image;
            if(layer.size() != 1)
            {
                return;
            }
            if(!parse_bg_image(layer[0], image, container))
            {
                return;
            }
            images.push_back(image);
        }

        add_parsed_property(_background_image_, property_value(images, important));
        add_parsed_property(_background_image_baseurl_, property_value(baseurl, important));
    }

    // <bg-image> = <image> | none
    // <image> = <url> | <gradient>
    bool parse_bg_image(const css_token& tok, image& bg_image, document_container* container)
    {
        if(tok.ident() == "none")
        {
            bg_image.type = image::type_none;
            return true;
        }

        std::string url;
        if(parse_url(tok, url))
        {
            bg_image.type = image::type_url;
            bg_image.url  = url;
            return true;
        }

        if(parse_gradient(tok, bg_image.m_gradient, container))
        {
            bg_image.type = image::type_gradient;
            return true;
        }

        return false;
    }

    // https://drafts.csswg.org/css-values-4/#urls
    bool parse_url(const css_token& tok, std::string& url)
    {
        if(tok.type == URL) // legacy syntax without quotes: url(x.com)
        {
            url = trim(tok.str());
            return true;
        }

        if(tok.type == CV_FUNCTION && is_one_of(lowcase(tok.name()), "url", "src") &&
           // note: relying on whitespace having been removed from tok.value
           tok.value.size() == 1 && tok.value[0].type == STRING)
        {
            url = trim(tok.value[0].str());
            return true;
        }

        return false;
    }

    void style::parse_keyword_comma_list(string_id name, const css_token_vector& tokens, bool important)
    {
        auto layers = parse_comma_separated_list(tokens);
        if(layers.empty())
        {
            return;
        }

        int_vector vec;

        for(const auto& layer : layers)
        {
            int idx;
            if(layer.size() != 1)
            {
                return;
            }
            if(!parse_keyword(layer[0], idx, m_valid_values.at(name)))
            {
                return;
            }
            vec.push_back(idx);
        }

        add_parsed_property(name, property_value(vec, important));
    }

    void style::parse_background_position(const css_token_vector& tokens, bool important)
    {
        auto layers = parse_comma_separated_list(tokens);
        if(layers.empty())
        {
            return;
        }

        length_vector x_positions, y_positions;

        for(const auto& layer : layers)
        {
            css_length x, y;
            int        index = 0;
            if(!parse_bg_position(layer, index, x, y, true) || index != static_cast<int>(layer.size()))
            {
                return;
            }

            x_positions.push_back(x);
            y_positions.push_back(y);
        }

        add_parsed_property(_background_position_x_, property_value(x_positions, important));
        add_parsed_property(_background_position_y_, property_value(y_positions, important));
    }

    void style::parse_background_size(const css_token_vector& tokens, bool important)
    {
        auto layers = parse_comma_separated_list(tokens);
        if(layers.empty())
        {
            return;
        }

        size_vector sizes;

        for(const auto& layer : layers)
        {
            css_size size;
            int      index = 0;
            if(!parse_bg_size(layer, index, size) || index != static_cast<int>(layer.size()))
            {
                return;
            }

            sizes.push_back(size);
        }

        add_parsed_property(_background_size_, property_value(sizes, important));
    }

    // mask = <mask-layer>#  https://drafts.csswg.org/css-masking-1/#propdef-mask
    void style::parse_mask(const css_token_vector& tokens, const std::string& baseurl, bool important,
                           document_container* container)
    {
        auto layers = parse_comma_separated_list(tokens);
        if(layers.empty())
        {
            return;
        }

        std::vector<image> images;
        length_vector      x_positions, y_positions;
        size_vector        sizes;
        int_vector         repeats, origins, clips, modes, composites;

        for(const auto& layer_tokens : layers)
        {
            mask_layer_value layer;
            if(!parse_mask_layer(layer_tokens, container, layer))
            {
                return;
            }

            images.push_back(layer.source);
            x_positions.push_back(layer.position_x);
            y_positions.push_back(layer.position_y);
            sizes.push_back(layer.size);
            repeats.push_back(layer.repeat);
            origins.push_back(layer.origin);
            clips.push_back(layer.clip);
            modes.push_back(layer.mode);
            composites.push_back(layer.composite);
        }

        add_parsed_property(_mask_image_, property_value(images, important));
        add_parsed_property(_mask_image_baseurl_, property_value(baseurl, important));
        add_parsed_property(_mask_position_x_, property_value(x_positions, important));
        add_parsed_property(_mask_position_y_, property_value(y_positions, important));
        add_parsed_property(_mask_size_, property_value(sizes, important));
        add_parsed_property(_mask_repeat_, property_value(repeats, important));
        add_parsed_property(_mask_origin_, property_value(origins, important));
        add_parsed_property(_mask_clip_, property_value(clips, important));
        add_parsed_property(_mask_mode_, property_value(modes, important));
        add_parsed_property(_mask_composite_, property_value(composites, important));
    }

    // <mask-layer> = <mask-reference> || <position> [ / <bg-size> ]? || <repeat-style> ||
    //   <geometry-box> || [ <geometry-box> | no-clip ] || <compositing-operator> || <masking-mode>
    bool style::parse_mask_layer(const css_token_vector& tokens, document_container* container, mask_layer_value& layer)
    {
        bool image_found     = false;
        bool position_found  = false;
        bool repeat_found    = false;
        bool origin_found    = false;
        bool clip_found      = false;
        bool composite_found = false;
        bool mode_found      = false;

        for(int i = 0; i < static_cast<int>(tokens.size()); i++)
        {
            if(!image_found && parse_bg_image(tokens[i], layer.source, container))
            {
                image_found = true;
            } else if(!position_found &&
                      parse_bg_position_size(tokens, i, layer.position_x, layer.position_y, layer.size))
            {
                position_found = true, i--;
            } else if(!repeat_found && parse_keyword(tokens[i], layer.repeat, background_repeat_strings))
            {
                repeat_found = true;
            }
            // The first <geometry-box> sets both mask-origin and mask-clip. If mask-clip was already
            // set to no-clip, the box only sets mask-origin.
            else if(!origin_found && parse_keyword(tokens[i], layer.origin, mask_box_strings))
            {
                origin_found = true;
                if(layer.clip != mask_box_no_clip)
                {
                    layer.clip = layer.origin;
                }
            } else if(!clip_found && tokens[i].ident() == "no-clip")
            {
                clip_found = true;
                layer.clip = mask_box_no_clip;
            }
            // A second <geometry-box> sets mask-clip.
            else if(!clip_found && parse_keyword(tokens[i], layer.clip, mask_box_strings))
            {
                clip_found = true;
            } else if(!composite_found && parse_keyword(tokens[i], layer.composite, mask_composite_strings))
            {
                composite_found = true;
            } else if(!mode_found && parse_keyword(tokens[i], layer.mode, mask_mode_strings))
            {
                mode_found = true;
            } else
            {
                return false;
            }
        }
        return true;
    }

    void style::parse_mask_image(const css_token_vector& tokens, const std::string& baseurl, bool important,
                                 document_container* container)
    {
        auto layers = parse_comma_separated_list(tokens);
        if(layers.empty())
        {
            return;
        }

        std::vector<image> images;

        for(const auto& layer : layers)
        {
            image image;
            if(layer.size() != 1 || !parse_bg_image(layer[0], image, container))
            {
                return;
            }
            images.push_back(image);
        }

        add_parsed_property(_mask_image_, property_value(images, important));
        add_parsed_property(_mask_image_baseurl_, property_value(baseurl, important));
    }

    void style::parse_mask_position(const css_token_vector& tokens, bool important)
    {
        auto layers = parse_comma_separated_list(tokens);
        if(layers.empty())
        {
            return;
        }

        length_vector x_positions, y_positions;

        for(const auto& layer : layers)
        {
            css_length x, y;
            int        index = 0;
            if(!parse_bg_position(layer, index, x, y, true) || index != static_cast<int>(layer.size()))
            {
                return;
            }

            x_positions.push_back(x);
            y_positions.push_back(y);
        }

        add_parsed_property(_mask_position_x_, property_value(x_positions, important));
        add_parsed_property(_mask_position_y_, property_value(y_positions, important));
    }

    void style::parse_mask_size(const css_token_vector& tokens, bool important)
    {
        auto layers = parse_comma_separated_list(tokens);
        if(layers.empty())
        {
            return;
        }

        size_vector sizes;

        for(const auto& layer : layers)
        {
            css_size size;
            int      index = 0;
            if(!parse_bg_size(layer, index, size) || index != static_cast<int>(layer.size()))
            {
                return;
            }

            sizes.push_back(size);
        }

        add_parsed_property(_mask_size_, property_value(sizes, important));
    }

    bool parse_font_weight(const css_token& tok, css_length& weight)
    {
        if(auto idx = css_values(font_weight_strings).value_index(tok.ident()); idx.has_value())
        {
            weight.predef(idx.value());
            return true;
        }

        // https://drafts.csswg.org/css-fonts/#font-weight-absolute-values
        // Note: fractional values are allowed.
        if(tok.type == NUMBER && tok.n.number >= 1 && tok.n.number <= 1000)
        {
            weight.set_value(static_cast<float>(tok.n.number), css_units_none);
            return true;
        }

        return false;
    }

    // <font-style> || <font-variant-css2> || <font-weight>
    // None of the allowed values intersect with <font-size>, it cannot consume <font-size>.
    // Note: <font-weight> can be a number >=1, but <font-size> inside <font> is <length-percentage>,
    // so it can be only 0 number. <font-size> as a standalone property does allow <number>s in quirks mode.
    bool parse_font_style_variant_weight(const css_token_vector& tokens, int& index, int& style, int& variant,
                                         css_length& weight)
    {
        bool style_found   = false;
        bool variant_found = false;
        bool weight_found  = false;
        bool res           = false;

        int i     = index;
        int count = 0;
        while(i < static_cast<int>(tokens.size()) && count++ < 3)
        {
            const auto& tok = tokens[i++];
            // All three properties can have value "normal", and it changes nothing because initial
            // values of all three properties are "normal".
            if(tok.ident() == "normal")
            {
                index++;
                res = true;
            } else if(!style_found && parse_keyword(tok, style, font_style_strings))
            {
                style_found = true;
                index++;
                res = true;
            } else if(!variant_found && parse_keyword(tok, variant, font_variant_strings))
            {
                variant_found = true;
                index++;
                res = true;
            } else if(!weight_found && parse_font_weight(tok, weight))
            {
                weight_found = true;
                index++;
                res = true;
            } else
            {
                break;
            }
        }
        return res;
    }

    // https://www.w3.org/TR/css-values-4/#custom-idents
    bool is_custom_ident(const css_token& tok)
    {
        if(tok.type != IDENT)
        {
            return false;
        }
        // Custom identifiers are case-sensitive, but they should not case-insensitively match any of
        // CSS-wide keywords or "default".
        return !is_one_of(lowcase(tok.name()), "default", "initial", "inherit", "unset");
    }

    // https://drafts.csswg.org/css-fonts/#propdef-font-family
    // font-family = [ <family-name> | <generic-family> ]#
    // <family-name> = <string> | <custom-ident>+
    // <generic-family> = generic( <custom-ident>+ ) | <string> | <custom-ident>+
    bool parse_font_family(const css_token_vector& tokens, std::string& font_family)
    {
        auto list = parse_comma_separated_list(tokens);
        if(list.empty())
        {
            return false;
        }

        std::string result;
        for(const auto& name : list)
        {
            if(name.size() == 1 && name[0].type == STRING)
            {
                // result.push_back(name[0].str);
                result += name[0].str() + ',';
                continue;
            }

            // Otherwise: name must be a list of <custom-ident>s
            // Note: generic( <custom-ident>+ ) is not supported
            std::string str;
            for(const auto& tok : name)
            {
                if(!is_custom_ident(tok))
                {
                    return false;
                }
                str += tok.name() + ' ';
            }
            // result.push_back(trim(str));
            result += trim(str) + ',';
        }
        result.resize(result.size() - 1); // remove last ','
        font_family = result;
        return true;
    }

    // https://developer.mozilla.org/en-US/docs/Web/CSS/font
    // https://drafts.csswg.org/css-fonts/#font-prop
    // font = <font-style-weight>? <font-size> [ / <line-height> ]? <font-family>
    // font = <system-family-name*>
    // <font-style-weight> = <font-style> || <font-variant-css2> || <font-weight> || <font-width-css3*>
    // values marked * are not supported
    void style::parse_font(css_token_vector tokens, bool important)
    {
        // initial values
        int         style       = font_style_normal;
        int         variant     = font_variant_normal;
        css_length  weight      = css_length::predef_value(font_weight_normal);
        css_length  size        = css_length::predef_value(font_size_medium);
        css_length  line_height = css_length::predef_value(line_height_normal);
        std::string font_family; // this argument is mandatory, no need to set initial value

        if(tokens.size() == 1 && (tokens[0].type == STRING || tokens[0].type == IDENT) &&
           css_values(font_system_family_name_strings).has(tokens[0].str()))
        {
            font_family = tokens[0].str();
        } else
        {
            int index = 0;
            parse_font_style_variant_weight(tokens, index, style, variant, weight);

            // font-size = <absolute-size> | <relative-size> | <length-percentage [0,∞]> | math
            if(!size.from_token(at(tokens, index), f_length_percentage | f_positive, font_size_strings))
            {
                return;
            }
            index++;

            if(at(tokens, index).ch == '/')
            {
                index++;
                // https://drafts.csswg.org/css2/#propdef-line-height
                // line-height = normal | <number> | <length> | <percentage>
                if(!line_height.from_token(at(tokens, index), f_number | f_length_percentage, line_height_strings))
                {
                    return;
                }
                index++;
            }

            remove(tokens, 0, index);
            if(!parse_font_family(tokens, font_family))
            {
                return;
            }
        }
        add_parsed_property(_font_style_, property_value(style, important));
        add_parsed_property(_font_variant_, property_value(variant, important));
        add_parsed_property(_font_weight_, property_value(weight, important));
        add_parsed_property(_font_size_, property_value(size, important));
        add_parsed_property(_line_height_, property_value(line_height, important));
        add_parsed_property(_font_family_, property_value(font_family, important));
    }

    void style::parse_text_decoration(const css_token_vector& tokens, bool important, document_container* container)
    {
        css_length       len;
        css_token_vector line_tokens;
        for(const auto& token : tokens)
        {
            if(parse_text_decoration_color(token, important, container))
            {
                continue;
            }

            if(parse_length(token, len, f_length_percentage | f_positive, style_text_decoration_thickness_strings))
            {
                add_parsed_property(_text_decoration_thickness_, property_value(len, important));
            } else
            {
                if(token.type == IDENT)
                {
                    auto style = css_values(style_text_decoration_style_strings).value_index(token.ident());
                    if(style.has_value())
                    {
                        add_parsed_property(_text_decoration_style_, property_value(style.value(), important));
                    } else
                    {
                        line_tokens.push_back(token);
                    }
                } else
                {
                    line_tokens.push_back(token);
                }
            }
        }
        if(!line_tokens.empty())
        {
            parse_text_decoration_line(line_tokens, important);
        }
    }

    bool style::parse_text_decoration_color(const css_token& token, bool important, document_container* container)
    {
        web_color _color;
        if(parse_color(token, _color, container))
        {
            add_parsed_property(_text_decoration_color_, property_value(_color, important));
            return true;
        }
        constexpr auto allowed_values = split_css_values<2>("auto;currentcolor");
        if(token.type == IDENT && css_values(allowed_values).has(token.ident()))
        {
            add_parsed_property(_text_decoration_color_, property_value(web_color::current_color, important));
            return true;
        }
        return false;
    }

    void style::parse_text_decoration_line(const css_token_vector& tokens, bool important)
    {
        int val = 0;
        for(const auto& token : tokens)
        {
            if(token.type == IDENT)
            {
                auto idx = css_values(style_text_decoration_line_strings).value_index(token.ident());
                if(idx.has_value() && idx.value() > 0)
                {
                    val |= 1 << (idx.value() - 1);
                }
            }
        }
        add_parsed_property(_text_decoration_line_, property_value(val, important));
    }

    void style::parse_text_emphasis(const css_token_vector& tokens, bool important, document_container* container)
    {
        std::string style;
        for(const auto& token : std::vector(tokens.rbegin(), tokens.rend()))
        {
            if(parse_text_emphasis_color(token, important, container))
            {
                continue;
            }
            style.insert(0, token.str() + " ");
        }
        style = trim(style);
        if(!style.empty())
        {
            add_parsed_property(_text_emphasis_style_, property_value(style, important));
        }
    }

    bool style::parse_text_emphasis_color(const css_token& token, bool important, document_container* container)
    {
        web_color _color;
        if(parse_color(token, _color, container))
        {
            add_parsed_property(_text_emphasis_color_, property_value(_color, important));
            return true;
        }
        constexpr auto allowed_values = split_css_values<2>("auto;currentcolor");
        if(token.type == IDENT && css_values(allowed_values).has(token.ident()))
        {
            add_parsed_property(_text_emphasis_color_, property_value(web_color::current_color, important));
            return true;
        }
        return false;
    }

    void style::parse_text_emphasis_position(const css_token_vector& tokens, bool important)
    {
        int val = 0;
        for(const auto& token : tokens)
        {
            if(token.type == IDENT)
            {
                auto idx = css_values(style_text_emphasis_position_strings).value_index(token.ident());
                if(idx.has_value() && idx.value() > 0)
                {
                    val |= 1 << (idx.value() - 1);
                }
            }
        }
        add_parsed_property(_text_emphasis_position_, property_value(val, important));
    }

    void style::parse_grid(string_id name, const css_token_vector& value, bool important)
    {
        grid_track_list     rows;
        grid_track_list     columns;
        grid_track_list     auto_rows;
        grid_track_list     auto_columns;
        grid_template_areas template_areas;
        auto_rows.append({grid_track_size{}});
        auto_columns.append({grid_track_size{}});
        grid_auto_flow flow  = grid_auto_flow_row;
        bool           valid = value.size() == 1 && is_one_of(value[0].ident(), "none", "initial", "unset");
        if(!valid)
        {
            auto slash =
                std::find_if(value.begin(), value.end(), [](const css_token& token) { return token.ch == '/'; });
            css_token_vector first(value.begin(), slash);
            css_token_vector second(slash == value.end() ? slash : slash + 1, value.end());
            const bool       has_area_strings =
                std::any_of(first.begin(), first.end(), [](const css_token& token) { return token.type == STRING; });
            if(has_area_strings)
            {
                css_token_vector area_tokens;
                css_token_vector row_tokens;
                auto             append_names = [&](const css_token& token) {
                    if(!row_tokens.empty() && row_tokens.back().type == SQUARE_BLOCK)
                    {
                        row_tokens.back().value.insert(row_tokens.back().value.end(), token.value.begin(),
                                                       token.value.end());
                    } else
                    {
                        row_tokens.push_back(token);
                    }
                };
                size_t index = 0;
                valid        = true;
                while(index < first.size())
                {
                    if(first[index].type == SQUARE_BLOCK)
                    {
                        append_names(first[index++]);
                    }
                    if(index == first.size() || first[index].type != STRING)
                    {
                        valid = false;
                        break;
                    }
                    area_tokens.push_back(first[index++]);
                    if(index < first.size() && first[index].type != STRING && first[index].type != SQUARE_BLOCK)
                    {
                        if(first[index].type == CV_FUNCTION && lowcase(first[index].name()) == "repeat")
                        {
                            valid = false;
                            break;
                        }
                        row_tokens.push_back(first[index++]);
                    } else
                    {
                        row_tokens.emplace_back(IDENT, "auto");
                    }
                    if(index < first.size() && first[index].type == SQUARE_BLOCK)
                    {
                        append_names(first[index++]);
                    }
                }
                if(valid)
                {
                    valid = parse_grid_template_areas(area_tokens, template_areas) &&
                            parse_grid_track_list(row_tokens, rows) && rows.size() <= 1024;
                }
                if(valid && slash != value.end())
                {
                    const bool has_repeat = std::any_of(second.begin(), second.end(), [](const css_token& token) {
                        return token.type == CV_FUNCTION && lowcase(token.name()) == "repeat";
                    });
                    valid                 = !has_repeat && parse_grid_track_list(second, columns) && !columns.empty() &&
                                            columns.size() <= 1024;
                }
            } else if(slash != value.end())
            {
                auto parse_auto = [](const css_token_vector& tokens, grid_track_list& tracks, bool& dense) {
                    size_t index    = 0;
                    bool   has_flow = false;
                    dense           = false;
                    while(index < tokens.size())
                    {
                        const auto keyword = tokens[index].ident();
                        if(keyword == "auto-flow" && !has_flow)
                        {
                            has_flow = true;
                        } else if(keyword == "dense" && !dense)
                        {
                            dense = true;
                        } else
                        {
                            break;
                        }
                        ++index;
                    }
                    if(!has_flow)
                    {
                        return false;
                    }
                    if(index == tokens.size())
                    {
                        return true;
                    }
                    css_token_vector sizes(tokens.begin() + static_cast<ptrdiff_t>(index), tokens.end());
                    if(std::any_of(sizes.begin(), sizes.end(), [](const css_token& token) {
                           return token.type == SQUARE_BLOCK ||
                                  (token.type == CV_FUNCTION && lowcase(token.name()) == "repeat");
                       }))
                    {
                        return false;
                    }
                    return parse_grid_track_list(sizes, tracks) && !tracks.empty();
                };
                bool dense = false;
                if(name == _grid_ && parse_auto(first, auto_rows, dense))
                {
                    valid = parse_grid_track_list(second, columns) && columns.size() <= 1024;
                    flow  = dense ? grid_auto_flow_row_dense : grid_auto_flow_row;
                } else if(name == _grid_ && parse_auto(second, auto_columns, dense))
                {
                    valid = parse_grid_track_list(first, rows) && rows.size() <= 1024;
                    flow  = dense ? grid_auto_flow_column_dense : grid_auto_flow_column;
                } else
                {
                    valid = parse_grid_track_list(first, rows) && rows.size() <= 1024 &&
                            parse_grid_track_list(second, columns) && columns.size() <= 1024;
                }
            }
        }
        if(valid)
        {
            add_parsed_property(_grid_template_rows_, property_value(rows, important));
            add_parsed_property(_grid_template_columns_, property_value(columns, important));
            add_parsed_property(_grid_template_areas_, property_value(template_areas, important));
            if(name == _grid_)
            {
                add_parsed_property(_grid_auto_rows_, property_value(auto_rows, important));
                add_parsed_property(_grid_auto_columns_, property_value(auto_columns, important));
                add_parsed_property(_grid_auto_flow_, property_value(static_cast<int>(flow), important));
            }
        }
    }

    // https://developer.mozilla.org/en-US/docs/Web/CSS/flex
    // https://drafts.csswg.org/css-flexbox/#flex-property
    // flex = none | [ <'flex-grow'> <'flex-shrink'>? || <'flex-basis'> ]
    void style::parse_flex(const css_token_vector& tokens, bool important)
    {
        auto n = tokens.size();
        if(n > 3)
        {
            return;
        }

        const auto& a = at(tokens, 0);
        const auto& b = at(tokens, 1);
        const auto& c = at(tokens, 2);

        struct flex
        {
            float      m_grow   = 1; // flex-grow is set to 1 when omitted
            float      m_shrink = 1;
            css_length m_basis{0, css_units_percentage}; // flex-basis is set to 0% when omitted

            bool grow(const css_token& tok)
            {
                if(tok.type != NUMBER || tok.n.number < 0)
                {
                    return false;
                }
                m_grow = tok.n.number;
                return true;
            }
            bool shrink(const css_token& tok)
            {
                if(tok.type != NUMBER || tok.n.number < 0)
                {
                    return false;
                }
                m_shrink = tok.n.number;
                return true;
            }
            // unitless_zero_allowed enforces the rule "A unitless zero that is not already preceded by two flex factors
            // must be interpreted as a flex factor."
            bool basis(const css_token& tok, bool unitless_zero_allowed = false)
            {
                if(!unitless_zero_allowed && tok.type == NUMBER && pixel_t(tok.n.number) == 0_px)
                {
                    return false;
                }
                return m_basis.from_token(tok, f_length_percentage | f_positive, flex_basis_strings);
            }
        };
        flex flex;

        if(n == 1)
        {
            string_id ident = _id(a.ident());
            if(is_one_of(ident, _initial_, _auto_, _none_))
            {
                css_length _auto = css_length::predef_value(flex_basis_auto);

                switch(ident)
                {
                case _initial_:
                    flex = {0, 1, _auto};
                    break;
                case _auto_:
                    flex = {1, 1, _auto};
                    break; // can be handled by else
                case _none_:
                    flex = {0, 0, _auto};
                    break;
                default:;
                }
            } else
            {
                bool ok = flex.grow(a) || flex.basis(a);
                if(!ok)
                {
                    return;
                }
            }
        } else if(n == 2)
        {
            // <number> <number>
            // <number> <basis>
            // <basis> <number>
            bool ok = (flex.grow(a) && (flex.shrink(b) || flex.basis(b))) || (flex.basis(a) && flex.grow(b));

            if(!ok)
            {
                return;
            }
        } else // n == 3
        {
            // <number> <number> <basis>
            // <basis> <number> <number>
            bool ok = (flex.grow(a) && flex.shrink(b) && flex.basis(c, true)) ||
                      (flex.basis(a) && flex.grow(b) && flex.shrink(c));

            if(!ok)
            {
                return;
            }
        }

        add_parsed_property(_flex_grow_, property_value(flex.m_grow, important));
        add_parsed_property(_flex_shrink_, property_value(flex.m_shrink, important));
        add_parsed_property(_flex_basis_, property_value(flex.m_basis, important));
    }

    // flex-flow = <'flex-direction'> || <'flex-wrap'>
    void style::parse_flex_flow(const css_token_vector& tokens, bool important)
    {
        // initial values:  https://developer.mozilla.org/en-US/docs/Web/CSS/flex-flow#formal_definition
        int flex_direction = flex_direction_row;
        int flex_wrap      = flex_wrap_nowrap;

        bool direction_found = false;
        bool wrap_found      = false;

        for(const auto& token : tokens)
        {
            if(!direction_found && parse_keyword(token, flex_direction, flex_direction_strings))
            {
                direction_found = true;
            } else if(!wrap_found && parse_keyword(token, flex_wrap, flex_wrap_strings))
            {
                wrap_found = true;
            } else
            {
                return;
            }
        }

        add_parsed_property(_flex_direction_, property_value(flex_direction, important));
        add_parsed_property(_flex_wrap_, property_value(flex_wrap, important));
    }

    // https://www.w3.org/TR/css-align/#align-content-property
    // value = normal | <baseline-position> | <content-distribution> | <overflow-position>? <content-position>
    // https://www.w3.org/TR/css-align/#justify-content-property
    // value = normal | <content-distribution> | <overflow-position>? [ <content-position> | left | right ]
    // <content-position> = center | start | end | flex-start | flex-end
    void style::parse_align_content(string_id name, const css_token_vector& tokens, bool important)
    {
        const auto n = tokens.size();
        if(n == 0 || n > 2 || tokens[0].type != IDENT || (n == 2 && tokens[1].type != IDENT))
        {
            return;
        }

        if(n == 1)
        {
            if(auto index = m_valid_values.at(name).value_index(tokens[0].ident()); index.has_value())
            {
                add_parsed_property(name, property_value(*index, important));
            }
            return;
        }

        const std::string overflow = tokens[0].ident();
        if(!is_one_of(overflow, "safe", "unsafe"))
        {
            return;
        }

        const std::string position    = tokens[1].ident();
        const bool        is_position = is_one_of(position, "center", "start", "end", "flex-start", "flex-end") ||
                                        (name == _justify_content_ && is_one_of(position, "left", "right"));
        const auto        index       = m_valid_values.at(name).value_index(position);
        if(!is_position || !index.has_value())
        {
            return;
        }

        const int flag = overflow == "safe" ? (name == _justify_content_ ? static_cast<int>(flex_justify_content_safe)
                                                                         : static_cast<int>(flex_align_content_safe))
                                            : (name == _justify_content_ ? static_cast<int>(flex_justify_content_unsafe)
                                                                         : static_cast<int>(flex_align_content_unsafe));
        add_parsed_property(name, property_value(static_cast<int>(*index) | flag, important));
    }

    // https://www.w3.org/TR/css-align/#align-self-property
    // value = auto | normal | stretch |  [ [first | last]? && baseline ]  |  [safe | unsafe]? <self-position>
    // <self-position> = center | start | end | self-start | self-end | flex-start | flex-end
    // https://www.w3.org/TR/css-align/#align-items-property
    // same as align-self, except auto is not allowed
    void style::parse_align_self(string_id name, const css_token_vector& tokens, bool important)
    {
        auto n = tokens.size();
        if(n > 2)
        {
            return;
        }
        if(tokens[0].type != IDENT || (n == 2 && tokens[1].type != IDENT))
        {
            return;
        }

        std::string a = tokens[0].ident();

        if(name == _align_items_ && a == "auto")
        {
            return;
        }

        if(n == 1)
        {
            auto idx = css_values(flex_align_items_strings).value_index(a);
            if(idx.has_value())
            {
                add_parsed_property(name, property_value(*idx, important));
            }
            return;
        }

        // Otherwise: n == 2

        std::string b = tokens[1].ident();

        if(a == "baseline")
        {
            std::swap(a, b);
        }
        if(b == "baseline" && is_one_of(a, "first", "last"))
        {
            int idx = flex_align_items_baseline | (a == "first" ? flex_align_items_first : flex_align_items_last);
            add_parsed_property(name, property_value(idx, important));
            return;
        }

        // <overflow-position> <self-position>
        auto idx = css_values(self_position_strings).value_index(b);
        if(idx.has_value() && is_one_of(a, "safe", "unsafe"))
        {
            int value = *idx | (a == "safe" ? flex_align_items_safe : flex_align_items_unsafe);
            add_parsed_property(name, property_value(value, important));
        }
    }

    std::vector<string_id> style::ordered_property_names() const
    {
        std::vector<std::pair<std::uint32_t, string_id>> ordered;
        ordered.reserve(m_properties.size());
        for(const auto& property : m_properties)
        {
            ordered.emplace_back(property.second.m_order, property.first);
        }
        std::sort(ordered.begin(), ordered.end(), [](const auto& a, const auto& b) { return a.first < b.first; });

        std::vector<string_id> names;
        names.reserve(ordered.size());
        for(const auto& item : ordered)
        {
            names.push_back(item.second);
        }
        return names;
    }

    // https://drafts.csswg.org/css-cascade-5/#cascade-sort
    // Returns true when declaration a wins over declaration b. When both declarations have the same scope and
    // layer, a is expected to have the later declaration order.
    static bool cascade_wins(const property_value& a, const property_value& b)
    {
        if(a.m_important != b.m_important)
        {
            return a.m_important;
        }
        if(a.m_cascade_scope != b.m_cascade_scope)
        {
            return a.m_cascade_scope > b.m_cascade_scope;
        }
        if(a.m_cascade_rank != b.m_cascade_rank)
        {
            // Later layers win for normal declarations, earlier layers win for !important declarations.
            return a.m_important ? a.m_cascade_rank < b.m_cascade_rank : a.m_cascade_rank > b.m_cascade_rank;
        }
        return a.m_order >= b.m_order;
    }

    void style::add_parsed_property(string_id name, const property_value& propval)
    {
        property_value value    = propval;
        value.m_order           = ++m_next_order;
        m_has_logical_inline    = m_has_logical_inline || is_logical_inline_property(name);
        m_has_var_properties    = m_has_var_properties || value.m_has_var;
        m_has_background_layers = m_has_background_layers || is_background_layer_property(name);
        m_has_mask_layers       = m_has_mask_layers || is_mask_layer_property(name);
        value.m_cascade_scope   = m_cascade_scope;
        value.m_cascade_rank    = m_cascade_rank;

        auto prop = m_properties.find(name);
        if(prop != m_properties.end())
        {
            if(cascade_wins(value, prop->second))
            {
                prop->second = value;
            }
        } else
        {
            m_properties[name] = value;
        }
    }

    void style::remove_property(string_id name, bool important)
    {
        auto prop = m_properties.find(name);
        if(prop != m_properties.end())
        {
            if(!prop->second.m_important || (important && prop->second.m_important))
            {
                m_properties.erase(prop);
            }
        }
    }

    void style::combine(const style& src)
    {
        combine(src, nullptr);
    }

    void style::combine(const style& src, const std::function<bool(string_id)>& keep)
    {
        // The declarations are added as if they were declared by src, so they keep src's origin scope and
        // cascade layer instead of the ones of the style they are combined into.
        const std::uint32_t scope = m_cascade_scope;
        const std::uint32_t rank  = m_cascade_rank;
        m_cascade_scope           = src.m_cascade_scope;
        m_cascade_rank            = src.m_cascade_rank;
        // Copy in declaration order so shorthands and longhands keep their cascade order.
        if(!src.m_properties.empty())
        {
            if(src.m_properties.size() == 1)
            {
                const auto& entry = *src.m_properties.begin();
                if(!keep || keep(entry.first))
                {
                    add_parsed_property(entry.first, entry.second);
                }
            } else
            {
                using property_entry = props_map::value_type;
                std::vector<const property_entry*> entries;
                entries.reserve(src.m_properties.size());
                for(const auto& property : src.m_properties)
                {
                    entries.push_back(&property);
                }
                std::sort(entries.begin(), entries.end(), [](const property_entry* a, const property_entry* b) {
                    return a->second.m_order < b->second.m_order;
                });
                for(const property_entry* entry : entries)
                {
                    if(keep && !keep(entry->first))
                    {
                        continue;
                    }
                    add_parsed_property(entry->first, entry->second);
                }
            }
        }
        m_cascade_scope = scope;
        m_cascade_rank  = rank;
    }

    bool is_selection_property(string_id name)
    {
        return is_one_of(name, _color_, _background_color_, _text_decoration_line_, _text_decoration_style_,
                         _text_decoration_thickness_, _text_decoration_color_);
    }

    const property_value* style::find_property(string_id name) const
    {
        return find_property(name, css_direction_ltr);
    }

    const property_value* style::find_property(string_id name, css_direction direction) const
    {
        if(!m_has_logical_inline)
        {
            auto it = m_properties.find(name);
            return it != m_properties.end() ? &it->second : nullptr;
        }
        auto       it      = m_properties.find(name);
        const auto logical = m_properties.find(logical_inline_for_physical(name, direction));
        if(logical != m_properties.end() && logical != it &&
           (it == m_properties.end() || cascade_wins(logical->second, it->second)))
        {
            return &logical->second;
        }
        if(it != m_properties.end())
        {
            return &it->second;
        }
        return nullptr;
    }

    const property_value& style::get_property(string_id name) const
    {
        if(const property_value* value = find_property(name))
        {
            return *value;
        }
        static property_value dummy;
        return dummy;
    }

    // var( <custom-property-name> , <declaration-value>? )
    bool check_var_syntax(const css_token_vector& args)
    {
        if(args.empty())
        {
            return false;
        }

        std::string name = args[0].ident();
        if(name.substr(0, 2) != "--" || name.size() <= 2)
        {
            return false;
        }

        if(args.size() > 1 && args[1].ch != ',')
        {
            return false;
        }
        if(args.size() > 2 && !is_declaration_value(args, 2))
        {
            return false;
        }

        return true;
    }

    // https://drafts.csswg.org/css-variables/#using-variables
    // var( <custom-property-name> , <declaration-value>? )
    // The active dependency path detects cycles without rejecting repeated
    // references to the same variable in independent calculation operands.
    bool subst_var(css_token_vector& tokens, const html_tag* el, std::set<string_id>& used_vars)
    {
        for(int i = 0; i < static_cast<int>(tokens.size()); i++)
        {
            auto& tok = tokens[i];
            if(tok.type == CV_FUNCTION && lowcase(tok.name()) == "var")
            {
                auto args = tok.value; // copy is intentional
                remove_whitespace(args);
                if(!check_var_syntax(args))
                {
                    return false;
                }

                auto name = _id(args[0].name());
                if(name in used_vars)
                {
                    return false;
                }
                css_token_vector value;
                bool             available = el->get_custom_property(name, value);
                if(available)
                {
                    used_vars.insert(name);
                    available = subst_var(value, el, used_vars);
                    used_vars.erase(name);
                }
                if(!available)
                {
                    if(args.size() == 1)
                    {
                        return false; // default value not provided
                    }
                    remove(args, 0, 2);
                    value = std::move(args);
                    if(!subst_var(value, el, used_vars))
                    {
                        return false;
                    }
                }
                remove(tokens, i);
                insert(tokens, i, value);
                i += static_cast<int>(value.size()) - 1;
                continue;
            }
            if(tok.is_component_value() && !subst_var(tok.value, el, used_vars))
            {
                return false;
            }
        }
        return true;
    }

    bool subst_vars_(string_id name, css_token_vector& tokens, const html_tag* el)
    {
        std::set<string_id> used_vars = {name};
        return subst_var(tokens, el, used_vars);
    }

    void style::subst_vars(const html_tag* el)
    {
        if(!m_has_var_properties)
        {
            return;
        }
        std::vector<string_id> var_names;
        var_names.reserve(m_properties.size());
        for(const auto& property : m_properties)
        {
            if(property.second.m_has_var)
            {
                var_names.push_back(property.first);
            }
        }

        // Merges one resolved declaration. Values keep the cascade order they were declared with,
        // so a shorthand expanded here cannot override a later longhand (for example
        // `border: var(...) solid` must not override a later `border-color`). The resolved value also keeps the
        // origin scope and cascade layer of the declaration it replaces.
        const auto merge = [this](string_id name, property_value value, const property_value& pending) {
            value.m_order         = pending.m_order;
            value.m_cascade_scope = pending.m_cascade_scope;
            value.m_cascade_rank  = pending.m_cascade_rank;

            m_has_logical_inline    = m_has_logical_inline || is_logical_inline_property(name);
            m_has_background_layers = m_has_background_layers || is_background_layer_property(name);
            m_has_mask_layers       = m_has_mask_layers || is_mask_layer_property(name);

            auto prop = m_properties.find(name);
            if(prop == m_properties.end())
            {
                m_properties[name] = std::move(value);
                return;
            }
            if(cascade_wins(value, prop->second))
            {
                prop->second = std::move(value);
            }
        };

        for(const auto& name : var_names)
        {
            auto prop = m_properties.find(name);
            if(prop == m_properties.end() || !prop->second.m_has_var)
            {
                continue;
            }

            property_value pending = prop->second;
            auto&          value   = pending.get<css_token_vector>();

            if(!subst_vars_(name, value, el))
            {
                merge(name, property_value(invalid(), pending.m_important), pending);
                continue;
            }
            if(pending.m_var_shorthand)
            {
                style expanded;
                expanded.add_property(*pending.m_var_shorthand, value, "", pending.m_important,
                                      el->get_document()->container());
                auto parsed = expanded.get_property(name);
                if(parsed.m_has_var || parsed.is<invalid>())
                {
                    parsed = property_value(invalid(), pending.m_important);
                }
                merge(name, parsed, pending);
                continue;
            }

            style resolved;
            resolved.add_property(name, value, "", pending.m_important, el->get_document()->container());
            if(!resolved.m_properties.count(name) && !resolved.m_properties.empty())
            {
                // Shorthands such as margin are stored as their longhands. Keep every longhand at
                // the shorthand's declaration order.
                m_properties.erase(name);
                for(const auto& longhand : resolved.ordered_property_names())
                {
                    merge(longhand, resolved.get_property(longhand), pending);
                }
                continue;
            }
            auto parsed = resolved.get_property(name);
            if(parsed.is<invalid>() || parsed.m_has_var)
            {
                parsed = property_value(invalid(), pending.m_important);
            }
            merge(name, parsed, pending);
        }
        m_has_var_properties = false;
    }

} // namespace litehtml
