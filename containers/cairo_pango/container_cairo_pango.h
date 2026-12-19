#ifndef LITEBROWSER_CONTAINER_CAIRO_PANGO_H
#define LITEBROWSER_CONTAINER_CAIRO_PANGO_H

#include <litehtml.h>
#include "container_cairo.h"
#include <cairo.h>
#include <pango/pangocairo.h>
#include <pango/pango-font.h>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// Compact open-addressed string_view-searchable cache for text_width() measurements.
// Avoids temporary std::string heap allocations on lookup (C++17-compatible) and stays strictly bounded.
struct text_width_table
{
    struct entry
    {
        std::string       key;
        litehtml::pixel_t width = 0;
        std::uint64_t     hash  = 0;
        bool              used  = false;
    };

    static constexpr std::size_t kMaxEntries = 8192;

    std::vector<entry> slots;
    std::size_t        count    = 0;
    std::uint64_t      last_use = 0;

    static std::uint64_t hash_sv(std::string_view sv) noexcept
    {
        std::uint64_t h = 14695981039346656037ull;
        for(unsigned char c : sv)
        {
            h ^= c;
            h *= 1099511628211ull;
        }
        return h ? h : 1ull;
    }

    bool find(std::string_view sv, litehtml::pixel_t* out) const noexcept
    {
        if(slots.empty())
        {
            return false;
        }
        const std::uint64_t h    = hash_sv(sv);
        const std::size_t   mask = slots.size() - 1;
        std::size_t         idx  = static_cast<std::size_t>(h) & mask;
        for(;;)
        {
            const entry& e = slots[idx];
            if(!e.used)
            {
                return false;
            }
            if(e.hash == h && e.key == sv)
            {
                *out = e.width;
                return true;
            }
            idx = (idx + 1) & mask;
        }
    }

    void insert(std::string_view sv, litehtml::pixel_t width)
    {
        if(count >= kMaxEntries)
        {
            slots.clear();
            count = 0;
        }
        if(slots.empty() || (count + 1) * 10 >= slots.size() * 7)
        {
            rehash(slots.empty() ? 256 : slots.size() * 2);
        }
        const std::uint64_t h    = hash_sv(sv);
        const std::size_t   mask = slots.size() - 1;
        std::size_t         idx  = static_cast<std::size_t>(h) & mask;
        for(;;)
        {
            entry& e = slots[idx];
            if(!e.used)
            {
                e.key.assign(sv.data(), sv.size());
                e.width = width;
                e.hash  = h;
                e.used  = true;
                ++count;
                return;
            }
            if(e.hash == h && e.key == sv)
            {
                e.width = width;
                return;
            }
            idx = (idx + 1) & mask;
        }
    }

  private:
    void rehash(std::size_t new_cap)
    {
        std::vector<entry> next(new_cap);
        const std::size_t  mask = new_cap - 1;
        for(auto& e : slots)
        {
            if(!e.used)
            {
                continue;
            }
            std::size_t idx = static_cast<std::size_t>(e.hash) & mask;
            while(next[idx].used)
            {
                idx = (idx + 1) & mask;
            }
            next[idx] = std::move(e);
        }
        slots = std::move(next);
    }
};

struct cairo_font
{
    PangoFontDescription*             font;
    std::shared_ptr<text_width_table> width_cache;
    std::uint32_t                     font_key_id = 0;
    litehtml::pixel_t                 size;
    bool                              underline;
    bool                              strikeout;
    bool                              overline;
    litehtml::pixel_t                 ascent;
    litehtml::pixel_t                 descent;
    int                               underline_thickness;
    int                               underline_position;
    int                               strikethrough_thickness;
    int                               strikethrough_position;
    int                               overline_thickness;
    int                               overline_position;
    int                               decoration_style;
    litehtml::web_color               decoration_color;
};

// Pango metrics depend only on the resolved family, whole-pixel size, style and weight.
// Decoration fields are applied per font_description, so they are not part of the key.
struct font_metrics_cache_entry
{
    litehtml::font_metrics metrics; // draw_spaces is filled in per description

    int underline_position;
    int underline_thickness;
    int strikethrough_position;
    int strikethrough_thickness;
};

