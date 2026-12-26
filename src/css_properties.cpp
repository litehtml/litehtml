#include "html.h"
#include "css_properties.h"
#include <algorithm>
#include <cmath>
#include "document.h"
#include "html_tag.h"
#include "document_container.h"
#include "types.h"
#include <cstddef>

#define offset(member) offsetof(litehtml::css_properties, member)
// #define offset(func)	[](const css_properties& css) { return css.func; }

namespace
{
    std::string aspect_ratio_to_string(const litehtml::css_aspect_ratio& value)
    {
        std::string ret;
        if(value.specified)
        {
            if(value.auto_ratio)
            {
                ret = "auto ";
            }
            ret += std::to_string(value.numerator);
            ret += '/';
            ret += std::to_string(value.denominator);
        } else
        {
            ret = "auto";
        }
        return ret;
    }
} // namespace

void litehtml::css_properties::compute(const html_tag* el, const document::ptr& doc)
{
    m_direction =
        static_cast<css_direction>(el->get_property<int>(_direction_, true, css_direction_ltr, offset(m_direction)));
    m_color = el->get_property<web_color>(_color_, true, web_color::black, offset(m_color));
    m_fill  = el->get_property<svg_paint>(_fill_, true, svg_paint(), offset(m_fill));

    m_el_position = static_cast<element_position>(
        el->get_property<int>(_position_, false, element_position_static, offset(m_el_position)));
    m_display = static_cast<style_display>(el->get_property<int>(_display_, false, display_inline, offset(m_display)));
    m_visibility =
        static_cast<visibility>(el->get_property<int>(_visibility_, true, visibility_visible, offset(m_visibility)));
    m_pointer_events = static_cast<pointer_events>(
        el->get_property<int>(_pointer_events_, true, pointer_events_auto, offset(m_pointer_events)));
    m_float = static_cast<element_float>(el->get_property<int>(_float_, false, float_none, offset(m_float)));
    m_clear = static_cast<element_clear>(el->get_property<int>(_clear_, false, clear_none, offset(m_clear)));
    m_appearance =
        static_cast<appearance>(el->get_property<int>(_appearance_, false, appearance_auto, offset(m_appearance)));
    m_box_sizing = static_cast<box_sizing>(
        el->get_property<int>(_box_sizing_, false, box_sizing_content_box, offset(m_box_sizing)));
    const auto overflow_x =
        static_cast<overflow>(el->get_property<int>(_overflow_x_, false, overflow_visible, offset(m_overflow_x)));
    const auto overflow_y =
        static_cast<overflow>(el->get_property<int>(_overflow_y_, false, overflow_visible, offset(m_overflow_y)));
    const auto compute_overflow = [](overflow value, overflow other) {
        // A clip axis stays non-scrollable even when the other axis scrolls.
        return value == overflow_visible && is_scrollable_overflow(other) ? overflow_auto : value;
    };
    m_overflow_x = compute_overflow(overflow_x, overflow_y);
    m_overflow_y = compute_overflow(overflow_y, overflow_x);
    m_text_align =
        static_cast<text_align>(el->get_property<int>(_text_align_, true, text_align_start, offset(m_text_align)));
    m_text_overflow = static_cast<text_overflow>(
        el->get_property<int>(_text_overflow_, false, text_overflow_clip, offset(m_text_overflow)));
    m_vertical_align = static_cast<vertical_align>(
        el->get_property<int>(_vertical_align_, false, va_baseline, offset(m_vertical_align)));
    m_text_transform = static_cast<text_transform>(
        el->get_property<int>(_text_transform_, true, text_transform_none, offset(m_text_transform)));
    m_white_space =
        static_cast<white_space>(el->get_property<int>(_white_space_, true, white_space_normal, offset(m_white_space)));
    m_overflow_wrap = static_cast<overflow_wrap>(
        el->get_property<int>(_overflow_wrap_, true, overflow_wrap_normal, offset(m_overflow_wrap)));
    m_word_break =
        static_cast<word_break>(el->get_property<int>(_word_break_, true, word_break_normal, offset(m_word_break)));
    m_caption_side = static_cast<caption_side>(
        el->get_property<int>(_caption_side_, true, caption_side_top, offset(m_caption_side)));
    m_mix_blend_mode = static_cast<mix_blend_mode>(
        el->get_property<int>(_mix_blend_mode_, false, mix_blend_mode_normal, offset(m_mix_blend_mode)));
    m_container_type = static_cast<container_type>(
        el->get_property<int>(_container_type_, false, container_type_normal, offset(m_container_type)));

    // Buttons and fieldsets are blockified per the HTML rendering standard.
    if(is_one_of(el->tag(), _button_, _fieldset_) && !is_one_of(m_display, display_none, display_contents, display_flex,
                                                                display_inline_flex, display_grid, display_inline_grid))
    {
        m_display = is_one_of(m_display, display_inline, display_inline_block, display_inline_table)
                        ? display_inline_block
                        : display_block;
    }

    if(m_display == display_contents)
    {
        if(el->is_root())
        {
            m_display = display_block;
        } else if(el->is_replaced() ||
                  is_one_of(el->tag(), _br_, _wbr_, _meter_, _progress_, _canvas_, _embed_, _object_, _audio_, _iframe_,
                            _img_, _video_, _frame_, _frameset_, _input_, _textarea_, _select_, _svg_))
        {
            m_display = display_none;
        }
    }

    m_display_before_blockification = m_display;

    // https://www.w3.org/TR/CSS22/visuren.html#dis-pos-flo
    if(m_display == display_none)
    {
        // 1. If 'display' has the value 'none', then 'position' and 'float' do not apply. In this case, the element
        //    generates no box.
        m_float = float_none;
    } else
    {
        // 2. Otherwise, if 'position' has the value 'absolute' or 'fixed', the box is absolutely positioned,
        //    the computed value of 'float' is 'none', and display is set according to the table below.
        //    The position of the box will be determined by the 'top', 'right', 'bottom' and 'left' properties
        //    and the box's containing block.
        if(m_el_position == element_position_absolute || m_el_position == element_position_fixed)
        {
            m_float = float_none;

            if(m_display == display_inline_table)
            {
                m_display = display_table;
            } else if(m_display == display_inline_flex)
            {
                m_display = display_flex;
            } else if(m_display == display_inline_grid)
            {
                m_display = display_grid;
            } else if(m_display == display_inline || m_display == display_table_row_group ||
                      m_display == display_table_column || m_display == display_table_column_group ||
                      m_display == display_table_header_group || m_display == display_table_footer_group ||
                      m_display == display_table_row || m_display == display_table_cell ||
                      m_display == display_table_caption || m_display == display_inline_block)
            {
                m_display = display_block;
            }
        } else if(m_float != float_none)
        {
            // 3. Otherwise, if 'float' has a value other than 'none', the box is floated and 'display' is set
            //    according to the table below.
            if(m_display == display_inline_table)
            {
                m_display = display_table;
            } else if(m_display == display_inline || m_display == display_table_row_group ||
                      m_display == display_table_column || m_display == display_table_column_group ||
                      m_display == display_table_header_group || m_display == display_table_footer_group ||
                      m_display == display_table_row || m_display == display_table_cell ||
                      m_display == display_table_caption || m_display == display_inline_block)
            {
                m_display = display_block;
            }
        } else if(el->is_root())
        {
            // 4. Otherwise, if the element is the root element, 'display' is set according to the table below,
            //    except that it is undefined in CSS 2.2 whether a specified value of 'list-item' becomes a
            //    computed value of 'block' or 'list-item'.
            if(m_display == display_inline_table)
            {
                m_display = display_table;
            } else if(m_display == display_inline || m_display == display_table_row_group ||
                      m_display == display_table_column || m_display == display_table_column_group ||
                      m_display == display_table_header_group || m_display == display_table_footer_group ||
                      m_display == display_table_row || m_display == display_table_cell ||
                      m_display == display_table_caption || m_display == display_inline_block ||
                      m_display == display_list_item)
            {
                m_display = display_block;
            }
        } else if(el->is_replaced() && m_display == display_inline)
        {
            m_display = display_inline_block;
        }
    }
    // 5. Otherwise, the remaining 'display' property values apply as specified.

    if(m_display == display_inline_grid &&
       (m_float != float_none || is_one_of(m_el_position, element_position_absolute, element_position_fixed) ||
        el->is_root()))
    {
        m_display = display_grid;
    }
    if(auto parent = el->layout_parent())
    {
        if(is_one_of(parent->css().get_display(), display_grid, display_inline_grid))
        {
            m_float = float_none;
            if(m_display == display_inline || m_display == display_inline_block)
            {
                m_display = display_block;
            } else if(m_display == display_inline_table)
            {
                m_display = display_table;
            } else if(m_display == display_inline_flex)
            {
                m_display = display_flex;
            } else if(m_display == display_inline_grid)
            {
                m_display = display_grid;
            }
        }
    }
    compute_font(el, doc);
    pixel_t font_size = get_font_size();

    // Overlay scrollbar styles. scrollbar-color is inherited per spec; the widths are inherited so
    // that the html-level defaults of the master stylesheet propagate to every element.
    m_scrollbar_colors =
        el->get_property<scrollbar_colors>(_scrollbar_color_, true, scrollbar_colors(), offset(m_scrollbar_colors));
    if(m_scrollbar_colors.auto_colors)
    {
        // scrollbar-color: auto uses the container default colors.
        m_scrollbar_colors.thumb      = web_color(0x7f, 0x7f, 0x7f);
        m_scrollbar_colors.track      = web_color(0xc0, 0xc0, 0xc0);
        m_scrollbar_colors.auto_colors = false;
    }
    if(m_scrollbar_colors.thumb.is_current_color)
    {
        m_scrollbar_colors.thumb = m_color;
    }
    if(m_scrollbar_colors.track.is_current_color)
    {
        m_scrollbar_colors.track = m_color;
    }
    m_scrollbar_thin_width = el->get_property<css_length>(__litehtml_thin_width_, true, css_length(4, css_units_px),
                                                          offset(m_scrollbar_thin_width));
    m_scrollbar_default_width = el->get_property<css_length>(
        __litehtml_default_width_, true, css_length(12, css_units_px), offset(m_scrollbar_default_width));
    m_scrollbar_thin_width_px    = doc->to_pixels(m_scrollbar_thin_width, m_font_metrics, font_size);
    m_scrollbar_default_width_px = doc->to_pixels(m_scrollbar_default_width, m_font_metrics, font_size);

    const css_length  _auto  = css_length::predef_value(0);
    const css_length& none   = _auto;
    const css_length& normal = _auto;

    // line-height is needed before other lengths are converted, because the lh unit refers to it.
    m_line_height.css_value =
        el->get_property<css_length>(_line_height_, true, normal, offset(m_line_height.css_value));
    if(m_line_height.css_value.is_predefined())
    {
        m_line_height.computed_value = m_font_metrics.height;
    } else if(m_line_height.css_value.units() == css_units_none)
    {
        if(m_line_height.css_value.is_expression())
        {
            const auto number = doc->to_pixels(m_line_height.css_value, m_font_metrics, m_font_metrics.font_size);
            m_line_height.css_value.set_value(number.value(), css_units_none);
        }
        m_line_height.computed_value = pixel_t(
            static_cast<float>(std::min(static_cast<double>(css_length::max_math_pixels),
                                        static_cast<double>(m_line_height.css_value.val()) * font_size.value())));
    } else
    {
        m_line_height.computed_value =
            doc->to_pixels(m_line_height.css_value, m_font_metrics, m_font_metrics.font_size);
        m_line_height.css_value = static_cast<float>(m_line_height.computed_value);
    }
    m_font_metrics.line_height = m_line_height.computed_value;

    // A length or percentage: aligned on the baseline, raised by it (the percentage is of the
    // element's own line-height, CSS 2.1 10.8.1)
    m_vertical_align_length =
        el->get_property<css_length>(_vertical_align_, false, _auto, offset(m_vertical_align_length));
    m_vertical_align_shift =
        m_vertical_align_length.is_predefined()
            ? 0_px
            : doc->to_pixels(m_vertical_align_length, m_font_metrics, m_line_height.computed_value);

    m_css_width  = el->get_property<css_length>(_width_, false, _auto, offset(m_css_width));
    m_css_height = el->get_property<css_length>(_height_, false, _auto, offset(m_css_height));

    m_css_min_width  = el->get_property<css_length>(_min_width_, false, _auto, offset(m_css_min_width));
    m_css_min_height = el->get_property<css_length>(_min_height_, false, _auto, offset(m_css_min_height));

    m_css_max_width  = el->get_property<css_length>(_max_width_, false, none, offset(m_css_max_width));
    m_css_max_height = el->get_property<css_length>(_max_height_, false, none, offset(m_css_max_height));

    doc->cvt_units(m_css_width, m_font_metrics, 0_px);
    doc->cvt_units(m_css_height, m_font_metrics, 0_px);

    doc->cvt_units(m_css_min_width, m_font_metrics, 0_px);
    doc->cvt_units(m_css_min_height, m_font_metrics, 0_px);

    doc->cvt_units(m_css_max_width, m_font_metrics, 0_px);
    doc->cvt_units(m_css_max_height, m_font_metrics, 0_px);

    m_css_margins.left   = el->get_property<css_length>(_margin_left_, false, 0.0, offset(m_css_margins.left));
    m_css_margins.right  = el->get_property<css_length>(_margin_right_, false, 0.0, offset(m_css_margins.right));
    m_css_margins.top    = el->get_property<css_length>(_margin_top_, false, 0.0, offset(m_css_margins.top));
    m_css_margins.bottom = el->get_property<css_length>(_margin_bottom_, false, 0.0, offset(m_css_margins.bottom));

    doc->cvt_units(m_css_margins.left, m_font_metrics, 0_px);
    doc->cvt_units(m_css_margins.right, m_font_metrics, 0_px);
    doc->cvt_units(m_css_margins.top, m_font_metrics, 0_px);
    doc->cvt_units(m_css_margins.bottom, m_font_metrics, 0_px);

    m_css_padding.left   = el->get_property<css_length>(_padding_left_, false, 0.0, offset(m_css_padding.left));
    m_css_padding.right  = el->get_property<css_length>(_padding_right_, false, 0.0, offset(m_css_padding.right));
    m_css_padding.top    = el->get_property<css_length>(_padding_top_, false, 0.0, offset(m_css_padding.top));
    m_css_padding.bottom = el->get_property<css_length>(_padding_bottom_, false, 0.0, offset(m_css_padding.bottom));

    doc->cvt_units(m_css_padding.left, m_font_metrics, 0_px);
    doc->cvt_units(m_css_padding.right, m_font_metrics, 0_px);
    doc->cvt_units(m_css_padding.top, m_font_metrics, 0_px);
    doc->cvt_units(m_css_padding.bottom, m_font_metrics, 0_px);

    m_css_borders.left.color =
        get_color_property(el, _border_left_color_, false, m_color, offset(m_css_borders.left.color));
    m_css_borders.right.color =
        get_color_property(el, _border_right_color_, false, m_color, offset(m_css_borders.right.color));
    m_css_borders.top.color =
        get_color_property(el, _border_top_color_, false, m_color, offset(m_css_borders.top.color));
    m_css_borders.bottom.color =
        get_color_property(el, _border_bottom_color_, false, m_color, offset(m_css_borders.bottom.color));

    m_css_borders.left.style = static_cast<border_style>(
        el->get_property<int>(_border_left_style_, false, border_style_none, offset(m_css_borders.left.style)));
    m_css_borders.right.style = static_cast<border_style>(
        el->get_property<int>(_border_right_style_, false, border_style_none, offset(m_css_borders.right.style)));
    m_css_borders.top.style = static_cast<border_style>(
        el->get_property<int>(_border_top_style_, false, border_style_none, offset(m_css_borders.top.style)));
    m_css_borders.bottom.style = static_cast<border_style>(
        el->get_property<int>(_border_bottom_style_, false, border_style_none, offset(m_css_borders.bottom.style)));

    m_css_borders.left.width   = el->get_property<css_length>(_border_left_width_, false, border_width_medium_value,
                                                              offset(m_css_borders.left.width));
    m_css_borders.right.width  = el->get_property<css_length>(_border_right_width_, false, border_width_medium_value,
                                                              offset(m_css_borders.right.width));
    m_css_borders.top.width    = el->get_property<css_length>(_border_top_width_, false, border_width_medium_value,
                                                              offset(m_css_borders.top.width));
    m_css_borders.bottom.width = el->get_property<css_length>(_border_bottom_width_, false, border_width_medium_value,
                                                              offset(m_css_borders.bottom.width));

    if(m_css_borders.left.style == border_style_none || m_css_borders.left.style == border_style_hidden)
    {
        m_css_borders.left.width = 0;
    }
    if(m_css_borders.right.style == border_style_none || m_css_borders.right.style == border_style_hidden)
    {
        m_css_borders.right.width = 0;
    }
    if(m_css_borders.top.style == border_style_none || m_css_borders.top.style == border_style_hidden)
    {
        m_css_borders.top.width = 0;
    }
    if(m_css_borders.bottom.style == border_style_none || m_css_borders.bottom.style == border_style_hidden)
    {
        m_css_borders.bottom.width = 0;
    }

    snap_border_width(m_css_borders.left.width, doc);
    snap_border_width(m_css_borders.right.width, doc);
    snap_border_width(m_css_borders.top.width, doc);
    snap_border_width(m_css_borders.bottom.width, doc);

    m_css_borders.radius.top_left_x =
        el->get_property<css_length>(_border_top_left_radius_x_, false, 0.0, offset(m_css_borders.radius.top_left_x));
    m_css_borders.radius.top_left_y =
        el->get_property<css_length>(_border_top_left_radius_y_, false, 0.0, offset(m_css_borders.radius.top_left_y));

    m_css_borders.radius.top_right_x =
        el->get_property<css_length>(_border_top_right_radius_x_, false, 0.0, offset(m_css_borders.radius.top_right_x));
    m_css_borders.radius.top_right_y =
        el->get_property<css_length>(_border_top_right_radius_y_, false, 0.0, offset(m_css_borders.radius.top_right_y));

    m_css_borders.radius.bottom_left_x = el->get_property<css_length>(_border_bottom_left_radius_x_, false, 0.0,
                                                                      offset(m_css_borders.radius.bottom_left_x));
    m_css_borders.radius.bottom_left_y = el->get_property<css_length>(_border_bottom_left_radius_y_, false, 0.0,
                                                                      offset(m_css_borders.radius.bottom_left_y));

    m_css_borders.radius.bottom_right_x = el->get_property<css_length>(_border_bottom_right_radius_x_, false, 0.0,
                                                                       offset(m_css_borders.radius.bottom_right_x));
    m_css_borders.radius.bottom_right_y = el->get_property<css_length>(_border_bottom_right_radius_y_, false, 0.0,
                                                                       offset(m_css_borders.radius.bottom_right_y));

    doc->cvt_units(m_css_borders.radius.top_left_x, m_font_metrics, 0_px);
    doc->cvt_units(m_css_borders.radius.top_left_y, m_font_metrics, 0_px);
    doc->cvt_units(m_css_borders.radius.top_right_x, m_font_metrics, 0_px);
    doc->cvt_units(m_css_borders.radius.top_right_y, m_font_metrics, 0_px);
    doc->cvt_units(m_css_borders.radius.bottom_left_x, m_font_metrics, 0_px);
    doc->cvt_units(m_css_borders.radius.bottom_left_y, m_font_metrics, 0_px);
    doc->cvt_units(m_css_borders.radius.bottom_right_x, m_font_metrics, 0_px);
    doc->cvt_units(m_css_borders.radius.bottom_right_y, m_font_metrics, 0_px);

    // https://drafts.csswg.org/css-ui/#outline
    // The outline is painted outside the border box and is not part of the box model, so it does not
    // participate in layout or in the document (scrollable) size.
    m_outline.color = get_color_property(el, _outline_color_, false, m_color, offset(m_outline.color));
    m_outline.style = static_cast<border_style>(
        el->get_property<int>(_outline_style_, false, border_style_none, offset(m_outline.style)));
    m_outline.width =
        el->get_property<css_length>(_outline_width_, false, border_width_medium_value, offset(m_outline.width));

    // The computed value of outline-width is zero when the outline is not drawn.
    if(m_outline.style == border_style_none || m_outline.style == border_style_hidden)
    {
        m_outline.width = 0;
    }
    snap_border_width(m_outline.width, doc);

    m_outline_offset = el->get_property<css_length>(_outline_offset_, false, 0, offset(m_outline_offset));
    doc->cvt_units(m_outline_offset, m_font_metrics, 0_px);

    m_border_collapse = static_cast<border_collapse>(
        el->get_property<int>(_border_collapse_, true, border_collapse_separate, offset(m_border_collapse)));
    m_table_layout = static_cast<table_layout>(
        el->get_property<int>(_table_layout_, false, table_layout_auto, offset(m_table_layout)));
    m_empty_cells =
        static_cast<empty_cells>(el->get_property<int>(_empty_cells_, true, empty_cells_show, offset(m_empty_cells)));

    m_css_border_spacing_x =
        el->get_property<css_length>(__litehtml_border_spacing_x_, true, 0, offset(m_css_border_spacing_x));
    m_css_border_spacing_y =
        el->get_property<css_length>(__litehtml_border_spacing_y_, true, 0, offset(m_css_border_spacing_y));

    doc->cvt_units(m_css_border_spacing_x, m_font_metrics, 0_px);
    doc->cvt_units(m_css_border_spacing_y, m_font_metrics, 0_px);

    m_css_offsets.left   = el->get_property<css_length>(_left_, false, _auto, offset(m_css_offsets.left));
    m_css_offsets.right  = el->get_property<css_length>(_right_, false, _auto, offset(m_css_offsets.right));
    m_css_offsets.top    = el->get_property<css_length>(_top_, false, _auto, offset(m_css_offsets.top));
    m_css_offsets.bottom = el->get_property<css_length>(_bottom_, false, _auto, offset(m_css_offsets.bottom));

    doc->cvt_units(m_css_offsets.left, m_font_metrics, 0_px);
    doc->cvt_units(m_css_offsets.right, m_font_metrics, 0_px);
    doc->cvt_units(m_css_offsets.top, m_font_metrics, 0_px);
    doc->cvt_units(m_css_offsets.bottom, m_font_metrics, 0_px);

    m_z_index =
        el->get_property<std::optional<int>>(_z_index_, false, std::optional<int>{}, offset(m_z_index));
    // The computed value of opacity is clamped to [0, 1]. https://drafts.csswg.org/css-color-4/#propdef-opacity
    m_opacity   = std::clamp(el->get_property<float>(_opacity_, false, 1.0f, offset(m_opacity)), 0.0f, 1.0f);
    m_transform = el->get_property<transform_vector>(_transform_, false, {}, offset(m_transform));
    for(auto& op : m_transform)
    {
        if(op.type == transform_translate)
        {
            doc->cvt_units(op.tx, m_font_metrics, 0_px);
            doc->cvt_units(op.ty, m_font_metrics, 0_px);
        }
    }
    m_transform_origin.clear();
    if(const property_value* value = el->m_style.find_property(_transform_origin_))
    {
        if(value->is<length_vector>())
        {
            m_transform_origin = value->get<length_vector>();
        } else if(value->is<inherit>())
        {
            if(const auto parent = el->parent())
            {
                m_transform_origin = parent->css().get_transform_origin();
            }
        }
    }
    for(auto& length : m_transform_origin)
    {
        doc->cvt_units(length, m_font_metrics, 0_px);
    }
    m_text_shadows = el->get_property<text_shadow_vector>(_text_shadow_, true, {}, offset(m_text_shadows));
    for(auto& ts : m_text_shadows)
    {
        doc->cvt_units(ts.x, m_font_metrics, 0_px);
        doc->cvt_units(ts.y, m_font_metrics, 0_px);
        doc->cvt_units(ts.blur, m_font_metrics, 0_px);
    }
    m_content = el->get_property<std::string>(_content_, false, "", offset(m_content));
    m_cursor  = el->get_property<std::string>(_cursor_, true, "auto", offset(m_cursor));

    m_css_text_indent = el->get_property<css_length>(_text_indent_, true, 0, offset(m_css_text_indent));
    doc->cvt_units(m_css_text_indent, m_font_metrics, 0_px);

    m_list_style_type = static_cast<list_style_type>(
        el->get_property<int>(_list_style_type_, true, list_style_type_disc, offset(m_list_style_type)));
    m_list_style_position = static_cast<list_style_position>(
        el->get_property<int>(_list_style_position_, true, list_style_position_outside, offset(m_list_style_position)));

    m_list_style_image = el->get_property<std::string>(_list_style_image_, true, "", offset(m_list_style_image));
    m_list_style_image_id.reset();
    if(!m_list_style_image.empty())
    {
        m_list_style_image_baseurl =
            el->get_property<std::string>(_list_style_image_baseurl_, true, "", offset(m_list_style_image_baseurl));
        m_list_style_image_id = doc->container()->load_image(m_list_style_image, m_list_style_image_baseurl, true);
    }

    m_order = el->get_property<int>(_order_, false, 0, offset(m_order));

    // https://drafts.csswg.org/css-multicol-1/
    m_column_count = std::max(0, el->get_property<int>(_column_count_, false, 0, offset(m_column_count)));
    m_column_width = el->get_property<css_length>(_column_width_, false, _auto, offset(m_column_width));
    doc->cvt_units(m_column_width, m_font_metrics, 0_px);
    // The used column width is clamped to a minimum of 1px.
    if(!m_column_width.is_predefined() && m_column_width.val() < 1)
    {
        m_column_width.set_value(1, css_units_px);
    }
    m_column_fill = static_cast<column_fill>(
        el->get_property<int>(_column_fill_, false, column_fill_balance, offset(m_column_fill)));
    m_column_span =
        static_cast<column_span>(el->get_property<int>(_column_span_, false, column_span_none, offset(m_column_span)));

    m_column_rule.color = get_color_property(el, _column_rule_color_, false, m_color, offset(m_column_rule.color));
    m_column_rule.style = static_cast<border_style>(
        el->get_property<int>(_column_rule_style_, false, border_style_none, offset(m_column_rule.style)));
    m_column_rule.width = el->get_property<css_length>(_column_rule_width_, false, border_width_medium_value,
                                                       offset(m_column_rule.width));
    // none and hidden force the used column-rule-width to zero.
    if(m_column_rule.style == border_style_none || m_column_rule.style == border_style_hidden)
    {
        m_column_rule.width = 0;
    }
    snap_border_width(m_column_rule.width, doc);

    m_box_decoration_break = static_cast<box_decoration_break>(el->get_property<int>(
        _box_decoration_break_, false, box_decoration_break_slice, offset(m_box_decoration_break)));

    m_object_fit = static_cast<object_fit>(
        el->get_property<int>(_object_fit_, false, object_fit_fill, offset(m_object_fit)));
    const length_vector empty_object_position;
    m_object_position = el->get_property<length_vector>(_object_position_, false, empty_object_position,
                                                        offset(m_object_position));
    for(auto& pos : m_object_position)
    {
        doc->cvt_units(pos, m_font_metrics, 0_px);
    }
    m_aspect_ratio =
        el->get_property<css_aspect_ratio>(_aspect_ratio_, false, css_aspect_ratio{}, offset(m_aspect_ratio));

    compute_background(el, doc);
    compute_mask(el, doc);
    compute_box_shadow(el, doc);
    compute_flex(el, doc);
    compute_grid(el, doc);
}

