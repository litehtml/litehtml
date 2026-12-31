#ifndef LITEHTML_TYPES_H
#define LITEHTML_TYPES_H

#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <map>
#include <utility>
#include <variant>
#include <algorithm>
#include "css_values.h"
#include "pixel_type.h"

namespace litehtml
{
    using uint_ptr = uintptr_t;

    class document;
    class element;

    using string_map      = std::map<std::string, std::string>;
    using attributes_list = std::vector<std::pair<std::string, std::string>>;
    using elements_list   = std::vector<std::shared_ptr<element>>;
    using int_vector      = std::vector<int>;
    using string_vector   = std::vector<std::string>;
    using pixel_vector    = std::vector<pixel_t>;

    template <class... Types> struct variant : std::variant<Types...>
    {
        using base = variant<Types...>;        // for derived class ctors
        using std::variant<Types...>::variant; // inherit ctors
        template <class T> bool is() const
        {
            return std::holds_alternative<T>(*this);
        }
        template <class T> const T& get() const
        {
            return std::get<T>(*this);
        }
        template <class T> T& get()
        {
            return std::get<T>(*this);
        }
    };

    enum document_mode
    {
        no_quirks_mode,
        quirks_mode,
        limited_quirks_mode
    };

    // Keyboard modifiers held during a mouse event. The values form a bitmask.
    enum mouse_modifiers : std::uint32_t
    {
        mouse_modifier_none  = 0,
        mouse_modifier_shift = 1u << 0u,
        mouse_modifier_ctrl  = 1u << 1u,
        mouse_modifier_all   = mouse_modifier_shift | mouse_modifier_ctrl,
    };

    inline mouse_modifiers operator|(mouse_modifiers a, mouse_modifiers b)
    {
        return static_cast<mouse_modifiers>(static_cast<std::uint32_t>(a) | static_cast<std::uint32_t>(b));
    }

    inline mouse_modifiers operator&(mouse_modifiers a, mouse_modifiers b)
    {
        return static_cast<mouse_modifiers>(static_cast<std::uint32_t>(a) & static_cast<std::uint32_t>(b));
    }

    // True when the flag is set in the modifier bitmask.
    inline bool has_modifier(mouse_modifiers value, mouse_modifiers flag)
    {
        return (value & flag) != mouse_modifier_none;
    }

    using byte    = unsigned char;
    using ucode_t = unsigned int;

    struct margins
    {
        pixel_t left;
        pixel_t right;
        pixel_t top;
        pixel_t bottom;

        pixel_t width() const
        {
            return left + right;
        }
        pixel_t height() const
        {
            return top + bottom;
        }
    };

    // CSS 2.1 8.3.1: adjoining margins collapse to the largest positive margin plus the most
    // negative one, so only positive margins use the maximum and only negative ones the minimum.
    inline pixel_t collapse_margins(pixel_t a, pixel_t b)
    {
        if(a < 0_px && b < 0_px)
        {
            return std::min(a, b);
        }
        if(a > 0_px && b > 0_px)
        {
            return std::max(a, b);
        }
        return a + b;
    }

    // An aggregate of adjoining margins. Folding margins pairwise loses one of the two extremes
    // once opposite signs have been combined, so keep both components until the final value is
    // needed.
    struct collapsed_margin
    {
        pixel_t positive = 0_px;
        pixel_t negative = 0_px;

        void add(pixel_t margin)
        {
            if(margin > 0_px)
            {
                if(margin > positive)
                {
                    positive = margin;
                }
            } else if(margin < 0_px)
            {
                if(margin < negative)
                {
                    negative = margin;
                }
            }
        }

        void add(const collapsed_margin& other)
        {
            if(other.positive > positive)
            {
                positive = other.positive;
            }
            if(other.negative < negative)
            {
                negative = other.negative;
            }
        }

        pixel_t value() const
        {
            return positive + negative;
        }

        bool operator==(const collapsed_margin& other) const
        {
            return positive == other.positive && negative == other.negative;
        }

        bool operator!=(const collapsed_margin& other) const
        {
            return !(*this == other);
        }
    };

