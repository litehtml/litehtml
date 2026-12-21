#include <array>
#include <cmath>
#include <fontconfig/fontconfig.h>
#include <pango/pangofc-fontmap.h>
#include "container_cairo_pango.h"

std::recursive_mutex& container_cairo_pango::text_mutex()
{
    static std::recursive_mutex mutex;
    return mutex;
}

container_cairo_pango::container_cairo_pango()
{
    std::lock_guard<std::recursive_mutex> lock(text_mutex());
    PangoFontMap* fontmap = pango_cairo_font_map_new_for_font_type(CAIRO_FONT_TYPE_FT);
    if(fontmap)
    {
        // Give this font map its own FcConfig. Pango normally leaves the config NULL, which
        // delegates every fontconfig operation (family listing, font matching, ...) to
        // fontconfig's global "current config". That global config is never freed, so all of the
        // caches it accumulates are reported as leaks. With a dedicated config, the caches live in
        // this config and are released when the font map is finalized by the destructor.
        FcConfig*  current   = FcConfigGetCurrent();
        FcFontSet* app_fonts = current ? FcConfigGetFonts(current, FcSetApplication) : nullptr;
        if(app_fonts && app_fonts->nfont > 0)
        {
            // A custom config (e.g. FOR_TESTING test fonts) is installed; keep using it.
            pango_fc_font_map_set_config(PANGO_FC_FONT_MAP(fontmap), current);
        } else
        {
            FcConfig* config = FcInitLoadConfigAndFonts();
            if(config)
            {
                pango_fc_font_map_set_config(PANGO_FC_FONT_MAP(fontmap), config);
                FcConfigDestroy(config);
            }
        }
        pango_cairo_font_map_set_default(PANGO_CAIRO_FONT_MAP(fontmap));
        g_object_unref(fontmap);
    }

    m_temp_surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 2, 2);
    m_temp_cr      = cairo_create(m_temp_surface);
    cairo_save(m_temp_cr);
    PangoLayout*      layout  = pango_cairo_create_layout(m_temp_cr);
    PangoContext*     context = pango_layout_get_context(layout);
    PangoFontFamily** families;
    int               n;
    pango_context_list_families(context, &families, &n);
    for(int i = 0; i < n; i++)
    {
        PangoFontFamily* family = families[i];
        if(!PANGO_IS_FONT_FAMILY(family))
        {
            continue;
        }
        std::string font_name = pango_font_family_get_name(family);
        litehtml::lcase(font_name);
        m_all_fonts.insert(font_name);
    }
    g_free(families);
    cairo_restore(m_temp_cr);
    g_object_unref(layout);
}

void container_cairo_pango::clear_shaped_layouts()
{
    for(auto& e : m_shaped_layouts)
    {
        if(e.layout)
        {
            g_object_unref(e.layout);
            e.layout = nullptr;
        }
        e.used = false;
        e.text.clear();
    }
    m_shaped_layout_count = 0;
}

container_cairo_pango::~container_cairo_pango()
{
    std::lock_guard<std::recursive_mutex> lock(text_mutex());
    clear_images();
    clear_shaped_layouts();
    if(m_text_layout)
    {
        g_object_unref(m_text_layout);
    }
    if(m_draw_layout)
    {
        g_object_unref(m_draw_layout);
    }
    cairo_surface_destroy(m_temp_surface);
    cairo_destroy(m_temp_cr);
    if(m_font_options)
    {
        cairo_font_options_destroy(m_font_options);
    }
    pango_cairo_font_map_set_default(nullptr);
}

void container_cairo_pango::set_font_options(cairo_antialias_t antialias, cairo_hint_style_t hint_style,
                                             cairo_subpixel_order_t subpixel_order)
{
    if(!m_font_options)
    {
        m_font_options = cairo_font_options_create();
    }
    cairo_font_options_set_antialias(m_font_options, antialias);
    cairo_font_options_set_hint_style(m_font_options, hint_style);
    cairo_font_options_set_subpixel_order(m_font_options, subpixel_order);
    m_draw_font_options_dirty = true;
}