void litehtml::css_properties::compute_box_shadow(const html_tag* el, const document::ptr& doc)
{
    m_box_shadow_offsets = el->get_property<size_vector>(_box_shadow_offset_, false, {}, offset(m_box_shadow_offsets));
    m_box_shadow_blurs   = el->get_property<length_vector>(_box_shadow_blur_, false, {}, offset(m_box_shadow_blurs));
    m_box_shadow_spreads =
        el->get_property<length_vector>(_box_shadow_spread_, false, {}, offset(m_box_shadow_spreads));
    m_box_shadow_colors = el->get_property<color_vector>(_box_shadow_color_, false, {}, offset(m_box_shadow_colors));
    m_box_shadow_positions =
        el->get_property<int_vector>(_box_shadow_position_, false, {}, offset(m_box_shadow_positions));

    m_box_shadows.clear();

    // The longhand lists are matched by index; shorter lists repeat, as for other CSS lists.
    // Offsets are mandatory: without them the element has no shadow.
    const size_t count = m_box_shadow_offsets.size();
    for(size_t i = 0; i < count; i++)
    {
        box_shadow shadow;
        shadow.x = m_box_shadow_offsets[i].width;
        shadow.y = m_box_shadow_offsets[i].height;
        if(!m_box_shadow_blurs.empty())
        {
            shadow.blur = m_box_shadow_blurs[i % m_box_shadow_blurs.size()];
        }
        if(!m_box_shadow_spreads.empty())
        {
            shadow.spread = m_box_shadow_spreads[i % m_box_shadow_spreads.size()];
        }
        if(!m_box_shadow_colors.empty())
        {
            shadow.color = m_box_shadow_colors[i % m_box_shadow_colors.size()];
        }
        if(!m_box_shadow_positions.empty())
        {
            shadow.inset = m_box_shadow_positions[i % m_box_shadow_positions.size()] != 0;
        }

        doc->cvt_units(shadow.x, m_font_metrics, 0_px);
        doc->cvt_units(shadow.y, m_font_metrics, 0_px);
        doc->cvt_units(shadow.blur, m_font_metrics, 0_px);
        doc->cvt_units(shadow.spread, m_font_metrics, 0_px);
        if(shadow.blur.val() < 0)
        {
            shadow.blur = 0;
        }
        if(shadow.color.is_current_color)
        {
            shadow.color = m_color;
        }
        m_box_shadows.push_back(shadow);
    }
}