    struct pointF
    {
        float x;
        float y;

        pointF() :
            x(0),
            y(0)
        {
        }
        pointF(float _x, float _y) :
            x(_x),
            y(_y)
        {
        }

        void set(float _x, float _y)
        {
            x = _x;
            y = _y;
        }
    };

    struct size
    {
        pixel_t width;
        pixel_t height;

        size(pixel_t w, pixel_t h) :
            width(w),
            height(h)
        {
        }

        size() :
            width(0),
            height(0)
        {
        }
    };

    struct position
    {
        using vector = std::vector<position>;

        pixel_t x;
        pixel_t y;
        pixel_t width;
        pixel_t height;

        position() = default;

        position(pixel_t _x, pixel_t _y, pixel_t _width, pixel_t _height) :
            x(_x),
            y(_y),
            width(_width),
            height(_height)
        {
        }

        pixel_t right() const
        {
            return x + width;
        }
        pixel_t bottom() const
        {
            return y + height;
        }
        pixel_t left() const
        {
            return x;
        }
        pixel_t top() const
        {
            return y;
        }

        void operator+=(const margins& mg)
        {
            x      -= mg.left;
            y      -= mg.top;
            width  += mg.left + mg.right;
            height += mg.top + mg.bottom;
        }
        void operator-=(const margins& mg)
        {
            x      += mg.left;
            y      += mg.top;
            width  -= mg.left + mg.right;
            height -= mg.top + mg.bottom;
        }

        void clear()
        {
            x = y = width = height = 0_px;
        }

        void round()
        {
            // Keep pixel snapping invariant under integer scroll offsets, including across zero.
            const auto round_edge = [](float edge) { return static_cast<float>(std::floor(edge + 0.5)); };

            width  = round_edge(right().value()) - round_edge(x.value());
            height = round_edge(bottom().value()) - round_edge(y.value());
            x      = round_edge(x.value());
            y      = round_edge(y.value());
        }

        position& operator=(const size& sz)
        {
            width  = sz.width;
            height = sz.height;
            return *this;
        }

        bool operator==(const position& val) const
        {
            return x == val.x && y == val.y && width == val.width && height == val.height;
        }

        void move_to(pixel_t _x, pixel_t _y)
        {
            x = _x;
            y = _y;
        }

        [[nodiscard]]
        bool does_intersect(const position* val, bool can_touch = false) const
        {
            if(!val)
            {
                return true;
            }

            if(!can_touch)
            {
                return (left() <= val->right() && right() >= val->left() && bottom() >= val->top() &&
                        top() <= val->bottom()) ||
                       (val->left() <= right() && val->right() >= left() && val->bottom() >= top() &&
                        val->top() <= bottom());
            }
            return (left() < val->right() && right() > val->left() && bottom() > val->top() && top() < val->bottom()) ||
                   (val->left() < right() && val->right() > left() && val->bottom() > top() && val->top() < bottom());
        }

        [[nodiscard]]
        bool on_same_line(const position& val, bool can_touch = false) const
        {
            if(can_touch)
            {
                return !(bottom() <= val.top() || top() >= val.bottom());
            }
            return !(bottom() < val.top() || top() > val.bottom());
        }

        [[nodiscard]]
        position intersect(const position& src) const
        {
            position dest;
            pixel_t  dest_x  = std::max(src.x, x);
            pixel_t  dest_y  = std::max(src.y, y);
            pixel_t  dest_x2 = std::min(src.right(), right());
            pixel_t  dest_y2 = std::min(src.bottom(), bottom());

            if(dest_x2 > dest_x && dest_y2 > dest_y)
            {
                dest.x      = dest_x;
                dest.y      = dest_y;
                dest.width  = dest_x2 - dest_x;
                dest.height = dest_y2 - dest_y;
            } else
            {
                dest.width  = 0;
                dest.height = 0;
            }

            return dest;
        }

        [[nodiscard]]
        bool empty() const
        {
            return width == 0_px && height == 0_px;
        }

