#ifndef LITEHTML_CSS_PROPERTIES_H
#define LITEHTML_CSS_PROPERTIES_H

#include "string_id.h"
#include "background.h"
#include "borders.h"
#include "box_shadow.h"
#include "transform.h"
#include "css_margins.h"
#include "css_grid.h"
#include "css_offsets.h"
#include "css_scrollbar.h"
#include "font_description.h"
#include "mask.h"
#include "svg_paint.h"
#include "types.h"

namespace litehtml
{
    class html_tag;
    class document;

    template <class CssT, class CompT> class css_property
    {
      public:
        CssT  css_value;
        CompT computed_value;

        css_property(const CssT& css_val, const CompT& computed_val) :
            css_value(css_val),
            computed_value(computed_val)
        {
        }
    };

    // CSS Properties types
    using css_line_height_t = css_property<css_length, pixel_t>;

    class css_properties
    {
      private:
        element_position m_el_position = element_position_static;
        css_direction    m_direction   = css_direction_ltr;
        text_align       m_text_align    = text_align_start;
        text_overflow    m_text_overflow = text_overflow_clip;
        overflow         m_overflow_x  = overflow_visible;
        overflow         m_overflow_y  = overflow_visible;
        white_space      m_white_space   = white_space_normal;
        overflow_wrap    m_overflow_wrap = overflow_wrap_normal;
        word_break       m_word_break    = word_break_normal;
        style_display    m_display     = display_inline;
        // The computed display before position/float blockification (CSS 2.1 9.7), needed to
        // resolve the static position of out-of-flow boxes in inline formatting contexts.
        style_display    m_display_before_blockification = display_inline;
        visibility       m_visibility  = visibility_visible;
        pointer_events   m_pointer_events = pointer_events_auto;
        appearance       m_appearance  = appearance_auto;
        box_sizing       m_box_sizing  = box_sizing_content_box;
        std::optional<int> m_z_index; // nullopt means auto
        float            m_opacity     = 1.0f;
        // 2D CSS transform operations; an empty list is transform:none.
        transform_vector        m_transform;
        length_vector           m_transform_origin;
        text_shadow_vector      m_text_shadows;
        vertical_align          m_vertical_align = va_baseline;
        // vertical-align: <length-percentage>: the length (predefined otherwise), and how far it
        // raises the box (negative: lowers it)
        css_length              m_vertical_align_length;
        pixel_t                 m_vertical_align_shift = 0_px;
        element_float           m_float          = float_none;
        element_clear           m_clear          = clear_none;
        css_margins             m_css_margins;
        css_margins             m_css_padding;
        css_borders             m_css_borders;
        css_border              m_outline;
        css_length              m_outline_offset;
        css_length              m_css_width;
        css_length              m_css_height;
        css_length              m_css_min_width;
        css_length              m_css_min_height;
        css_length              m_css_max_width;
        css_length              m_css_max_height;
        css_offsets             m_css_offsets;
        css_length              m_css_text_indent;
        css_length              m_css_line_height = 0;
        css_line_height_t       m_line_height{{}, 0_px};
        list_style_type         m_list_style_type     = list_style_type_none;
        list_style_position     m_list_style_position = list_style_position_outside;
        std::string             m_list_style_image;
        std::string             m_list_style_image_baseurl;
        std::optional<uint_ptr> m_list_style_image_id;
        background              m_bg;
        mask                    m_mask;
        object_fit              m_object_fit = object_fit_fill;
        // Empty means the initial 50% 50%, avoiding an allocation for the common case.
        length_vector           m_object_position;
        css_aspect_ratio        m_aspect_ratio;
        box_decoration_break    m_box_decoration_break = box_decoration_break_slice;
        box_shadow_vector       m_box_shadows;
        size_vector             m_box_shadow_offsets;
        length_vector           m_box_shadow_blurs;
        length_vector           m_box_shadow_spreads;
        color_vector            m_box_shadow_colors;
        int_vector              m_box_shadow_positions;
        uint_ptr                m_font = 0;
        font_description        m_font_description;
        css_length              m_font_size = 0;
        std::string             m_font_family;
        css_length              m_font_weight;
        font_style              m_font_style;
        int                     m_text_decoration_line  = text_decoration_line_none;
        text_decoration_style   m_text_decoration_style = text_decoration_style_solid;
        css_length              m_text_decoration_thickness;
        web_color               m_text_decoration_color;
        std::string             m_text_emphasis_style;
        web_color               m_text_emphasis_color;
        int                     m_text_emphasis_position = 0;
        font_metrics            m_font_metrics;
        text_transform          m_text_transform = text_transform_none;
        web_color               m_color;
        svg_paint               m_fill;
        std::string             m_cursor;
        std::string             m_content;
        border_collapse         m_border_collapse = border_collapse_separate;
        table_layout            m_table_layout    = table_layout_auto;
        empty_cells             m_empty_cells     = empty_cells_show;
        css_length              m_css_border_spacing_x;
        css_length              m_css_border_spacing_y;