// used for all color properties except `color` (color:currentcolor is converted to color:inherit during parsing)
litehtml::web_color litehtml::css_properties::get_color_property(const html_tag* el, string_id name, bool inherited,
                                                                 web_color default_value, uint_ptr member_offset) const
{
    web_color color = el->get_property<web_color>(name, inherited, default_value, member_offset);
    if(color.is_current_color)
    {
        color = m_color;
    }
    return color;
}

namespace litehtml
{
    static const litehtml::pixel_t font_size_table[8][7] = {
        {9_px, 9_px,  9_px,  9_px,  11_px, 14_px, 18_px},
        {9_px, 9_px,  9_px,  10_px, 12_px, 15_px, 20_px},
        {9_px, 9_px,  9_px,  11_px, 13_px, 17_px, 22_px},
        {9_px, 9_px,  10_px, 12_px, 14_px, 18_px, 24_px},
        {9_px, 9_px,  10_px, 13_px, 16_px, 20_px, 26_px},
        {9_px, 9_px,  11_px, 14_px, 17_px, 21_px, 28_px},
        {9_px, 10_px, 12_px, 15_px, 17_px, 23_px, 30_px},
        {9_px, 10_px, 13_px, 16_px, 18_px, 24_px, 32_px}
    };
} // namespace litehtml