        [[nodiscard]]
        bool is_point_inside(pixel_t _x, pixel_t _y) const
        {
            return (_x >= left() && _x < right() && _y >= top() && _y < bottom());
        }

        void add_bounds(const position& box)
        {
            if(empty())
            {
                x      = box.x;
                y      = box.y;
                width  = box.width;
                height = box.height;
            } else
            {
                pixel_t x2 = std::max(right(), box.right());
                pixel_t y2 = std::max(bottom(), box.bottom());
                x          = std::min(x, box.x);
                y          = std::min(y, box.y);
                width      = x2 - x;
                height     = y2 - y;
            }
        }
    };

    struct scroll_values
    {
        pixel_t  dx;
        pixel_t  dy;
        position scroll_box; // Padding-box repaint area in document coordinates.
        bool     prevent_document_scroll = false;

        scroll_values()
        {
            dx = 0_px;
            dy = 0_px;
        }
    };

    // Keyboard scroll commands accepted by document::scroll().
    enum class scroll_type
    {
        up,
        down,
        left,
        right,
        page_up,
        page_down,
        home,
        end
    };

    // Vertical alignment applied by element::ensure_visible() when it scrolls a scroll container.
    enum class scroll_alignment
    {
        // Align the element's top edge with the scrollport top edge (URL fragment navigation).
        top,
        // Scroll the minimum needed to reveal the element: nothing when it is fully visible,
        // the bottom edge when it is below the scrollport, the top edge when it is above
        // (keyboard focus).
        nearest
    };

    struct font_metrics
    {
        // Font size in pixels. The same as size argument of the create_font function
        pixel_t font_size;
        // Font height in pixels.
        pixel_t height;
        // The distance from the baseline to the top of a line of text.
        pixel_t ascent;
        // The distance from the baseline to the bottom of a line of text.
        pixel_t descent;
        // Height of the symbol x
        pixel_t x_height;
        // Width of the symbol 0
        pixel_t ch_width;
        // Computed line height in pixels (used by the lh/rlh CSS units).
        pixel_t line_height = 0_px;
        // True to call draw text function for spaces. If False, just use space width without draw.
        bool draw_spaces = true;
        // The baseline shift for subscripts.
        pixel_t sub_shift;
        // The baseline shift for superscripts.
        pixel_t super_shift;

        pixel_t base_line() const
        {
            return descent;
        }
    };

    struct font_item
    {
        uint_ptr     font = 0; // Font handle
        font_metrics metrics;
    };

    using fonts_map = std::map<std::string, font_item>;

    enum draw_flag
    {
        draw_root,
        draw_block,
        draw_floats,
        draw_inlines,
        draw_outline,
        draw_positioned,
    };

    struct containing_block_context
    {
        enum cbc_value_type
        {
            cbc_value_type_absolute,   // width/height of containing block is defined as absolute value
            cbc_value_type_percentage, // width/height of containing block is defined as percentage
            cbc_value_type_auto,       // width/height of containing block is defined as auto
            cbc_value_type_none,       // min/max width/height of containing block is defined as none
        };

        enum cbc_size_mode
        {
            size_mode_normal            = 0x00,
            size_mode_exact_width       = 0x01,
            size_mode_exact_height      = 0x02,
            size_mode_content           = 0x04,
            size_mode_ignore_css_height = 0x08,
            size_mode_measure_height    = 0x10,
            // The exact height supplied by the parent is a used size, but is not a definite
            // percentage base for descendants (e.g. a flex item with an indefinite flex basis).
            size_mode_indefinite_height = 0x20,
            // The exact width/height supplied by the parent comes from box-alignment stretch
            // (grid or flex).
            size_mode_alignment_stretch = 0x40,
            // The exact width is an unclamped natural-width probe, not the final used width.
            size_mode_measure_width = 0x80,
        };

        struct typed_pixel
        {
            pixel_t        value;
            cbc_value_type type;

            typed_pixel(const typed_pixel& v) = default;

            typed_pixel(pixel_t val, cbc_value_type tp) :
                value(val),
                type(tp)
            {
            }

            operator pixel_t() const
            {
                return value;
            }

