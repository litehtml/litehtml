#ifndef LITEBROWSER_CONTAINER_CAIRO_PANGO_H
#define LITEBROWSER_CONTAINER_CAIRO_PANGO_H

#include <litehtml.h>
#include "container_cairo.h"
#include <cairo.h>
#include <pango/pangocairo.h>
#include <pango/pango-font.h>
#include <mutex>
#include <set>
#include <unordered_map>

struct cairo_font
{
    PangoFontDescription* font;
    litehtml::pixel_t     size;
    bool                  underline;
    bool                  strikeout;
    bool                  overline;
    litehtml::pixel_t     ascent;
    litehtml::pixel_t     descent;
    int                   underline_thickness;
    int                   underline_position;
    int                   strikethrough_thickness;
    int                   strikethrough_position;
    int                   overline_thickness;
    int                   overline_position;
    int                   decoration_style;
    litehtml::web_color   decoration_color;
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
    // One layout reused by text_width(). Creating a PangoLayout per measurement is a significant
    // part of the style computation cost on text-heavy documents.
    PangoLayout*          m_text_layout = nullptr;
    std::set<std::string> m_all_fonts;
    cairo_font_options_t* m_font_options = nullptr;
    // text_width measurements are expensive (Pango layout + itemization), and the same
    // (font, text) pair is measured many times: whitespace nodes and repeated strings
    // dominate. Cache per font handle so stale entries can be evicted in delete_font.
    std::unordered_map<litehtml::uint_ptr, std::unordered_map<std::string, litehtml::pixel_t>> m_text_width_cache;
    // Expensive font metrics are computed once per (family, size, style, weight).
    std::unordered_map<std::string, font_metrics_cache_entry> m_font_metrics_cache;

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