litehtml::uint_ptr container_cairo_pango::create_font(const litehtml::font_description& exact_descr,
                                                      const litehtml::document* doc, litehtml::font_metrics* fm)
{
    // This container renders whole-pixel font sizes.
    std::lock_guard<std::recursive_mutex> lock(text_mutex());

    litehtml::font_description descr = exact_descr;
    descr.size                       = std::round(descr.size.value());

    litehtml::string_vector tokens;
    litehtml::split_string(descr.family, tokens, ",");
    std::string fonts;

    for(auto& font : tokens)
    {
        litehtml::trim(font, " \t\r\n\f\v\"\'");
        constexpr auto font_family_strings =
            litehtml::split_css_values<5>("serif;sans-serif;monospace;cursive;fantasy");
        if(litehtml::css_values(font_family_strings).has(font))
        {
            fonts = font + ",";
            break;
        }
        litehtml::lcase(font);
        if(m_all_fonts.find(font) != m_all_fonts.end())
        {
            fonts  = font;
            fonts += ',';
            break;
        }
    }

    if(fonts.empty())
    {
        fonts = "serif,";
    }

    std::string key  = fonts;
    key             += ':';
    key             += std::to_string(static_cast<int>(descr.size));
    key             += ':';
    key             += std::to_string(static_cast<int>(descr.style));
    key             += ':';
    key             += std::to_string(descr.weight);

    cairo_font* ret = nullptr;

    if(fm)
    {
        auto it = m_font_metrics_cache.find(key);
        if(it == m_font_metrics_cache.end())
        {
            font_metrics_cache_entry entry{};

            PangoFontDescription* desc = pango_font_description_from_string(fonts.c_str());
            pango_font_description_set_absolute_size(desc, descr.size * PANGO_SCALE);
            if(descr.style == litehtml::font_style_italic)
            {
                pango_font_description_set_style(desc, PANGO_STYLE_ITALIC);
            } else
            {
                pango_font_description_set_style(desc, PANGO_STYLE_NORMAL);
            }
            pango_font_description_set_weight(desc, static_cast<PangoWeight>(descr.weight));

            cairo_save(m_temp_cr);
            PangoLayout*   layout   = pango_cairo_create_layout(m_temp_cr);
            PangoContext*  context  = pango_layout_get_context(layout);
            PangoLanguage* language = pango_language_get_default();
            pango_layout_set_font_description(layout, desc);
            PangoFontMetrics* metrics = pango_context_get_metrics(context, desc, language);

            entry.metrics.font_size   = descr.size;
            entry.metrics.ascent      = PANGO_PIXELS(static_cast<double>(pango_font_metrics_get_ascent(metrics)));
            entry.metrics.height      = PANGO_PIXELS(static_cast<double>(pango_font_metrics_get_height(metrics)));
            entry.metrics.descent     = entry.metrics.height - entry.metrics.ascent;
            entry.metrics.x_height    = entry.metrics.height;
            entry.metrics.sub_shift   = descr.size / 5;
            entry.metrics.super_shift = descr.size / 3;

            pango_layout_set_text(layout, "x", 1);

            PangoRectangle ink_rect;
            PangoRectangle logical_rect;
            pango_layout_get_pixel_extents(layout, &ink_rect, &logical_rect);
            entry.metrics.x_height = ink_rect.height;
            if(entry.metrics.x_height == entry.metrics.height)
            {
                entry.metrics.x_height = entry.metrics.x_height * 4 / 5;
            }

            pango_layout_set_text(layout, "0", 1);

            pango_layout_get_pixel_extents(layout, &ink_rect, &logical_rect);
            entry.metrics.ch_width = logical_rect.width;

            entry.underline_position      = pango_font_metrics_get_underline_position(metrics);
            entry.underline_thickness     = pango_font_metrics_get_underline_thickness(metrics);
            entry.strikethrough_position  = pango_font_metrics_get_strikethrough_position(metrics);
            entry.strikethrough_thickness = pango_font_metrics_get_strikethrough_thickness(metrics);

            cairo_restore(m_temp_cr);
            g_object_unref(layout);
            pango_font_metrics_unref(metrics);
            pango_font_description_free(desc);

            it = m_font_metrics_cache.emplace(key, entry).first;
        }

        const font_metrics_cache_entry& entry = it->second;

        *fm             = entry.metrics;
        fm->draw_spaces = (descr.decoration_line != litehtml::text_decoration_line_none);

        PangoFontDescription* desc = pango_font_description_from_string(fonts.c_str());
        pango_font_description_set_absolute_size(desc, descr.size * PANGO_SCALE);
        if(descr.style == litehtml::font_style_italic)
        {
            pango_font_description_set_style(desc, PANGO_STYLE_ITALIC);
        } else
        {
            pango_font_description_set_style(desc, PANGO_STYLE_NORMAL);
        }
        pango_font_description_set_weight(desc, static_cast<PangoWeight>(descr.weight));

        ret                   = new cairo_font;
        ret->font             = desc;
        auto wcit             = m_text_width_caches.find(key);
        if(wcit == m_text_width_caches.end())
        {
            if(m_text_width_caches.size() >= kMaxWidthCacheFonts)
            {
                auto victim = m_text_width_caches.begin();
                for(auto cur = m_text_width_caches.begin(); cur != m_text_width_caches.end(); ++cur)
                {
                    if(cur->second->last_use < victim->second->last_use)
                    {
                        victim = cur;
                    }
                }
                m_text_width_caches.erase(victim);
            }
            wcit = m_text_width_caches.emplace(key, std::make_shared<text_width_table>()).first;
        }
        wcit->second->last_use = ++m_width_cache_clock;
        ret->width_cache       = wcit->second;
        auto [kit, inserted]   = m_font_key_ids.emplace(key, m_next_font_key_id);
        if(inserted)
        {
            ++m_next_font_key_id;
        }
        ret->font_key_id = kit->second;
        ret->size        = descr.size;
        ret->strikeout        = (descr.decoration_line & litehtml::text_decoration_line_line_through) != 0;
        ret->underline        = (descr.decoration_line & litehtml::text_decoration_line_underline) != 0;
        ret->overline         = (descr.decoration_line & litehtml::text_decoration_line_overline) != 0;
        ret->ascent           = fm->ascent;
        ret->descent          = fm->descent;
        ret->decoration_color = descr.decoration_color;
        ret->decoration_style = descr.decoration_style;

        auto thinkness = descr.decoration_thickness;
        if(!thinkness.is_predefined())
        {
            litehtml::css_length one_em(1.0, litehtml::css_units_em);
            doc->cvt_units(one_em, *fm, 0);
            doc->cvt_units(thinkness, *fm, static_cast<int>(one_em.val()));
        }

        ret->underline_position = -entry.underline_position;
        if(thinkness.is_predefined())
        {
            ret->underline_thickness = entry.underline_thickness;
        } else
        {
            ret->underline_thickness = static_cast<int>(thinkness.val() * PANGO_SCALE);
        }
        pango_quantize_line_geometry(&ret->underline_thickness, &ret->underline_position);
        ret->underline_thickness = PANGO_PIXELS(ret->underline_thickness);
        ret->underline_position  = PANGO_PIXELS(ret->underline_position);

        ret->strikethrough_position = entry.strikethrough_position;
        if(thinkness.is_predefined())
        {
            ret->strikethrough_thickness = entry.strikethrough_thickness;
        } else
        {
            ret->strikethrough_thickness = static_cast<int>(thinkness.val() * PANGO_SCALE);
        }
        pango_quantize_line_geometry(&ret->strikethrough_thickness, &ret->strikethrough_position);
        ret->strikethrough_thickness = PANGO_PIXELS(ret->strikethrough_thickness);
        ret->strikethrough_position  = PANGO_PIXELS(ret->strikethrough_position);

        ret->overline_position = pango_units_from_double(fm->ascent);
        if(thinkness.is_predefined())
        {
            ret->overline_thickness = entry.underline_thickness;
        } else
        {
            ret->overline_thickness = static_cast<int>(thinkness.val() * PANGO_SCALE);
        }
        pango_quantize_line_geometry(&ret->overline_thickness, &ret->overline_position);
        ret->overline_thickness = PANGO_PIXELS(ret->overline_thickness);
        ret->overline_position  = PANGO_PIXELS(ret->overline_position);
    }

    return reinterpret_cast<litehtml::uint_ptr>(ret);
}