            typed_pixel& operator=(pixel_t val)
            {
                value = val;
                return *this;
            }

            typed_pixel& operator=(const typed_pixel& v) = default;
        };

        typed_pixel width                  = {0_px, cbc_value_type_auto}; // width of the containing block
        typed_pixel render_width           = {0_px, cbc_value_type_auto};
        pixel_t     unclamped_render_width = 0_px; // render_width before min/max-width are applied
        typed_pixel min_width              = {0_px, cbc_value_type_none};
        typed_pixel max_width              = {0_px, cbc_value_type_none};

        typed_pixel height     = {0_px, cbc_value_type_auto}; // height of the containing block
        typed_pixel min_height = {0_px, cbc_value_type_none};
        typed_pixel max_height = {0_px, cbc_value_type_none};
        // Percentage-height base after skipping eligible auto-height ancestors in quirks mode.
        typed_pixel quirks_height = {0_px, cbc_value_type_auto};
        // The height has a used value, but is indefinite as a percentage base for descendants.
        bool height_indefinite = false;

        int                    context_idx = 0;
        uint32_t               size_mode   = size_mode_normal;
        std::optional<pixel_t> outline_percentage_width;

        pixel_t outline_width() const
        {
            return outline_percentage_width.value_or(width.value);
        }

        typed_pixel height_for_percentages(document_mode mode) const
        {
            if(height_indefinite)
            {
                return {0_px, cbc_value_type_auto};
            }
            return height.type == cbc_value_type_auto && mode == quirks_mode ? quirks_height : height;
        }

        containing_block_context new_width(pixel_t w, uint32_t _size_mode = size_mode_normal) const
        {
            containing_block_context ret = *this;
            ret.render_width             = w - (static_cast<pixel_t>(ret.width) - ret.render_width);
            ret.width                    = w;
            ret.size_mode                = _size_mode;
            return ret;
        }

        containing_block_context new_width_height(pixel_t w, pixel_t h, uint32_t _size_mode = size_mode_normal) const
        {
            containing_block_context ret = *this;
            ret.render_width             = w - (static_cast<pixel_t>(ret.width) - ret.render_width);
            ret.width                    = w;
            ret.height                   = h;
            ret.size_mode                = _size_mode;
            return ret;
        }
    };

    class render_item;

    struct floated_box
    {
        position                     pos;
        element_float                float_side   = float_none;
        element_clear                clear_floats = clear_none;
        int                          context      = 0;
        std::shared_ptr<render_item> el;
    };

    struct pixel_pixel_cache
    {
        pixel_t hash;
        pixel_t val;
        bool    is_valid;
        bool    is_default;

        pixel_pixel_cache()
        {
            hash       = 0;
            val        = 0;
            is_valid   = false;
            is_default = false;
        }
        void invalidate()
        {
            is_valid   = false;
            is_default = false;
        }
        void set_value(pixel_t vHash, pixel_t vVal)
        {
            hash     = vHash;
            val      = vVal;
            is_valid = true;
        }
    };

    enum select_result
    {
        select_no_match               = 0x00,
        select_match                  = 0x01,
        select_match_pseudo_class     = 0x02,
        select_match_with_before      = 0x10,
        select_match_with_after       = 0x20,
        select_match_with_placeholder = 0x40,
    };

    template <class T> class def_value
    {
        T    m_val;
        bool m_is_default;

      public:
        def_value(T def_val)
        {
            m_is_default = true;
            m_val        = def_val;
        }
        def_value(const def_value<T>& val)
        {
            m_is_default = val.m_is_default;
            m_val        = val.m_val;
        }
        const T& value() const
        {
            return m_val;
        }
        void reset(T def_val)
        {
            m_is_default = true;
            m_val        = def_val;
        }
        bool is_default() const
        {
            return m_is_default;
        }
        T operator=(T new_val)
        {
            m_val        = new_val;
            m_is_default = false;
            return m_val;
        }
        def_value<T>& operator=(const def_value<T>& val) = default;

        operator T() const
        {
            return m_val;
        }
    };