void litehtml::css_properties::compute_font(const html_tag* el, const document::ptr& doc)
{
    // initialize font size
    css_length sz = el->get_property<css_length>(_font_size_, true, css_length::predef_value(font_size_medium),
                                                 offset(m_font_size));

    pixel_t      parent_sz     = 0_px;
    pixel_t      doc_font_size = doc->container()->get_default_font_size();
    element::ptr el_parent     = el->parent();
    if(el_parent)
    {
        parent_sz = el_parent->css().get_font_size();
    } else
    {
        parent_sz = doc_font_size;
    }

    pixel_t font_size = parent_sz;

    if(sz.is_predefined())
    {
        int idx_in_table = round_f(doc_font_size.value() - 9);
        if(idx_in_table >= 0 && idx_in_table <= 7)
        {
            if(sz.predef() >= font_size_xx_small && sz.predef() <= font_size_xx_large)
            {
                font_size = font_size_table[idx_in_table][sz.predef()];
            } else if(sz.predef() == font_size_smaller)
            {
                font_size = parent_sz / 1.2_px;
            } else if(sz.predef() == font_size_larger)
            {
                font_size = parent_sz * 1.2_px;
            } else
            {
                font_size = parent_sz;
            }
        } else
        {
            switch(sz.predef())
            {
            case font_size_xx_small:
                font_size = doc_font_size * 3_px / 5_px;
                break;
            case font_size_x_small:
                font_size = doc_font_size * 3_px / 4_px;
                break;
            case font_size_small:
                font_size = doc_font_size * 8_px / 9_px;
                break;
            case font_size_large:
                font_size = doc_font_size * 6_px / 5_px;
                break;
            case font_size_x_large:
                font_size = doc_font_size * 3_px / 2_px;
                break;
            case font_size_xx_large:
                font_size = doc_font_size * 2_px;
                break;
            case font_size_smaller:
                font_size = parent_sz / 1.2_px;
                break;
            case font_size_larger:
                font_size = parent_sz * 1.2_px;
                break;
            default:
                font_size = parent_sz;
                break;
            }
        }
    } else
    {
        font_metrics fm;
        if(el_parent)
        {
            fm = el_parent->css().get_font_metrics();
        } else
        {
            font_description initial;
            initial.family = doc->container()->get_default_font_name();
            initial.size   = doc_font_size;
            initial.weight = 400;
            doc->get_font(initial, &fm);
        }
        // em in font-size resolves against the parent's computed size, which may differ from the rounded font metrics.
        fm.font_size = parent_sz;
        if(sz.is_expression())
        {
            sz.resolve_units([&](float value, css_units unit) {
                return !el_parent && unit == css_units_rem
                           ? (doc_font_size * value).value()
                           : doc->to_pixels(css_length(value, unit), fm, parent_sz).value();
            });
        }
        if(!el_parent && sz.units() == css_units_rem)
        {
            // rem in the root element's own font-size refers to the initial font size.
            font_size = pixel_t(doc_font_size.value() * sz.val());
        } else
        {
            font_size = doc->to_pixels(sz, fm, parent_sz);
        }
    }

    m_font_size = static_cast<float>(font_size);

    // initialize font
    m_font_family = el->get_property<std::string>(_font_family_, true, doc->container()->get_default_font_name(),
                                                  offset(m_font_family));
    m_font_weight = el->get_property<css_length>(_font_weight_, true, css_length::predef_value(font_weight_normal),
                                                 offset(m_font_weight));
    m_font_style =
        static_cast<font_style>(el->get_property<int>(_font_style_, true, font_style_normal, offset(m_font_style)));
    if(m_display == display_contents && el_parent)
    {
        m_text_decoration_line      = el_parent->css().get_text_decoration_line();
        m_text_decoration_thickness = el_parent->css().get_text_decoration_thickness();
        m_text_decoration_style     = el_parent->css().get_text_decoration_style();
        m_text_decoration_color     = el_parent->css().get_text_decoration_color();
    } else
    {
        bool propagate_decoration = !is_one_of(m_display, display_inline_block, display_inline_table,
                                               display_inline_flex, display_inline_grid) &&
                                    m_float == float_none &&
                                    !is_one_of(m_el_position, element_position_absolute, element_position_fixed);

        m_text_decoration_line = el->get_property<int>(_text_decoration_line_, propagate_decoration,
                                                       text_decoration_line_none, offset(m_text_decoration_line));

        if(propagate_decoration && el_parent)
        {
            m_text_decoration_line |= el_parent->css().get_text_decoration_line();
        }

        if(m_text_decoration_line)
        {
            m_text_decoration_thickness = el->get_property<css_length>(
                _text_decoration_thickness_, propagate_decoration,
                css_length::predef_value(text_decoration_thickness_auto), offset(m_text_decoration_thickness));
            m_text_decoration_style = static_cast<text_decoration_style>(
                el->get_property<int>(_text_decoration_style_, propagate_decoration, text_decoration_style_solid,
                                      offset(m_text_decoration_style)));
            m_text_decoration_color = get_color_property(el, _text_decoration_color_, propagate_decoration,
                                                         web_color::current_color, offset(m_text_decoration_color));
        } else
        {
            m_text_decoration_thickness = css_length::predef_value(text_decoration_thickness_auto);
            m_text_decoration_color     = web_color::current_color;
        }
    }

    // text-emphasis
    m_text_emphasis_style =
        el->get_property<std::string>(_text_emphasis_style_, true, "", offset(m_text_emphasis_style));
    m_text_emphasis_position = el->get_property<int>(_text_emphasis_position_, true, text_emphasis_position_over,
                                                     offset(m_text_emphasis_position));
    m_text_emphasis_color =
        get_color_property(el, _text_emphasis_color_, true, web_color::current_color, offset(m_text_emphasis_color));

    if(el->parent())
    {
        if(m_text_emphasis_style.empty() || m_text_emphasis_style == "initial" || m_text_emphasis_style == "unset")
        {
            m_text_emphasis_style = el->parent()->css().get_text_emphasis_style();
        }
        if(m_text_emphasis_color == web_color::current_color)
        {
            m_text_emphasis_color = el->parent()->css().get_text_emphasis_color();
        }
        m_text_emphasis_position |= el->parent()->css().get_text_emphasis_position();
    }

    if(m_font_weight.is_predefined())
    {
        switch(m_font_weight.predef())
        {
        case font_weight_bold:
            m_font_weight = 700;
            break;
        case font_weight_bolder:
            {
                const int inherited =
                    el->parent() ? static_cast<int>(el->parent()->css().m_font_weight.val()) : 400;
                if(inherited < 400)
                {
                    m_font_weight = 400;
                } else if(inherited >= 400 && inherited < 600)
                {
                    m_font_weight = 700;
                } else
                {
                    m_font_weight = 900;
                }
            }
            break;
        case font_weight_lighter:
            {
                const int inherited =
                    el->parent() ? static_cast<int>(el->parent()->css().m_font_weight.val()) : 400;
                if(inherited < 600)
                {
                    m_font_weight = 100;
                } else if(inherited >= 600 && inherited < 800)
                {
                    m_font_weight = 400;
                } else
                {
                    m_font_weight = 700;
                }
            }
            break;
        default:
            m_font_weight = 400;
            break;
        }
    }

    font_description descr;
    descr.family               = m_font_family;
    descr.size                 = font_size;
    descr.style                = m_font_style;
    descr.weight               = static_cast<int>(m_font_weight.val());
    descr.decoration_line      = m_text_decoration_line;
    descr.decoration_thickness = m_text_decoration_thickness;
    descr.decoration_style     = m_text_decoration_style;
    descr.decoration_color     = m_text_decoration_color;
    descr.emphasis_style       = m_text_emphasis_style;
    descr.emphasis_color       = m_text_emphasis_color;
    descr.emphasis_position    = m_text_emphasis_position;

    m_font_description = descr;
    if(el_parent)
    {
        const css_properties& parent_css = el_parent->css();
        if(parent_css.get_font() && parent_css.get_font_description() == descr)
        {
            m_font         = parent_css.get_font();
            m_font_metrics = parent_css.get_font_metrics();
            return;
        }
    }
    m_font = doc->get_font(descr, &m_font_metrics);
}