        float                m_flex_grow   = 0;
        float                m_flex_shrink = 1;
        css_length           m_flex_basis;
        flex_direction       m_flex_direction       = flex_direction_row;
        flex_wrap            m_flex_wrap            = flex_wrap_nowrap;
        flex_justify_content m_flex_justify_content = flex_justify_content_flex_start;
        flex_align_items     m_flex_align_items     = flex_align_items_stretch;
        flex_align_items     m_flex_align_self      = flex_align_items_auto;
        flex_align_content   m_flex_align_content   = flex_align_content_stretch;

        grid_track_list     m_grid_template_columns;
        grid_track_list     m_grid_template_rows;
        grid_template_areas m_grid_template_areas;
        grid_track_list     m_grid_auto_columns;
        grid_track_list     m_grid_auto_rows;
        grid_line           m_grid_column_start;
        grid_line           m_grid_column_end;
        grid_line           m_grid_row_start;
        grid_line           m_grid_row_end;
        grid_auto_flow      m_grid_auto_flow     = grid_auto_flow_row;
        flex_align_items    m_grid_justify_items = flex_align_items_normal;
        flex_align_items    m_grid_justify_self  = flex_align_items_auto;
        css_length          m_row_gap;
        css_length          m_column_gap;

        caption_side m_caption_side = caption_side_top;
        mix_blend_mode m_mix_blend_mode = mix_blend_mode_normal;

        container_type m_container_type = container_type_normal;

        int         m_column_count = 0; // 0 means auto
        css_length  m_column_width;
        column_fill m_column_fill = column_fill_balance;
        column_span m_column_span = column_span_none;
        css_border  m_column_rule;

        int m_order = 0;

        // Overlay scrollbar styles. They are paint-only and never affect layout.
        scrollbar_colors m_scrollbar_colors;
        css_length       m_scrollbar_thin_width;
        css_length       m_scrollbar_default_width;
        pixel_t          m_scrollbar_thin_width_px    = 4_px;
        pixel_t          m_scrollbar_default_width_px = 12_px;

        void      compute_font(const html_tag* el, const std::shared_ptr<document>& doc);
        void      compute_background(const html_tag* el, const std::shared_ptr<document>& doc);
        void      compute_mask(const html_tag* el, const std::shared_ptr<document>& doc);
        void      compute_box_shadow(const html_tag* el, const std::shared_ptr<document>& doc);
        void      compute_flex(const html_tag* el, const std::shared_ptr<document>& doc);
        void      compute_grid(const html_tag* el, const std::shared_ptr<document>& doc);
        web_color get_color_property(const html_tag* el, string_id name, bool inherited, web_color default_value,
                                     uint_ptr member_offset) const;
        void      snap_border_width(css_length& width, const std::shared_ptr<document>& doc);

      public:
        void compute(const html_tag* el, const std::shared_ptr<document>& doc);

        std::vector<std::tuple<std::string, std::string>> dump_get_attrs();

        // Serialised computed values of every property that can affect the box model or the
        // line layout. Two styles with equal signatures lay out the same way in the same
        // containing block. Paint-only properties (color, fill, background, visibility, opacity, cursor,
        // text decoration, border radius and colors, outline, appearance) are not included.
        std::string layout_signature() const;