    class baseline
    {
      public:
        enum _baseline_type
        {
            baseline_type_none,
            baseline_type_top,
            baseline_type_bottom,
        };

      public:
        baseline() :
            m_value(0),
            m_type(baseline_type_none)
        {
        }
        baseline(pixel_t _value, _baseline_type _type) :
            m_value(_value),
            m_type(_type)
        {
        }

        pixel_t value() const
        {
            return m_value;
        }
        void value(pixel_t _value)
        {
            m_value = _value;
        }
        _baseline_type type() const
        {
            return m_type;
        }
        void type(_baseline_type _type)
        {
            m_type = _type;
        }

        operator pixel_t() const
        {
            return m_value;
        }
        baseline& operator=(pixel_t _value)
        {
            m_value = _value;
            return *this;
        }

        void set(pixel_t _value, _baseline_type _type)
        {
            m_value = _value;
            m_type  = _type;
        }
        /**
         * Get baseline offset from top of element with specified height
         * @param height - element height
         * @return baseline offset
         */
        pixel_t get_offset_from_top(pixel_t height) const
        {
            if(m_type == baseline_type_top)
            {
                return m_value;
            }
            return height - m_value;
        }
        /**
         * Get baseline offset from bottom of element with specified height
         * @param height - element height
         * @return baseline offset
         */
        pixel_t get_offset_from_bottom(pixel_t height) const
        {
            if(m_type == baseline_type_bottom)
            {
                return m_value;
            }
            return height - m_value;
        }
        /**
         * Calculate baseline by top and bottom positions of element aligned by baseline == 0
         * @param top - top of the aligned element
         * @param bottom - bottom of the aligned element
         */
        void calc(pixel_t top, pixel_t bottom)
        {
            if(m_type == baseline_type_top)
            {
                m_value = -top;
            } else if(m_type == baseline_type_bottom)
            {
                m_value = bottom;
            }
        }

      private:
        pixel_t        m_value;
        _baseline_type m_type;
    };

    struct media_features
    {
        media_type type;
        pixel_t    width; // (pixels) For continuous media, this is the width of the viewport including the size of a
                          // rendered scroll bar (if any). For paged media, this is the width of the page box.
        pixel_t height; // (pixels) The height of the targeted display area of the output device. For continuous media,
                        // this is the height of the viewport including the size of a rendered scroll bar (if any). For
                        // paged media, this is the height of the page box.
        pixel_t
            device_width; // (pixels) The width of the rendering surface of the output device. For continuous media,
                          // this is the width of the screen. For paged media, this is the width of the page sheet size.
        pixel_t device_height; // (pixels) The height of the rendering surface of the output device. For continuous
                               // media, this is the height of the screen. For paged media, this is the height of the
                               // page sheet size.
        int color; // The number of bits per color component of the output device. If the device is not a color device,
                   // the value is zero.
        int color_index; // The number of entries in the color lookup table of the output device. If the device does not
                         // use a color lookup table, the value is zero.
        int monochrome;  // The number of bits per pixel in a monochrome frame buffer. If the device is not a monochrome
                         // device, the output device value will be 0.
        pixel_t       resolution;  // The resolution of the output device (in DPI)
        media_hover   hover;       // Whether the primary pointing device can hover.
        media_hover   any_hover;   // Whether any pointing device can hover.
        media_pointer pointer;     // Accuracy of the primary pointing device.
        media_pointer any_pointer; // Accuracy of any pointing device.

        media_features()
        {
            type          = media_type_unknown;
            width         = 0;
            height        = 0;
            device_width  = 0;
            device_height = 0;
            color         = 0;
            color_index   = 0;
            monochrome    = 0;
            resolution    = 0;
            hover         = media_hover_none;
            any_hover     = media_hover_none;
            pointer       = media_pointer_none;
            any_pointer   = media_pointer_none;
        }
    };

    enum render_type
    {
        render_all,
        render_no_fixed,
        render_fixed_only,
    };

    constexpr auto split_delims_spaces = " \t\r\n\f\v";

} // namespace litehtml

#endif // LITEHTML_TYPES_H