void litehtml::css_properties::compute_background(const html_tag* el, const document::ptr& doc)
{
    m_bg.m_color = get_color_property(el, _background_color_, false, web_color::transparent, offset(m_bg.m_color));

    if(!el->has_background_layers())
    {
        // No background layer declarations. Empty lists are treated as the initial values by
        // background::get_layer(), so there is nothing else to compute.
        m_bg.m_image.clear();
        m_bg.m_baseurl.clear();
        m_bg.m_position_x.clear();
        m_bg.m_position_y.clear();
        m_bg.m_size.clear();
        m_bg.m_attachment.clear();
        m_bg.m_repeat.clear();
        m_bg.m_clip.clear();
        m_bg.m_origin.clear();
        return;
    }

    // The clip also applies to the last (color-only) layer.
    m_bg.m_clip = el->get_property<int_vector>(_background_clip_, false, {background_box_border}, offset(m_bg.m_clip));

    m_bg.m_image   = el->get_property<std::vector<image>>(_background_image_, false, {image()}, offset(m_bg.m_image));
    m_bg.m_baseurl = el->get_property<std::string>(_background_image_baseurl_, false, "", offset(m_bg.m_baseurl));

    const css_size auto_auto(css_length::predef_value(background_size_auto),
                             css_length::predef_value(background_size_auto));
    m_bg.m_position_x = el->get_property<length_vector>(
        _background_position_x_, false, {css_length(0, css_units_percentage)}, offset(m_bg.m_position_x));
    m_bg.m_position_y = el->get_property<length_vector>(
        _background_position_y_, false, {css_length(0, css_units_percentage)}, offset(m_bg.m_position_y));
    m_bg.m_size = el->get_property<size_vector>(_background_size_, false, {auto_auto}, offset(m_bg.m_size));

    for(auto& x : m_bg.m_position_x)
    {
        doc->cvt_units(x, m_font_metrics, 0_px);
    }
    for(auto& y : m_bg.m_position_y)
    {
        doc->cvt_units(y, m_font_metrics, 0_px);
    }
    for(auto& size : m_bg.m_size)
    {
        doc->cvt_units(size.width, m_font_metrics, 0_px);
        doc->cvt_units(size.height, m_font_metrics, 0_px);
    }

    m_bg.m_attachment = el->get_property<int_vector>(_background_attachment_, false, {background_attachment_scroll},
                                                     offset(m_bg.m_attachment));
    m_bg.m_repeat =
        el->get_property<int_vector>(_background_repeat_, false, {background_repeat_repeat}, offset(m_bg.m_repeat));
    m_bg.m_origin =
        el->get_property<int_vector>(_background_origin_, false, {background_box_padding}, offset(m_bg.m_origin));

    for(auto& image : m_bg.m_image)
    {
        image.image_id.reset();
        switch(image.type)
        {

        case image::type_none:
            break;
        case image::type_url:
            if(!image.url.empty())
            {
                image.image_id = doc->container()->load_image(image.url, m_bg.m_baseurl, true);
            }
            break;
        case image::type_gradient:
            for(auto& item : image.m_gradient.m_colors)
            {
                if(item.length)
                {
                    doc->cvt_units(*item.length, m_font_metrics, 0_px);
                }
            }
            break;
        }
    }
}