void container_cairo_pango::delete_font(litehtml::uint_ptr hFont)
{
    std::lock_guard<std::recursive_mutex> lock(text_mutex());
    auto* fnt = reinterpret_cast<cairo_font*>(hFont);
    if(fnt)
    {
        if(m_last_text_font == fnt->font)
        {
            m_last_text_font = nullptr;
        }
        if(m_last_draw_font == fnt->font)
        {
            m_last_draw_font = nullptr;
        }
        pango_font_description_free(fnt->font);
        delete fnt;
    }
}

litehtml::pixel_t container_cairo_pango::text_width(const char* text, litehtml::uint_ptr hFont)
{
    if(!text || !*text)
    {
        return 0;
    }
    std::lock_guard<std::recursive_mutex> lock(text_mutex());
    auto* fnt = reinterpret_cast<cairo_font*>(hFont);
    if(!fnt)
    {
        return 0;
    }

    const std::string_view sv(text);
    litehtml::pixel_t      cached = 0;
    if(fnt->width_cache && fnt->width_cache->find(sv, &cached))
    {
        return cached;
    }

    if(!m_text_layout)
    {
        m_text_layout = pango_cairo_create_layout(m_temp_cr);
        pango_cairo_update_layout(m_temp_cr, m_text_layout);
    }
    PangoLayout* layout = m_text_layout;
    if(m_last_text_font != fnt->font)
    {
        pango_layout_set_font_description(layout, fnt->font);
        m_last_text_font = fnt->font;
    }

    pango_layout_set_text(layout, sv.data(), static_cast<int>(sv.size()));

    int x_width = 0;
    pango_layout_get_pixel_size(layout, &x_width, nullptr);

    const auto width = static_cast<litehtml::pixel_t>(x_width);
    // Cache short and medium strings; very long text is measured once and retaining a copy would
    // only cost memory.
    if(fnt->width_cache && sv.size() <= 512)
    {
        fnt->width_cache->insert(sv, width);
    }
    return width;
}