class container_cairo_pango : public container_cairo
{
    cairo_surface_t*      m_temp_surface;
    cairo_t*              m_temp_cr;
    // Layouts reused across text_width() and draw_text() calls so per-word measurement/painting
    // does not allocate and destroy a PangoLayout GObject for every word.
    PangoLayout*                m_text_layout              = nullptr;
    PangoFontDescription*       m_last_text_font           = nullptr;
    PangoLayout*                m_draw_layout              = nullptr;
    PangoFontDescription*       m_last_draw_font           = nullptr;
    bool                        m_draw_has_dir             = false;
    litehtml::css_direction     m_draw_dir                 = litehtml::css_direction_ltr;
    cairo_font_options_t*       m_last_draw_font_options   = nullptr;
    bool                        m_draw_font_options_dirty  = true;
    std::set<std::string>       m_all_fonts;
    cairo_font_options_t*       m_font_options             = nullptr;
    // Bounded cache of pre-shaped single-word PangoLayouts keyed by (font_key_id, dir_tag, text).
    // Eliminates redundant HarfBuzz shaping on repeated words and across scroll repaints.
    struct shaped_layout_entry
    {
        std::string       text;
        std::uint32_t     font_key_id   = 0;
        std::uint8_t      dir_tag       = 0; // 0=auto, 1=ltr, 2=rtl
        int               logical_x     = 0;
        int               logical_width = 0;
        PangoLayout*      layout        = nullptr;
        std::uint64_t     hash          = 0;
        bool              used          = false;
    };
    static constexpr std::size_t      kMaxShapedLayouts = 1024;
    static constexpr std::size_t      kShapedTableSlots = 2048; // power-of-2, max 50% load
    std::vector<shaped_layout_entry>  m_shaped_layouts;
    std::size_t                       m_shaped_layout_count = 0;
    std::uint32_t                     m_next_font_key_id    = 1;
    std::unordered_map<std::string, std::uint32_t> m_font_key_ids;

    void clear_shaped_layouts();

    // Persistent per-font-key (family:size:style:weight) text_width caches so word widths survive
    // across document reloads in long-lived containers. Strictly bounded in key count and entries.
    static constexpr std::size_t                                               kMaxWidthCacheFonts = 256;
    std::uint64_t                                                              m_width_cache_clock = 0;
    std::unordered_map<std::string, std::shared_ptr<text_width_table>>         m_text_width_caches;
    // Expensive font metrics are computed once per (family, size, style, weight).
    std::unordered_map<std::string, font_metrics_cache_entry>                  m_font_metrics_cache;

    // Shapes a text run in the resolved bidi direction litehtml computed for it. Pango's own
    // direction detection guesses from the first strong character, so a run of neutral characters
    // (generated content like "[") stays LTR and loses UAX #9 glyph mirroring.
    static void apply_text_direction(PangoLayout* layout, litehtml::css_direction direction);

  public:
    // cairo-ft keeps a process-wide cache of open FreeType faces that is not safe to use from
    // several threads at once (a face locked by one thread can be closed by another). Every
    // Pango/cairo text operation of all containers is serialized with this mutex.
    static std::recursive_mutex& text_mutex();

    container_cairo_pango();
    ~container_cairo_pango() override;
    litehtml::uint_ptr create_font(const litehtml::font_description& descr, const litehtml::document* doc,
                                   litehtml::font_metrics* fm) override;
    void               delete_font(litehtml::uint_ptr hFont) override;
    litehtml::pixel_t  text_width(const char* text, litehtml::uint_ptr hFont) override;
    void draw_text(litehtml::uint_ptr hdc, const char* text, const litehtml::draw_text_opt& opt) override;
    void draw_text_shadow(litehtml::uint_ptr hdc, const char* text, const litehtml::text_shadow_paint& shadow,
                          const litehtml::draw_text_opt& opt) override;

    // Lets a host application (e.g. a GTK-embedding container) mirror the
    // desktop's actual Xft/fontconfig antialiasing/hinting settings instead
    // of falling back to Cairo's generic defaults, which look noticeably
    // different from the rest of a themed UI.
    void set_font_options(cairo_antialias_t antialias, cairo_hint_style_t hint_style,
                          cairo_subpixel_order_t subpixel_order);

    virtual cairo_font_options_t* get_font_options()
    {
        return m_font_options;
    }
};

#endif // LITEBROWSER_CONTAINER_CAIRO_PANGO_H