        element_position get_position() const;
        void             set_position(element_position mElPosition);

        css_direction get_direction() const;

        text_align get_text_align() const;
        void       set_text_align(text_align mTextAlign);

        text_overflow get_text_overflow() const
        {
            return m_text_overflow;
        }

        overflow get_overflow_x() const;
        overflow get_overflow_y() const;

        const web_color& get_scrollbar_thumb_color() const;
        const web_color& get_scrollbar_track_color() const;
        pixel_t          get_scrollbar_thin_width() const;
        pixel_t          get_scrollbar_default_width() const;

        white_space get_white_space() const;
        void        set_white_space(white_space mWhiteSpace);

        overflow_wrap get_overflow_wrap() const;
        void          set_overflow_wrap(overflow_wrap mOverflowWrap);

        word_break get_word_break() const;
        void       set_word_break(word_break mWordBreak);

        style_display get_display() const;
        void          set_display(style_display mDisplay);

        style_display get_display_before_blockification() const;

        visibility get_visibility() const;
        void       set_visibility(visibility mVisibility);

        pointer_events get_pointer_events() const;
        void           set_pointer_events(pointer_events mPointerEvents);

        appearance get_appearance() const;
        void       set_appearance(appearance mAppearance);

        box_sizing get_box_sizing() const;
        void       set_box_sizing(box_sizing mBoxSizing);

        int  get_z_index() const;
        void set_z_index(int mZIndex);

        bool z_index_is_auto() const
        {
            return !m_z_index.has_value();
        }

        float get_opacity() const;
        void  set_opacity(float mOpacity);

        const transform_vector& get_transform() const
        {
            return m_transform;
        }

        const length_vector& get_transform_origin() const
        {
            return m_transform_origin;
        }

        const text_shadow_vector& get_text_shadows() const
        {
            return m_text_shadows;
        }
        // The distance text shadows can paint outside the element's text boxes, or zero on each side when none.
        margins text_shadow_extents() const;

        vertical_align get_vertical_align() const;
        pixel_t        get_vertical_align_shift() const;
        void           set_vertical_align(vertical_align mVerticalAlign);

        element_float get_float() const;
        void          set_float(element_float mFloat);

        element_clear get_clear() const;
        void          set_clear(element_clear mClear);

        const css_margins& get_margins() const;
        void               set_margins(const css_margins& mCssMargins);

        const css_margins& get_padding() const;
        void               set_padding(const css_margins& mCssPadding);

        const css_borders& get_borders() const;
        void               set_borders(const css_borders& mCssBorders);

        box_decoration_break get_box_decoration_break() const
        {
            return m_box_decoration_break;
        }
        const box_shadow_vector& get_box_shadows() const;

        const css_border& get_outline() const;
        const css_length& get_outline_offset() const;
        // The distance the outline paints outside the border box, or zero when it is not visible.
        pixel_t outline_extent() const;

        const css_length& get_width() const;
        void              set_width(const css_length& mCssWidth);

        const css_length& get_height() const;
        void              set_height(const css_length& mCssHeight);

        const css_length& get_min_width() const;
        void              set_min_width(const css_length& mCssMinWidth);

        const css_length& get_min_height() const;
        void              set_min_height(const css_length& mCssMinHeight);

        const css_length& get_max_width() const;
        void              set_max_width(const css_length& mCssMaxWidth);

        const css_length& get_max_height() const;
        void              set_max_height(const css_length& mCssMaxHeight);

        const css_offsets& get_offsets() const;
        void               set_offsets(const css_offsets& mCssOffsets);

        const css_length& get_text_indent() const;
        void              set_text_indent(const css_length& mCssTextIndent);

        const css_line_height_t& line_height() const;
        css_line_height_t&       line_height();

        list_style_type get_list_style_type() const;
        void            set_list_style_type(list_style_type mListStyleType);

        list_style_position get_list_style_position() const;
        void                set_list_style_position(list_style_position mListStylePosition);