enum class draw_type
{
    DRAW_OVERLINE,
    DRAW_STRIKETHROUGH,
    DRAW_UNDERLINE
};

static inline void draw_single_line(cairo_t* cr, litehtml::pixel_t x, litehtml::pixel_t y, litehtml::pixel_t width,
                                    int thickness, draw_type type)
{
    double top = 0;
    switch(type)
    {
    case draw_type::DRAW_UNDERLINE:
        top = y + static_cast<float>(thickness) / 2.0f;
        break;
    case draw_type::DRAW_OVERLINE:
        top = y - static_cast<float>(thickness) / 2.0f;
        break;
    case draw_type::DRAW_STRIKETHROUGH:
        top = y + 0.5f;
        break;
    default:
        top = y;
        break;
    }
    cairo_move_to(cr, x, top);
    cairo_line_to(cr, x + width, top);
}

static void draw_solid_line(cairo_t* cr, litehtml::pixel_t x, litehtml::pixel_t y, litehtml::pixel_t width,
                            int thickness, draw_type type, litehtml::web_color& color)
{
    draw_single_line(cr, x, y, width, thickness, type);

    cairo_set_source_rgba(cr, static_cast<double>(color.red) / 255.0, static_cast<double>(color.green) / 255.0,
                          static_cast<double>(color.blue) / 255.0, static_cast<double>(color.alpha) / 255.0);
    cairo_set_line_width(cr, thickness);
    cairo_stroke(cr);
}

static void draw_dotted_line(cairo_t* cr, litehtml::pixel_t x, litehtml::pixel_t y, litehtml::pixel_t width,
                             int thickness, draw_type type, litehtml::web_color& color)
{
    draw_single_line(cr, x, y, width, thickness, type);

    std::array<double, 2> dashes{0, thickness * 2.0};
    if(thickness == 1)
    {
        dashes[1] += thickness / 2.0;
    }
    cairo_set_line_width(cr, thickness);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_dash(cr, dashes.data(), 2, x);

    cairo_set_source_rgba(cr, static_cast<double>(color.red) / 255.0, static_cast<double>(color.green) / 255.0,
                          static_cast<double>(color.blue) / 255.0, static_cast<double>(color.alpha) / 255.0);
    cairo_stroke(cr);
}