void litehtml::css_properties::compute_mask(const html_tag* el, const document::ptr& doc)
{
    if(!el->has_mask_layers())
    {
        // No mask declarations. Empty lists are treated as the initial values by mask::get_layer().
        m_mask.m_image.clear();
        m_mask.m_baseurl.clear();
        m_mask.m_position_x.clear();
        m_mask.m_position_y.clear();
        m_mask.m_size.clear();
        m_mask.m_repeat.clear();
        m_mask.m_origin.clear();
        m_mask.m_clip.clear();
        m_mask.m_mode.clear();
        m_mask.m_composite.clear();
        return;
    }

    const css_size auto_auto(css_length::predef_value(background_size_auto),
                             css_length::predef_value(background_size_auto));

    m_mask.m_image      = el->get_property<std::vector<image>>(_mask_image_, false, {}, offset(m_mask.m_image));
    m_mask.m_baseurl    = el->get_property<std::string>(_mask_image_baseurl_, false, "", offset(m_mask.m_baseurl));
    m_mask.m_position_x = el->get_property<length_vector>(
        _mask_position_x_, false, {css_length(0, css_units_percentage)}, offset(m_mask.m_position_x));
    m_mask.m_position_y = el->get_property<length_vector>(
        _mask_position_y_, false, {css_length(0, css_units_percentage)}, offset(m_mask.m_position_y));
    m_mask.m_size = el->get_property<size_vector>(_mask_size_, false, {auto_auto}, offset(m_mask.m_size));
    m_mask.m_repeat =
        el->get_property<int_vector>(_mask_repeat_, false, {background_repeat_repeat}, offset(m_mask.m_repeat));
    m_mask.m_origin = el->get_property<int_vector>(_mask_origin_, false, {mask_box_border}, offset(m_mask.m_origin));
    m_mask.m_clip   = el->get_property<int_vector>(_mask_clip_, false, {mask_box_border}, offset(m_mask.m_clip));
    m_mask.m_mode   = el->get_property<int_vector>(_mask_mode_, false, {mask_mode_match_source}, offset(m_mask.m_mode));
    m_mask.m_composite =
        el->get_property<int_vector>(_mask_composite_, false, {mask_composite_add}, offset(m_mask.m_composite));

    for(auto& x : m_mask.m_position_x)
    {
        doc->cvt_units(x, m_font_metrics, 0_px);
    }
    for(auto& y : m_mask.m_position_y)
    {
        doc->cvt_units(y, m_font_metrics, 0_px);
    }
    for(auto& size : m_mask.m_size)
    {
        doc->cvt_units(size.width, m_font_metrics, 0_px);
        doc->cvt_units(size.height, m_font_metrics, 0_px);
    }

    for(auto& image : m_mask.m_image)
    {
        image.image_id.reset();
        switch(image.type)
        {
        case image::type_none:
            break;
        case image::type_url:
            if(!image.url.empty())
            {
                image.image_id = doc->container()->load_image(image.url, m_mask.m_baseurl, true);
            }
            break;
        case image::type_gradient:
            for(auto& item : image.m_gradient.m_colors)
            {
                if(item.length)
                {
                    doc->cvt_units(*item.length, m_font_metrics, 0_px);
                }
            }
            break;
        }
    }
}

void litehtml::css_properties::compute_grid(const html_tag* el, const document::ptr& doc)
{
    const grid_track_list empty_tracks;
    const grid_line       auto_line;
    m_grid_template_columns = el->get_property<grid_track_list>(_grid_template_columns_, false, empty_tracks,
                                                                offset(m_grid_template_columns));
    m_grid_template_rows =
        el->get_property<grid_track_list>(_grid_template_rows_, false, empty_tracks, offset(m_grid_template_rows));
    m_grid_template_areas = el->get_property<grid_template_areas>(_grid_template_areas_, false, grid_template_areas{},
                                                                  offset(m_grid_template_areas));
    m_grid_auto_columns =
        el->get_property<grid_track_list>(_grid_auto_columns_, false, empty_tracks, offset(m_grid_auto_columns));
    m_grid_auto_rows =
        el->get_property<grid_track_list>(_grid_auto_rows_, false, empty_tracks, offset(m_grid_auto_rows));
    m_grid_column_start =
        el->get_property<grid_line>(_grid_column_start_, false, auto_line, offset(m_grid_column_start));
    m_grid_column_end = el->get_property<grid_line>(_grid_column_end_, false, auto_line, offset(m_grid_column_end));
    m_grid_row_start  = el->get_property<grid_line>(_grid_row_start_, false, auto_line, offset(m_grid_row_start));
    m_grid_row_end    = el->get_property<grid_line>(_grid_row_end_, false, auto_line, offset(m_grid_row_end));
    m_grid_auto_flow  = static_cast<grid_auto_flow>(
        el->get_property<int>(_grid_auto_flow_, false, grid_auto_flow_row, offset(m_grid_auto_flow)));
    m_grid_justify_items = static_cast<flex_align_items>(
        el->get_property<int>(_justify_items_, false, flex_align_items_normal, offset(m_grid_justify_items)));
    m_grid_justify_self = static_cast<flex_align_items>(
        el->get_property<int>(_justify_self_, false, flex_align_items_auto, offset(m_grid_justify_self)));
    if(is_one_of(m_display, display_grid, display_inline_grid))
    {
        m_flex_align_items = static_cast<flex_align_items>(
            el->get_property<int>(_align_items_, false, flex_align_items_normal, offset(m_flex_align_items)));
        m_flex_justify_content = static_cast<flex_justify_content>(el->get_property<int>(
            _justify_content_, false, flex_justify_content_normal, offset(m_flex_justify_content)));
        m_flex_align_content   = static_cast<flex_align_content>(
            el->get_property<int>(_align_content_, false, flex_align_content_normal, offset(m_flex_align_content)));
    }
    const auto normal_gap = css_length::predef_value(0);
    m_row_gap             = el->get_property<css_length>(_row_gap_, false, normal_gap, offset(m_row_gap));
    m_column_gap          = el->get_property<css_length>(_column_gap_, false, normal_gap, offset(m_column_gap));
    doc->cvt_units(m_row_gap, m_font_metrics, 0_px);
    doc->cvt_units(m_column_gap, m_font_metrics, 0_px);

    auto convert_track = [&](grid_track_size& track) {
        if(track.min.type == grid_breadth_type::length)
        {
            doc->cvt_units(track.min.length, m_font_metrics, 0_px);
        }
        if(track.max.type == grid_breadth_type::length || track.max.type == grid_breadth_type::fit_content)
        {
            doc->cvt_units(track.max.length, m_font_metrics, 0_px);
        }
    };
    for(auto* tracks : {&m_grid_template_columns, &m_grid_template_rows, &m_grid_auto_columns, &m_grid_auto_rows})
    {
        tracks->for_each_definition(convert_track);
    }
}