        const std::string&             get_list_style_image() const;
        const std::optional<uint_ptr>& get_list_style_image_id() const
        {
            return m_list_style_image_id;
        }
        void set_list_style_image(const std::string& url);

        const std::string& get_list_style_image_baseurl() const;
        void               set_list_style_image_baseurl(const std::string& url);

        const background& get_bg() const;
        void              set_bg(const background& mBg);

        const mask& get_mask() const;
        void        set_mask(const mask& mMask);

        object_fit              get_object_fit() const;
        const length_vector&    get_object_position() const;
        const css_aspect_ratio& get_aspect_ratio() const;

        pixel_t get_font_size() const;
        void    set_font_size(pixel_t mFontSize);

        uint_ptr get_font() const;
        void     set_font(uint_ptr mFont);

        // The description used to create the font returned by get_font().
        const font_description& get_font_description() const;

        const font_metrics& get_font_metrics() const;
        void                set_font_metrics(const font_metrics& mFontMetrics);

        text_transform get_text_transform() const;
        void           set_text_transform(text_transform mTextTransform);

        web_color get_color() const;
        void      set_color(web_color color);

        // Computed CSS `fill` of the element; inline SVG elements pass it to document_container::svg_draw.
        svg_paint get_fill() const;

        const std::string& get_cursor() const;
        void               set_cursor(const std::string& cursor);

        const std::string& get_content() const;
        void               set_content(const std::string& content);

        border_collapse get_border_collapse() const;
        void            set_border_collapse(border_collapse mBorderCollapse);
        table_layout    get_table_layout() const;
        empty_cells     get_empty_cells() const;
        void            set_empty_cells(empty_cells value);

        const css_length& get_border_spacing_x() const;
        void              set_border_spacing_x(const css_length& mBorderSpacingX);

        const css_length& get_border_spacing_y() const;
        void              set_border_spacing_y(const css_length& mBorderSpacingY);

        caption_side get_caption_side() const;
        mix_blend_mode get_mix_blend_mode() const;
        void         set_caption_side(caption_side side);

        container_type get_container_type() const;
        void           set_container_type(container_type type);

        // A multi-column container is a block container whose column-count or column-width is
        // not auto. https://drafts.csswg.org/css-multicol-1/#the-multi-column-model
        bool is_multicol_container() const;

        // 0 when column-count is auto.
        int get_column_count() const;
        // The specified column width; predefined (auto) when column-width is auto.
        const css_length& get_column_width() const;
        column_fill       get_column_fill() const;
        column_span       get_column_span() const;
        const css_border& get_column_rule() const;

        float                get_flex_grow() const;
        float                get_flex_shrink() const;
        const css_length&    get_flex_basis() const;
        flex_direction       get_flex_direction() const;
        flex_wrap            get_flex_wrap() const;
        flex_justify_content get_flex_justify_content() const;
        flex_align_items     get_flex_align_items() const;
        flex_align_items     get_flex_align_self() const;
        flex_align_content   get_flex_align_content() const;

        const grid_track_list& get_grid_template_columns() const
        {
            return m_grid_template_columns;
        }
        const grid_track_list& get_grid_template_rows() const
        {
            return m_grid_template_rows;
        }
        const grid_template_areas& get_grid_template_areas() const
        {
            return m_grid_template_areas;
        }
        const grid_track_size& get_grid_auto_columns() const
        {
            static const grid_track_size auto_track{};
            return m_grid_auto_columns.empty() ? auto_track : m_grid_auto_columns[0];
        }
        const grid_track_size& get_grid_auto_rows() const
        {
            static const grid_track_size auto_track{};
            return m_grid_auto_rows.empty() ? auto_track : m_grid_auto_rows[0];
        }
        const grid_track_list& get_grid_auto_column_pattern() const
        {
            return m_grid_auto_columns;
        }
        const grid_track_list& get_grid_auto_row_pattern() const
        {
            return m_grid_auto_rows;
        }
        const grid_line& get_grid_column_start() const
        {
            return m_grid_column_start;
        }
        const grid_line& get_grid_column_end() const
        {
            return m_grid_column_end;
        }
        const grid_line& get_grid_row_start() const
        {
            return m_grid_row_start;
        }
        const grid_line& get_grid_row_end() const
        {
            return m_grid_row_end;
        }
        grid_auto_flow get_grid_auto_flow() const
        {
            return m_grid_auto_flow;
        }
        const css_length& get_row_gap() const
        {
            return m_row_gap;
        }
        const css_length& get_column_gap() const
        {
            return m_column_gap;
        }
        flex_align_items get_grid_justify_items() const
        {
            return m_grid_justify_items;
        }
        flex_align_items get_grid_justify_self() const
        {
            return m_grid_justify_self;
        }