static void draw_dashed_line(cairo_t* cr, litehtml::pixel_t x, litehtml::pixel_t y, litehtml::pixel_t width,
                             int thickness, draw_type type, litehtml::web_color& color)
{
    draw_single_line(cr, x, y, width, thickness, type);

    std::array<double, 2> dashes{thickness * 2.0, thickness * 3.0};
    cairo_set_line_width(cr, thickness);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_dash(cr, dashes.data(), 2, x);

    cairo_set_source_rgba(cr, static_cast<double>(color.red) / 255.0, static_cast<double>(color.green) / 255.0,
                          static_cast<double>(color.blue) / 255.0, static_cast<double>(color.alpha) / 255.0);
    cairo_stroke(cr);
}

static void draw_wavy_line(cairo_t* cr, litehtml::pixel_t x, litehtml::pixel_t y, litehtml::pixel_t width,
                           int thickness, draw_type type, litehtml::web_color& color)
{
    int h_pad        = 1;
    int brush_height = static_cast<int>(thickness) * 3 + h_pad * 2;
    int brush_width  = brush_height * 2 - 2 * static_cast<int>(thickness);

    double top;
    switch(type)
    {
    case draw_type::DRAW_UNDERLINE:
        top = y + static_cast<float>(brush_height) / 2.0f;
        break;
    case draw_type::DRAW_OVERLINE:
        top = y - static_cast<float>(brush_height) / 2.0f;
        break;
    default:
        top = y;
        break;
    }

    cairo_surface_t* brush_surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, brush_width, brush_height);
    cairo_t*         brush_cr      = cairo_create(brush_surface);

    cairo_set_source_rgba(brush_cr, static_cast<double>(color.red) / 255.0, static_cast<double>(color.green) / 255.0,
                          static_cast<double>(color.blue) / 255.0, static_cast<double>(color.alpha) / 255.0);
    cairo_set_line_width(brush_cr, thickness);
    double w = thickness / 2.0;
    cairo_move_to(brush_cr, 0, brush_height - static_cast<float>(thickness) / 2.0f - h_pad);
    cairo_line_to(brush_cr, w, brush_height - static_cast<float>(thickness) / 2.0f - h_pad);
    cairo_line_to(brush_cr, brush_width / 2.0f - w, static_cast<float>(thickness) / 2.0f + h_pad);
    cairo_line_to(brush_cr, brush_width / 2.0f + w, static_cast<float>(thickness) / 2.0f + h_pad);
    cairo_line_to(brush_cr, brush_width - w, brush_height - static_cast<float>(thickness) / 2.0f - h_pad);
    cairo_line_to(brush_cr, brush_width, brush_height - static_cast<float>(thickness) / 2.0f - h_pad);
    cairo_stroke(brush_cr);
    cairo_destroy(brush_cr);

    cairo_pattern_t* pattern = cairo_pattern_create_for_surface(brush_surface);
    cairo_pattern_set_extend(pattern, CAIRO_EXTEND_REPEAT);
    cairo_matrix_t patterm_matrix;
    cairo_matrix_init_translate(&patterm_matrix, 0, -top + brush_height / 2.0f);
    cairo_pattern_set_matrix(pattern, &patterm_matrix);
    cairo_set_source(cr, pattern);

    cairo_set_line_width(cr, brush_height);
    cairo_move_to(cr, x, top);
    cairo_line_to(cr, x + width, top);
    cairo_stroke(cr);

    cairo_pattern_destroy(pattern);
    cairo_surface_destroy(brush_surface);
}