void litehtml::css_properties::compute_flex(const html_tag* el, const document::ptr& doc)
{
    if(m_display == display_flex || m_display == display_inline_flex)
    {
        m_flex_direction = static_cast<flex_direction>(
            el->get_property<int>(_flex_direction_, false, flex_direction_row, offset(m_flex_direction)));
        m_flex_wrap =
            static_cast<flex_wrap>(el->get_property<int>(_flex_wrap_, false, flex_wrap_nowrap, offset(m_flex_wrap)));

        m_flex_justify_content = static_cast<flex_justify_content>(el->get_property<int>(
            _justify_content_, false, flex_justify_content_flex_start, offset(m_flex_justify_content)));
        m_flex_align_items     = static_cast<flex_align_items>(
            el->get_property<int>(_align_items_, false, flex_align_items_normal, offset(m_flex_align_items)));
        m_flex_align_content = static_cast<flex_align_content>(
            el->get_property<int>(_align_content_, false, flex_align_content_stretch, offset(m_flex_align_content)));
        if(m_flex_align_content == flex_align_content_normal)
        {
            m_flex_align_content = flex_align_content_stretch;
        }
    }
    m_flex_align_self = static_cast<flex_align_items>(
        el->get_property<int>(_align_self_, false, flex_align_items_auto, offset(m_flex_align_self)));
    auto parent = el->layout_parent();
    if(parent && (parent->css().m_display == display_flex || parent->css().m_display == display_inline_flex))
    {
        m_flex_grow   = el->get_property<float>(_flex_grow_, false, 0, offset(m_flex_grow));
        m_flex_shrink = el->get_property<float>(_flex_shrink_, false, 1, offset(m_flex_shrink));
        m_flex_basis  = el->get_property<css_length>(_flex_basis_, false, css_length::predef_value(flex_basis_auto),
                                                     offset(m_flex_basis));
        if(!m_flex_basis.is_predefined() && m_flex_basis.units() == css_units_none &&
           pixel_t(m_flex_basis.val()) != 0_px)
        {
            // flex-basis property must contain units
            m_flex_basis.predef(flex_basis_auto);
        }
        doc->cvt_units(m_flex_basis, m_font_metrics, 0_px);
        if(m_display == display_inline || m_display == display_inline_block)
        {
            m_display = display_block;
        } else if(m_display == display_inline_table)
        {
            m_display = display_table;
        } else if(m_display == display_inline_flex)
        {
            m_display = display_flex;
        } else if(m_display == display_inline_grid)
        {
            m_display = display_grid;
        }
    }
}

// https://www.w3.org/TR/css-values-4/#snap-a-length-as-a-border-width
void litehtml::css_properties::snap_border_width(css_length& width, const std::shared_ptr<document>& doc)
{
    if(width.is_predefined() || width.units() == css_units_percentage)
    {
        return;
    }

    pixel_t px = doc->to_pixels(width, m_font_metrics, 0_px);

    if(px > 0_px && px < 1_px)
    {
        px = 1_px;
    } else
    {
        px = std::floor(px.value());
    }

    width.set_value(px.value(), css_units_px);
}

std::vector<std::tuple<std::string, std::string>> litehtml::css_properties::dump_get_attrs()
{
    std::vector<std::tuple<std::string, std::string>> ret;

    ret.emplace_back("display", css_values(style_display_strings).value_by_index(m_display));
    ret.emplace_back("el_position", css_values(element_position_strings).value_by_index(m_el_position));
    ret.emplace_back("direction", css_values(css_direction_strings).value_by_index(m_direction));
    ret.emplace_back("text_align", css_values(text_align_strings).value_by_index(m_text_align));
    ret.emplace_back("font_size", m_font_size.to_string());
    ret.emplace_back("overflow-x", css_values(overflow_strings).value_by_index(m_overflow_x));
    ret.emplace_back("overflow-y", css_values(overflow_strings).value_by_index(m_overflow_y));
    ret.emplace_back("scrollbar-thumb-color", m_scrollbar_colors.thumb.to_string());
    ret.emplace_back("scrollbar-track-color", m_scrollbar_colors.track.to_string());
    ret.emplace_back("litehtml-thin-width", m_scrollbar_thin_width.to_string());
    ret.emplace_back("litehtml-default-width", m_scrollbar_default_width.to_string());
    ret.emplace_back("white_space", css_values(white_space_strings).value_by_index(m_white_space));
    ret.emplace_back("overflow-wrap", css_values(overflow_wrap_strings).value_by_index(m_overflow_wrap));
    ret.emplace_back("word-break", css_values(word_break_strings).value_by_index(m_word_break));
    ret.emplace_back("visibility", css_values(visibility_strings).value_by_index(m_visibility));
    ret.emplace_back("pointer_events", css_values(pointer_events_strings).value_by_index(m_pointer_events));
    ret.emplace_back("appearance", css_values(appearance_strings).value_by_index(m_appearance));
    ret.emplace_back("box_sizing", css_values(box_sizing_strings).value_by_index(m_box_sizing));
    ret.emplace_back("box_decoration_break",
                     css_values(box_decoration_break_strings).value_by_index(m_box_decoration_break));
    ret.emplace_back("container_type", css_values(container_type_strings).value_by_index(m_container_type));
    ret.emplace_back("z_index", m_z_index ? std::to_string(*m_z_index) : "auto");
    ret.emplace_back("opacity", std::to_string(m_opacity));
    ret.emplace_back("fill", m_fill.to_string());
    ret.emplace_back("vertical_align", css_values(vertical_align_strings).value_by_index(m_vertical_align));
    ret.emplace_back("float", css_values(element_float_strings).value_by_index(m_float));
    ret.emplace_back("clear", css_values(element_clear_strings).value_by_index(m_clear));
    ret.emplace_back("margins", m_css_margins.to_string());
    ret.emplace_back("padding", m_css_padding.to_string());
    ret.emplace_back("borders", m_css_borders.to_string());
    ret.emplace_back("outline", m_outline.to_string());
    ret.emplace_back("outline_offset", m_outline_offset.to_string());
    ret.emplace_back("width", m_css_width.to_string());
    ret.emplace_back("height", m_css_height.to_string());
    ret.emplace_back("min_width", m_css_min_width.to_string());
    ret.emplace_back("min_height", m_css_min_width.to_string());
    ret.emplace_back("max_width", m_css_max_width.to_string());
    ret.emplace_back("max_height", m_css_max_width.to_string());
    ret.emplace_back("aspect_ratio", aspect_ratio_to_string(m_aspect_ratio));
    ret.emplace_back("offsets", m_css_offsets.to_string());
    ret.emplace_back("text_indent", m_css_text_indent.to_string());
    ret.emplace_back("line_height", std::to_string(m_line_height.computed_value.value()));
    ret.emplace_back("list_style_type", css_values(list_style_type_strings).value_by_index(m_list_style_type));
    ret.emplace_back("list_style_position",
                     css_values(list_style_position_strings).value_by_index(m_list_style_position));
    ret.emplace_back("border_spacing_x", m_css_border_spacing_x.to_string());
    ret.emplace_back("border_spacing_y", m_css_border_spacing_y.to_string());
    ret.emplace_back("empty_cells", css_values(empty_cells_strings).value_by_index(m_empty_cells));
    ret.emplace_back("column_count", std::to_string(m_column_count));
    ret.emplace_back("column_width", m_column_width.to_string());
    ret.emplace_back("column_fill", css_values(column_fill_strings).value_by_index(m_column_fill));
    ret.emplace_back("column_span", css_values(column_span_strings).value_by_index(m_column_span));

    return ret;
}