        int  get_order() const;
        void set_order(int order);

        int                   get_text_decoration_line() const;
        text_decoration_style get_text_decoration_style() const;
        const css_length&     get_text_decoration_thickness() const;
        const web_color&      get_text_decoration_color() const;

        const std::string& get_text_emphasis_style() const;
        web_color          get_text_emphasis_color() const;
        int                get_text_emphasis_position() const;
    };

    inline element_position css_properties::get_position() const
    {
        return m_el_position;
    }

    inline void css_properties::set_position(element_position mElPosition)
    {
        m_el_position = mElPosition;
    }

    inline css_direction css_properties::get_direction() const
    {
        return m_direction;
    }

    inline text_align css_properties::get_text_align() const
    {
        return m_text_align;
    }

    inline void css_properties::set_text_align(text_align mTextAlign)
    {
        m_text_align = mTextAlign;
    }

    inline overflow css_properties::get_overflow_x() const
    {
        return m_overflow_x;
    }

    inline overflow css_properties::get_overflow_y() const
    {
        return m_overflow_y;
    }

    inline const web_color& css_properties::get_scrollbar_thumb_color() const
    {
        return m_scrollbar_colors.thumb;
    }

    inline const web_color& css_properties::get_scrollbar_track_color() const
    {
        return m_scrollbar_colors.track;
    }

    inline pixel_t css_properties::get_scrollbar_thin_width() const
    {
        return m_scrollbar_thin_width_px;
    }

    inline pixel_t css_properties::get_scrollbar_default_width() const
    {
        return m_scrollbar_default_width_px;
    }

    inline white_space css_properties::get_white_space() const
    {
        return m_white_space;
    }

    inline void css_properties::set_white_space(white_space mWhiteSpace)
    {
        m_white_space = mWhiteSpace;
    }

    inline overflow_wrap css_properties::get_overflow_wrap() const
    {
        return m_overflow_wrap;
    }

    inline void css_properties::set_overflow_wrap(overflow_wrap mOverflowWrap)
    {
        m_overflow_wrap = mOverflowWrap;
    }

    inline word_break css_properties::get_word_break() const
    {
        return m_word_break;
    }

    inline void css_properties::set_word_break(word_break mWordBreak)
    {
        m_word_break = mWordBreak;
    }

    inline style_display css_properties::get_display() const
    {
        return m_display;
    }

    inline void css_properties::set_display(style_display mDisplay)
    {
        m_display                        = mDisplay;
        m_display_before_blockification = mDisplay;
    }

    inline style_display css_properties::get_display_before_blockification() const
    {
        return m_display_before_blockification;
    }

    inline visibility css_properties::get_visibility() const
    {
        return m_visibility;
    }

    inline void css_properties::set_visibility(visibility mVisibility)
    {
        m_visibility = mVisibility;
    }

    inline pointer_events css_properties::get_pointer_events() const
    {
        return m_pointer_events;
    }

    inline void css_properties::set_pointer_events(pointer_events mPointerEvents)
    {
        m_pointer_events = mPointerEvents;
    }

    inline appearance css_properties::get_appearance() const
    {
        return m_appearance;
    }

    inline void css_properties::set_appearance(appearance mAppearance)
    {
        m_appearance = mAppearance;
    }

    inline box_sizing css_properties::get_box_sizing() const
    {
        return m_box_sizing;
    }

    inline void css_properties::set_box_sizing(box_sizing mBoxSizing)
    {
        m_box_sizing = mBoxSizing;
    }