static void draw_double_line(cairo_t* cr, litehtml::pixel_t x, litehtml::pixel_t y, litehtml::pixel_t width,
                             int thickness, draw_type type, litehtml::web_color& color)
{
    cairo_set_line_width(cr, thickness);
    double top1;
    double top2;
    switch(type)
    {
    case draw_type::DRAW_UNDERLINE:
        top1 = y + static_cast<float>(thickness) / 2.0f;
        top2 = top1 + static_cast<float>(thickness) + static_cast<float>(thickness) / 2.0 + 0.5;
        break;
    case draw_type::DRAW_OVERLINE:
        top1 = y - static_cast<float>(thickness) / 2.0f;
        top2 = top1 - static_cast<float>(thickness) - static_cast<float>(thickness) / 2.0f - 0.5f;
        break;
    case draw_type::DRAW_STRIKETHROUGH:
        top1 = y - static_cast<float>(thickness) + 0.5f;
        top2 = y + static_cast<float>(thickness) + 0.5f;
        break;
    default:
        top1 = y;
        top2 = y;
        break;
    }
    cairo_move_to(cr, x, top1);
    cairo_line_to(cr, x + width, top1);
    cairo_stroke(cr);
    cairo_move_to(cr, x, top2);
    cairo_line_to(cr, x + width, top2);
    cairo_set_source_rgba(cr, static_cast<double>(color.red) / 255.0, static_cast<double>(color.green) / 255.0,
                          static_cast<double>(color.blue) / 255.0, static_cast<double>(color.alpha) / 255.0);
    cairo_stroke(cr);
}

void container_cairo_pango::draw_text_shadow(litehtml::uint_ptr hdc, const char* text,
                                             const litehtml::text_shadow_paint& shadow,
                                             const litehtml::draw_text_opt&       opt)
{
    if(!hdc || !text || !*text || !opt.font || shadow.color.alpha == 0)
    {
        return;
    }
    std::lock_guard<std::recursive_mutex> lock(text_mutex());
    auto* fnt = reinterpret_cast<cairo_font*>(opt.font);
    auto* cr  = reinterpret_cast<cairo_t*>(hdc);

    // Create the layout on the unscaled temporary context so Pango advances match text_width(),
    // which measures in CSS pixels at the same context scale. The target context scales the
    // painted glyphs to device resolution without changing their measured advance widths.
    PangoLayout* layout = pango_cairo_create_layout(m_temp_cr);
    pango_layout_set_font_description(layout, fnt->font);
    pango_layout_set_text(layout, text, -1);
    if(opt.direction)
    {
        apply_text_direction(layout, *opt.direction);
    }

    auto* font_options = get_font_options();
    if(font_options)
    {
        auto* ctx = pango_layout_get_context(layout);
        pango_cairo_context_set_font_options(ctx, font_options);
    }

    PangoRectangle ink_rect, logical_rect;
    pango_layout_get_pixel_extents(layout, &ink_rect, &logical_rect);

    const double base_x = static_cast<double>(opt.pos.left()) + logical_rect.x + static_cast<double>(shadow.x);
    const double base_y = static_cast<double>(opt.pos.top()) + static_cast<double>(shadow.y);
    const double blur   = std::clamp(static_cast<double>(shadow.blur), 0.0, 64.0);
    const int    blur_radius = blur > 0.0 ? std::max(1, static_cast<int>(std::lround(blur / 2.0))) : 0;

    if(blur_radius == 0)
    {
        cairo_save(cr);
        apply_clip(cr, opt.clip);
        set_color(cr, shadow.color);
        cairo_move_to(cr, base_x, base_y);
        pango_cairo_show_layout(cr, layout);
        cairo_restore(cr);
        g_object_unref(layout);
        return;
    }

    const int pad = blur_radius * 3 + 2;
    const int w   = ink_rect.width + pad * 2;
    const int h   = ink_rect.height + pad * 2;
    if(w <= 0 || h <= 0 || w > 4096 || h > 4096 || static_cast<long long>(w) * h > 4ll * 1024 * 1024)
    {
        g_object_unref(layout);
        return;
    }

    cairo_surface_t* mask = cairo_image_surface_create(CAIRO_FORMAT_A8, w, h);
    if(cairo_surface_status(mask) != CAIRO_STATUS_SUCCESS)
    {
        cairo_surface_destroy(mask);
        g_object_unref(layout);
        return;
    }
    cairo_t* mask_cr = cairo_create(mask);
    cairo_set_source_rgba(mask_cr, 1.0, 1.0, 1.0, 1.0);
    cairo_move_to(mask_cr, static_cast<double>(pad - ink_rect.x), static_cast<double>(pad - ink_rect.y));
    pango_cairo_update_layout(mask_cr, layout);
    pango_cairo_show_layout(mask_cr, layout);
    cairo_destroy(mask_cr);

    cairo_surface_flush(mask);
    blur_a8_surface(mask, blur_radius);

    cairo_save(cr);
    apply_clip(cr, opt.clip);
    set_color(cr, shadow.color);
    cairo_mask_surface(cr, mask, base_x + ink_rect.x - pad, base_y + ink_rect.y - pad);
    cairo_restore(cr);

    cairo_surface_destroy(mask);
    g_object_unref(layout);
}