std::string litehtml::css_properties::layout_signature() const
{
    std::string ret;
    ret.reserve(1024);

    const auto add = [&ret](const std::string& name, const std::string& value) {
        ret += name;
        ret += '=';
        ret += value;
        ret += ';';
    };
    const auto add_int    = [&add](const std::string& name, int value) { add(name, std::to_string(value)); };
    const auto add_float  = [&add](const std::string& name, float value) { add(name, std::to_string(value)); };
    const auto add_length = [&add](const std::string& name, const css_length& value) { add(name, value.to_string()); };
    const auto add_box    = [&add_length](const std::string& prefix, const css_margins& box) {
        add_length(prefix + "_left", box.left);
        add_length(prefix + "_right", box.right);
        add_length(prefix + "_top", box.top);
        add_length(prefix + "_bottom", box.bottom);
    };
    const auto add_border = [&add_length, &add_int](const std::string& prefix, const css_border& border) {
        // The used border width can depend on the style, so both are part of the layout.
        add_length(prefix + "_width", border.width);
        add_int(prefix + "_style", static_cast<int>(border.style));
    };

    add_int("display", static_cast<int>(m_display));
    add_int("position", static_cast<int>(m_el_position));
    add_int("direction", static_cast<int>(m_direction));
    add_int("float", static_cast<int>(m_float));
    add_int("clear", static_cast<int>(m_clear));
    add_int("box_sizing", static_cast<int>(m_box_sizing));
    add_int("overflow_x", static_cast<int>(m_overflow_x));
    add_int("overflow_y", static_cast<int>(m_overflow_y));
    add_int("container_type", static_cast<int>(m_container_type));
    add("z_index", m_z_index ? std::to_string(*m_z_index) : "auto");
    add_int("transform_count", static_cast<int>(m_transform.size()));
    for(const auto& op : m_transform)
    {
        add_int("transform_type", static_cast<int>(op.type));
        if(op.type == transform_translate)
        {
            add_length("transform_tx", op.tx);
            add_length("transform_ty", op.ty);
        } else
        {
            add_float("transform_a", static_cast<float>(op.a));
            add_float("transform_b", static_cast<float>(op.b));
            add_float("transform_c", static_cast<float>(op.c));
            add_float("transform_d", static_cast<float>(op.d));
            add_float("transform_e", static_cast<float>(op.e));
            add_float("transform_f", static_cast<float>(op.f));
        }
    }

    add_int("white_space", static_cast<int>(m_white_space));
    add_int("overflow_wrap", static_cast<int>(m_overflow_wrap));
    add_int("word_break", static_cast<int>(m_word_break));
    add_int("text_align", static_cast<int>(m_text_align));
    add_int("text_overflow", static_cast<int>(m_text_overflow));
    add_int("text_transform", static_cast<int>(m_text_transform));
    add_int("vertical_align", static_cast<int>(m_vertical_align));
    add_int("caption_side", static_cast<int>(m_caption_side));
    add_int("mix_blend_mode", static_cast<int>(m_mix_blend_mode));
    add_length("text_indent", m_css_text_indent);

    add_box("margin", m_css_margins);
    add_box("padding", m_css_padding);
    add_border("border_left", m_css_borders.left);
    add_border("border_right", m_css_borders.right);
    add_border("border_top", m_css_borders.top);
    add_border("border_bottom", m_css_borders.bottom);

    add_length("width", m_css_width);
    add_length("height", m_css_height);
    add_length("min_width", m_css_min_width);
    add_length("min_height", m_css_min_height);
    add_length("max_width", m_css_max_width);
    add_length("max_height", m_css_max_height);
    add("aspect_ratio", aspect_ratio_to_string(m_aspect_ratio));
    add_length("offset_left", m_css_offsets.left);
    add_length("offset_right", m_css_offsets.right);
    add_length("offset_top", m_css_offsets.top);
    add_length("offset_bottom", m_css_offsets.bottom);

    add_length("line_height", m_css_line_height);
    add_float("line_height_used", m_line_height.computed_value.value());

    add_int("list_style_type", static_cast<int>(m_list_style_type));
    add_int("list_style_position", static_cast<int>(m_list_style_position));
    add("list_style_image", m_list_style_image);
    add("list_style_image_baseurl", m_list_style_image_baseurl);

    // The font handle is not part of the layout: it is created from a description that also encodes
    // text decoration and emphasis, so it changes for paint-only style changes. Measurement only
    // depends on the family, size, weight, style and metrics below.
    add_length("font_size", m_font_size);
    add("font_family", m_font_family);
    add_length("font_weight", m_font_weight);
    add_int("font_style", static_cast<int>(m_font_style));
    add_float("font_metrics_size", m_font_metrics.font_size.value());
    add_float("font_metrics_height", m_font_metrics.height.value());
    add_float("font_metrics_ascent", m_font_metrics.ascent.value());
    add_float("font_metrics_descent", m_font_metrics.descent.value());
    add_float("font_metrics_x_height", m_font_metrics.x_height.value());
    add_float("font_metrics_ch_width", m_font_metrics.ch_width.value());
    add_float("font_metrics_sub_shift", m_font_metrics.sub_shift.value());
    add_float("font_metrics_super_shift", m_font_metrics.super_shift.value());

    add("content", m_content);
    add_int("border_collapse", static_cast<int>(m_border_collapse));
    add_int("table_layout", static_cast<int>(m_table_layout));
    add_int("empty_cells", static_cast<int>(m_empty_cells));
    add_length("border_spacing_x", m_css_border_spacing_x);
    add_length("border_spacing_y", m_css_border_spacing_y);

    add_float("flex_grow", m_flex_grow);
    add_float("flex_shrink", m_flex_shrink);
    add_length("flex_basis", m_flex_basis);
    add_int("flex_direction", static_cast<int>(m_flex_direction));
    add_int("flex_wrap", static_cast<int>(m_flex_wrap));
    add_int("flex_justify_content", static_cast<int>(m_flex_justify_content));
    add_int("flex_align_items", static_cast<int>(m_flex_align_items));
    add_int("flex_align_self", static_cast<int>(m_flex_align_self));
    add_int("flex_align_content", static_cast<int>(m_flex_align_content));
    add_int("order", m_order);

    add("grid_template_columns", m_grid_template_columns.to_string());
    add("grid_template_rows", m_grid_template_rows.to_string());
    add("grid_template_areas", m_grid_template_areas.to_string());
    add("grid_auto_columns", m_grid_auto_columns.to_string());
    add("grid_auto_rows", m_grid_auto_rows.to_string());
    add("grid_column_start", m_grid_column_start.to_string());
    add("grid_column_end", m_grid_column_end.to_string());
    add("grid_row_start", m_grid_row_start.to_string());
    add("grid_row_end", m_grid_row_end.to_string());
    add_int("grid_auto_flow", static_cast<int>(m_grid_auto_flow));
    add_int("grid_justify_items", static_cast<int>(m_grid_justify_items));
    add_int("grid_justify_self", static_cast<int>(m_grid_justify_self));
    add_length("row_gap", m_row_gap);
    add_length("column_gap", m_column_gap);

    add_int("box_decoration_break", static_cast<int>(m_box_decoration_break));
    add_int("column_count", m_column_count);
    add_length("column_width", m_column_width);
    add_int("column_fill", static_cast<int>(m_column_fill));
    add_int("column_span", static_cast<int>(m_column_span));

    return ret;
}

litehtml::margins litehtml::css_properties::text_shadow_extents() const
{
    margins out{0_px, 0_px, 0_px, 0_px};
    for(const auto& s : m_text_shadows)
    {
        if(s.color.alpha == 0)
        {
            continue;
        }
        const float blur = std::clamp(std::fabs(s.blur.val()), 0.f, 64.f);
        // Containers paint blur up to ~1.5x blur radius + 2px; add 1px for glyph ink overhang.
        const float pad = blur > 0.f ? (blur * 1.5f + 3.f) : 1.f;
        const float sx  = s.x.val();
        const float sy  = s.y.val();
        // Avoid nested reference-returning std::max calls (MSVC 19.52 miscompiles them).
        const float left_extent   = std::max(0.f, pad - sx);
        const float right_extent  = std::max(0.f, pad + sx);
        const float top_extent    = std::max(0.f, pad - sy);
        const float bottom_extent = std::max(0.f, pad + sy);
        out.left                  = std::max(out.left, pixel_t(std::ceil(left_extent)));
        out.right                 = std::max(out.right, pixel_t(std::ceil(right_extent)));
        out.top                   = std::max(out.top, pixel_t(std::ceil(top_extent)));
        out.bottom                = std::max(out.bottom, pixel_t(std::ceil(bottom_extent)));
    }
    return out;
}