    inline int css_properties::get_z_index() const
    {
        return m_z_index.value_or(0);
    }

    inline void css_properties::set_z_index(int mZIndex)
    {
        m_z_index = mZIndex;
    }

    inline float css_properties::get_opacity() const
    {
        return m_opacity;
    }

    inline void css_properties::set_opacity(float mOpacity)
    {
        m_opacity = mOpacity;
    }

    inline vertical_align css_properties::get_vertical_align() const
    {
        return m_vertical_align;
    }

    // How far vertical-align: <length-percentage> raises the box above the parent's baseline
    // (0 for the keywords; get_vertical_align() is then va_baseline)
    inline pixel_t css_properties::get_vertical_align_shift() const
    {
        return m_vertical_align_shift;
    }

    inline void css_properties::set_vertical_align(vertical_align mVerticalAlign)
    {
        m_vertical_align = mVerticalAlign;
    }

    inline element_float css_properties::get_float() const
    {
        return m_float;
    }

    inline void css_properties::set_float(element_float mFloat)
    {
        m_float = mFloat;
    }

    inline element_clear css_properties::get_clear() const
    {
        return m_clear;
    }

    inline void css_properties::set_clear(element_clear mClear)
    {
        m_clear = mClear;
    }

    inline const css_margins& css_properties::get_margins() const
    {
        return m_css_margins;
    }

    inline void css_properties::set_margins(const css_margins& mCssMargins)
    {
        m_css_margins = mCssMargins;
    }

    inline const css_margins& css_properties::get_padding() const
    {
        return m_css_padding;
    }

    inline void css_properties::set_padding(const css_margins& mCssPadding)
    {
        m_css_padding = mCssPadding;
    }

    inline const css_borders& css_properties::get_borders() const
    {
        return m_css_borders;
    }

    inline void css_properties::set_borders(const css_borders& mCssBorders)
    {
        m_css_borders = mCssBorders;
    }

    inline const box_shadow_vector& css_properties::get_box_shadows() const
    {
        return m_box_shadows;
    }

    inline const css_border& css_properties::get_outline() const
    {
        return m_outline;
    }

    inline const css_length& css_properties::get_outline_offset() const
    {
        return m_outline_offset;
    }

    inline pixel_t css_properties::outline_extent() const
    {
        const bool visible =
            m_outline.style > border_style_hidden && m_outline.width.val() > 0 && m_outline.color.alpha != 0;
        if(!visible)
        {
            return 0_px;
        }
        const pixel_t outer = pixel_t(m_outline_offset.val()) + pixel_t(m_outline.width.val());
        return outer > 0_px ? outer : 0_px;
    }

    inline const css_length& css_properties::get_width() const
    {
        return m_css_width;
    }

    inline void css_properties::set_width(const css_length& mCssWidth)
    {
        m_css_width = mCssWidth;
    }

    inline const css_length& css_properties::get_height() const
    {
        return m_css_height;
    }

    inline void css_properties::set_height(const css_length& mCssHeight)
    {
        m_css_height = mCssHeight;
    }

    inline const css_length& css_properties::get_min_width() const
    {
        return m_css_min_width;
    }

    inline void css_properties::set_min_width(const css_length& mCssMinWidth)
    {
        m_css_min_width = mCssMinWidth;
    }

    inline const css_length& css_properties::get_min_height() const
    {
        return m_css_min_height;
    }

    inline void css_properties::set_min_height(const css_length& mCssMinHeight)
    {
        m_css_min_height = mCssMinHeight;
    }

    inline const css_length& css_properties::get_max_width() const
    {
        return m_css_max_width;
    }

    inline void css_properties::set_max_width(const css_length& mCssMaxWidth)
    {
        m_css_max_width = mCssMaxWidth;
    }

    inline const css_length& css_properties::get_max_height() const
    {
        return m_css_max_height;
    }

    inline void css_properties::set_max_height(const css_length& mCssMaxHeight)
    {
        m_css_max_height = mCssMaxHeight;
    }

    inline const css_offsets& css_properties::get_offsets() const
    {
        return m_css_offsets;
    }