void container_cairo_pango::apply_text_direction(PangoLayout* layout, litehtml::css_direction direction)
{
    pango_layout_set_auto_dir(layout, FALSE);
    PangoContext* ctx = pango_layout_get_context(layout);
    pango_context_set_base_dir(ctx, direction == litehtml::css_direction_rtl ? PANGO_DIRECTION_RTL
                                                                             : PANGO_DIRECTION_LTR);
    pango_layout_context_changed(layout);
}

void container_cairo_pango::draw_text(litehtml::uint_ptr hdc, const char* text, const litehtml::draw_text_opt& opt)
{
    if(!hdc || !opt.font || !text || !*text)
    {
        return;
    }
    std::lock_guard<std::recursive_mutex> lock(text_mutex());
    auto* fnt = reinterpret_cast<cairo_font*>(opt.font);
    auto* cr  = reinterpret_cast<cairo_t*>(hdc);
    cairo_save(cr);

    apply_clip(cr, opt.clip);

    set_color(cr, opt.color);

    litehtml::web_color decoration_color = opt.color;

    auto* font_options = get_font_options();
    if(font_options != m_last_draw_font_options || m_draw_font_options_dirty)
    {
        clear_shaped_layouts();
        if(m_draw_layout)
        {
            auto* ctx = pango_layout_get_context(m_draw_layout);
            pango_cairo_context_set_font_options(ctx, font_options);
            pango_layout_context_changed(m_draw_layout);
        }
        m_last_draw_font_options  = font_options;
        m_draw_font_options_dirty = false;
    }

    const std::string_view sv(text ? text : "");
    const std::uint8_t     dir_tag =
        !opt.direction ? 0u : (*opt.direction == litehtml::css_direction_rtl ? 2u : 1u);

    PangoLayout* layout        = nullptr;
    int          logical_x     = 0;
    int          logical_width = 0;

    if(fnt->font_key_id != 0 && !sv.empty() && sv.size() <= 64)
    {
        if(m_shaped_layouts.empty())
        {
            m_shaped_layouts.resize(kShapedTableSlots);
        }
        std::uint64_t h = text_width_table::hash_sv(sv);
        h ^= static_cast<std::uint64_t>(fnt->font_key_id) * 0x9e3779b97f4a7c15ull;
        h ^= static_cast<std::uint64_t>(dir_tag) * 0xbf58476d1ce4e5b9ull;
        if(h == 0)
        {
            h = 1;
        }
        const std::size_t mask = kShapedTableSlots - 1;
        std::size_t       idx  = static_cast<std::size_t>(h) & mask;
        for(;;)
        {
            auto& e = m_shaped_layouts[idx];
            if(!e.used)
            {
                if(m_shaped_layout_count >= kMaxShapedLayouts)
                {
                    clear_shaped_layouts();
                    idx = static_cast<std::size_t>(h) & mask;
                }
                auto& slot       = m_shaped_layouts[idx];
                PangoLayout* nl  = pango_cairo_create_layout(m_temp_cr);
                pango_layout_set_font_description(nl, fnt->font);
                if(opt.direction)
                {
                    apply_text_direction(nl, *opt.direction);
                }
                if(font_options)
                {
                    auto* ctx = pango_layout_get_context(nl);
                    pango_cairo_context_set_font_options(ctx, font_options);
                }
                pango_layout_set_text(nl, sv.data(), static_cast<int>(sv.size()));
                PangoRectangle logical_rect;
                pango_layout_get_pixel_extents(nl, nullptr, &logical_rect);
                slot.text.assign(sv.data(), sv.size());
                slot.font_key_id   = fnt->font_key_id;
                slot.dir_tag       = dir_tag;
                slot.logical_x     = logical_rect.x;
                slot.logical_width = logical_rect.width;
                slot.layout        = nl;
                slot.hash          = h;
                slot.used          = true;
                ++m_shaped_layout_count;
                layout        = nl;
                logical_x     = slot.logical_x;
                logical_width = slot.logical_width;
                break;
            }
            if(e.hash == h && e.font_key_id == fnt->font_key_id && e.dir_tag == dir_tag && e.text == sv)
            {
                layout        = e.layout;
                logical_x     = e.logical_x;
                logical_width = e.logical_width;
                break;
            }
            idx = (idx + 1) & mask;
        }
    } else
    {
        // Reuse a scratch layout for empty or very long runs (>64 bytes).
        if(!m_draw_layout)
        {
            m_draw_layout    = pango_cairo_create_layout(m_temp_cr);
            m_last_draw_font = nullptr;
            m_draw_has_dir   = false;
            if(font_options)
            {
                auto* ctx = pango_layout_get_context(m_draw_layout);
                pango_cairo_context_set_font_options(ctx, font_options);
            }
        }
        layout = m_draw_layout;
        if(m_last_draw_font != fnt->font)
        {
            pango_layout_set_font_description(layout, fnt->font);
            m_last_draw_font = fnt->font;
        }
        if(opt.direction)
        {
            if(!m_draw_has_dir || m_draw_dir != *opt.direction)
            {
                apply_text_direction(layout, *opt.direction);
                m_draw_has_dir = true;
                m_draw_dir     = *opt.direction;
            }
        } else if(m_draw_has_dir)
        {
            pango_layout_set_auto_dir(layout, TRUE);
            PangoContext* ctx = pango_layout_get_context(layout);
            pango_context_set_base_dir(ctx, PANGO_DIRECTION_LTR);
            pango_layout_context_changed(layout);
            m_draw_has_dir = false;
        }
        pango_layout_set_text(layout, sv.data(), static_cast<int>(sv.size()));
        PangoRectangle logical_rect;
        pango_layout_get_pixel_extents(layout, nullptr, &logical_rect);
        logical_x     = logical_rect.x;
        logical_width = logical_rect.width;
    }

    litehtml::pixel_t text_baseline = opt.pos.height - fnt->descent;

    litehtml::pixel_t x = opt.pos.left() + logical_x;
    litehtml::pixel_t y = opt.pos.top();

    cairo_move_to(cr, x, y);
    pango_cairo_show_layout(cr, layout);

    litehtml::pixel_t tw = 0;

    if(fnt->underline || fnt->strikeout || fnt->overline)
    {
        tw = static_cast<litehtml::pixel_t>(logical_width);
    }

    if(!fnt->decoration_color.is_current_color)
    {
        decoration_color = fnt->decoration_color;
    }

    std::array<decltype(&draw_solid_line), litehtml::text_decoration_style_max> draw_funcs{
        draw_solid_line,  // text_decoration_style_solid
        draw_double_line, // text_decoration_style_double
        draw_dotted_line, // text_decoration_style_dotted
        draw_dashed_line, // text_decoration_style_dashed
        draw_wavy_line,   // text_decoration_style_wavy
    };

    if(fnt->underline)
    {
        draw_funcs[fnt->decoration_style](cr, x, opt.pos.top() + text_baseline + fnt->underline_position, tw,
                                          fnt->underline_thickness, draw_type::DRAW_UNDERLINE, decoration_color);
    }

    if(fnt->strikeout)
    {
        draw_funcs[fnt->decoration_style](cr, x, opt.pos.top() + text_baseline - fnt->strikethrough_position, tw,
                                          fnt->strikethrough_thickness, draw_type::DRAW_STRIKETHROUGH,
                                          decoration_color);
    }

    if(fnt->overline)
    {
        draw_funcs[fnt->decoration_style](cr, x, opt.pos.top() + text_baseline - fnt->overline_position, tw,
                                          fnt->overline_thickness, draw_type::DRAW_OVERLINE, decoration_color);
    }

    cairo_restore(cr);
}