    inline void css_properties::set_offsets(const css_offsets& mCssOffsets)
    {
        m_css_offsets = mCssOffsets;
    }

    inline const css_length& css_properties::get_text_indent() const
    {
        return m_css_text_indent;
    }

    inline void css_properties::set_text_indent(const css_length& mCssTextIndent)
    {
        m_css_text_indent = mCssTextIndent;
    }

    inline const css_line_height_t& css_properties::line_height() const
    {
        return m_line_height;
    }

    inline css_line_height_t& css_properties::line_height()
    {
        return m_line_height;
    }

    inline list_style_type css_properties::get_list_style_type() const
    {
        return m_list_style_type;
    }

    inline void css_properties::set_list_style_type(list_style_type mListStyleType)
    {
        m_list_style_type = mListStyleType;
    }

    inline list_style_position css_properties::get_list_style_position() const
    {
        return m_list_style_position;
    }

    inline void css_properties::set_list_style_position(list_style_position mListStylePosition)
    {
        m_list_style_position = mListStylePosition;
    }

    inline const std::string& css_properties::get_list_style_image() const
    {
        return m_list_style_image;
    }
    inline void css_properties::set_list_style_image(const std::string& url)
    {
        m_list_style_image = url;
    }

    inline const std::string& css_properties::get_list_style_image_baseurl() const
    {
        return m_list_style_image_baseurl;
    }
    inline void css_properties::set_list_style_image_baseurl(const std::string& url)
    {
        m_list_style_image_baseurl = url;
    }

    inline const background& css_properties::get_bg() const
    {
        return m_bg;
    }

    inline void css_properties::set_bg(const background& mBg)
    {
        m_bg = mBg;
    }

    inline const mask& css_properties::get_mask() const
    {
        return m_mask;
    }

    inline void css_properties::set_mask(const mask& mMask)
    {
        m_mask = mMask;
    }

    inline object_fit css_properties::get_object_fit() const
    {
        return m_object_fit;
    }

    inline const length_vector& css_properties::get_object_position() const
    {
        return m_object_position;
    }

    inline const css_aspect_ratio& css_properties::get_aspect_ratio() const
    {
        return m_aspect_ratio;
    }

    inline pixel_t css_properties::get_font_size() const
    {
        return {m_font_size.val()};
    }

    inline void css_properties::set_font_size(pixel_t mFontSize)
    {
        m_font_size = mFontSize.value();
    }

    inline uint_ptr css_properties::get_font() const
    {
        return m_font;
    }

    inline const font_description& css_properties::get_font_description() const
    {
        return m_font_description;
    }

    inline void css_properties::set_font(uint_ptr mFont)
    {
        m_font = mFont;
    }

    inline const font_metrics& css_properties::get_font_metrics() const
    {
        return m_font_metrics;
    }

    inline void css_properties::set_font_metrics(const font_metrics& mFontMetrics)
    {
        m_font_metrics = mFontMetrics;
    }

    inline text_transform css_properties::get_text_transform() const
    {
        return m_text_transform;
    }

    inline void css_properties::set_text_transform(text_transform mTextTransform)
    {
        m_text_transform = mTextTransform;
    }

    inline web_color css_properties::get_color() const
    {
        return m_color;
    }
    inline void css_properties::set_color(web_color color)
    {
        m_color = color;
    }

    inline svg_paint css_properties::get_fill() const
    {
        return m_fill;
    }

    inline const std::string& css_properties::get_cursor() const
    {
        return m_cursor;
    }
    inline void css_properties::set_cursor(const std::string& cursor)
    {
        m_cursor = cursor;
    }

    inline const std::string& css_properties::get_content() const
    {
        return m_content;
    }
    inline void css_properties::set_content(const std::string& content)
    {
        m_content = content;
    }

    inline border_collapse css_properties::get_border_collapse() const
    {
        return m_border_collapse;
    }

    inline void css_properties::set_border_collapse(border_collapse mBorderCollapse)
    {
        m_border_collapse = mBorderCollapse;
    }

    inline table_layout css_properties::get_table_layout() const
    {
        return m_table_layout;
    }

    inline empty_cells css_properties::get_empty_cells() const
    {
        return m_empty_cells;
    }

    inline void css_properties::set_empty_cells(empty_cells value)
    {
        m_empty_cells = value;
    }

    inline const css_length& css_properties::get_border_spacing_x() const
    {
        return m_css_border_spacing_x;
    }

    inline void css_properties::set_border_spacing_x(const css_length& mBorderSpacingX)
    {
        m_css_border_spacing_x = mBorderSpacingX;
    }

    inline const css_length& css_properties::get_border_spacing_y() const
    {
        return m_css_border_spacing_y;
    }

    inline void css_properties::set_border_spacing_y(const css_length& mBorderSpacingY)
    {
        m_css_border_spacing_y = mBorderSpacingY;
    }

    inline float css_properties::get_flex_grow() const
    {
        return m_flex_grow;
    }

    inline float css_properties::get_flex_shrink() const
    {
        return m_flex_shrink;
    }

    inline const css_length& css_properties::get_flex_basis() const
    {
        return m_flex_basis;
    }

    inline flex_direction css_properties::get_flex_direction() const
    {
        return m_flex_direction;
    }

    inline flex_wrap css_properties::get_flex_wrap() const
    {
        return m_flex_wrap;
    }

    inline flex_justify_content css_properties::get_flex_justify_content() const
    {
        return m_flex_justify_content;
    }

    inline flex_align_items css_properties::get_flex_align_items() const
    {
        return m_flex_align_items;
    }

    inline flex_align_items css_properties::get_flex_align_self() const
    {
        return m_flex_align_self;
    }

    inline flex_align_content css_properties::get_flex_align_content() const
    {
        return m_flex_align_content;
    }

    inline caption_side css_properties::get_caption_side() const
    {
        return m_caption_side;
    }

    inline mix_blend_mode css_properties::get_mix_blend_mode() const
    {
        return m_mix_blend_mode;
    }
    inline void css_properties::set_caption_side(caption_side side)
    {
        m_caption_side = side;
    }

    inline container_type css_properties::get_container_type() const
    {
        return m_container_type;
    }

    inline void css_properties::set_container_type(container_type type)
    {
        m_container_type = type;
    }

    inline bool css_properties::is_multicol_container() const
    {
        if(m_column_count <= 0 && m_column_width.is_predefined())
        {
            return false;
        }
        // Multi-column layout applies to block containers (table wrapper boxes are excluded).
        return m_display == display_block || m_display == display_list_item || m_display == display_inline_block ||
               m_display == display_table_cell || m_display == display_table_caption;
    }

    inline int css_properties::get_column_count() const
    {
        return m_column_count;
    }

    inline const css_length& css_properties::get_column_width() const
    {
        return m_column_width;
    }

    inline column_fill css_properties::get_column_fill() const
    {
        return m_column_fill;
    }

    inline column_span css_properties::get_column_span() const
    {
        return m_column_span;
    }

    inline const css_border& css_properties::get_column_rule() const
    {
        return m_column_rule;
    }

    inline int css_properties::get_order() const
    {
        return m_order;
    }

    inline void css_properties::set_order(int order)
    {
        m_order = order;
    }

    inline int css_properties::get_text_decoration_line() const
    {
        return m_text_decoration_line;
    }

    inline text_decoration_style css_properties::get_text_decoration_style() const
    {
        return m_text_decoration_style;
    }

    inline const css_length& css_properties::get_text_decoration_thickness() const
    {
        return m_text_decoration_thickness;
    }

    inline const web_color& css_properties::get_text_decoration_color() const
    {
        return m_text_decoration_color;
    }

    inline const std::string& css_properties::get_text_emphasis_style() const
    {
        return m_text_emphasis_style;
    }

    inline web_color css_properties::get_text_emphasis_color() const
    {
        return m_text_emphasis_color;
    }

    inline int css_properties::get_text_emphasis_position() const
    {
        return m_text_emphasis_position;
    }
} // namespace litehtml

#endif // LITEHTML_CSS_PROPERTIES_H
