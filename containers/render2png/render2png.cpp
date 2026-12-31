#include "render2png.h"
#include "container_cairo_pango.h"
#include "svg.h"
#include <litehtml/url.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <gdk/gdk.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <cairo.h>
#include <fontconfig/fontconfig.h>
#include <sstream>
#include <fstream>
#include <locale>
#include "cairo_images_cache.h"

namespace fs = std::filesystem;
using litehtml::operator""_px;

namespace html2png
{
    class html_config
    {
        std::map<std::string, std::string> m_data;

      public:
        explicit html_config(const std::string& html_file)
        {
            fs::path cfg_path = html_file + ".cfg";
            if(exists(cfg_path))
            {
                std::ifstream infile(cfg_path);
                if(infile.is_open())
                {
                    for(std::string line; std::getline(infile, line);)
                    {
                        auto parts = litehtml::split_string(line, ":");
                        if(parts.size() == 2)
                        {
                            m_data.emplace(litehtml::trim(parts[0], litehtml::split_delims_spaces),
                                           litehtml::trim(parts[1], litehtml::split_delims_spaces));
                        }
                    }
                }
            }
        }

        int get_int(const std::string& key, int default_value)
        {
            auto iter = m_data.find(key);
            if(iter != m_data.end())
            {
                return std::stoi(iter->second);
            }
            return default_value;
        }

        double get_double(const std::string& key, double default_value)
        {
            auto iter = m_data.find(key);
            if(iter != m_data.end())
            {
                return std::stod(iter->second);
            }
            return default_value;
        }

        std::string get_string(const std::string& key, const std::string& default_value)
        {
            auto iter = m_data.find(key);
            if(iter != m_data.end())
            {
                return iter->second;
            }
            return default_value;
        }

        bool has_key(const std::string& key) const
        {
            return m_data.find(key) != m_data.end();
        }

        bool get_bool(const std::string& key, bool default_value)
        {
            auto iter = m_data.find(key);
            if(iter != m_data.end())
            {
                if(iter->second == "true")
                {
                    return true;
                }
                if(iter->second == "false")
                {
                    return false;
                }
            }
            return default_value;
        }
    };

    // Case mapping based on the C.UTF-8 locale. The global locale is never changed, so the result does not depend
    // on the environment the tests run in.
    class wchar_case_mapper : public container_cairo::text_case_mapper
    {
        std::locale m_locale;

        static std::locale make_locale()
        {
            try
            {
                return std::locale("C.UTF-8");
            }
            catch(const std::runtime_error&)
            {
                return std::locale::classic();
            }
        }

        const std::ctype<wchar_t>& ctype() const
        {
            return std::use_facet<std::ctype<wchar_t>>(m_locale);
        }

      public:
        wchar_case_mapper() :
            m_locale(make_locale())
        {
        }

        bool is_word_char(char32_t ch) const override
        {
            if(ch > WCHAR_MAX)
            {
                return text_case_mapper::is_word_char(ch);
            }
            return ctype().is(std::ctype_base::alnum, static_cast<wchar_t>(ch)) || text_case_mapper::is_word_char(ch);
        }

      protected:
        char32_t upper(char32_t ch) const override
        {
            return ch > WCHAR_MAX ? ch : static_cast<char32_t>(ctype().toupper(static_cast<wchar_t>(ch)));
        }
        char32_t lower(char32_t ch) const override
        {
            return ch > WCHAR_MAX ? ch : static_cast<char32_t>(ctype().tolower(static_cast<wchar_t>(ch)));
        }
    };

    class container : public container_cairo_pango
    {
        std::string        m_base_path;
        converter*         m_converter;
        cairo_images_cache m_images;

      public:
        explicit container(const std::string& base_path, converter* cvt) :
            m_base_path(base_path),
            m_converter(cvt)
        {
        }

        void set_caption([[maybe_unused]] const char* caption) override {}

        void transform_text(std::string& text, litehtml::text_transform tt) override
        {
            static const wchar_case_mapper mapper;
            apply_text_transform(text, tt, mapper);
        }

        std::string urlDecode(const std::string& SRC)
        {
            std::string ret;
            char        ch;
            uint32_t    i, ii;
            for(i = 0; i < static_cast<uint32_t>(SRC.length()); i++)
            {
                if(SRC[i] == '%')
                {
                    sscanf(SRC.substr(i + 1, 2).c_str(), "%x", &ii);
                    ch   = static_cast<char>(ii);
                    ret += ch;
                    i    = i + 2;
                } else
                {
                    ret += SRC[i];
                }
            }
            return (ret);
        }
        std::string data_url_media_type(const std::string& url)
        {
            const auto comma = url.find(',');
            if(comma == std::string::npos)
            {
                return {};
            }
            std::string media = url.substr(5, comma - 5);
            const auto  semicolon = media.find(';');
            if(semicolon != std::string::npos)
            {
                media.resize(semicolon);
            }
            media = litehtml::trim(media, litehtml::split_delims_spaces);
            litehtml::lcase(media);
            return media;
        }

        cairo_surface_t* surface_from_pixbuf(GdkPixbuf* pixbuf)
        {
            if(!pixbuf)
            {
                return nullptr;
            }
            cairo_surface_t* surface =
                gdk_pixbuf_get_has_alpha(pixbuf)
                    ? cairo_image_surface_create(CAIRO_FORMAT_ARGB32, gdk_pixbuf_get_width(pixbuf),
                                                 gdk_pixbuf_get_height(pixbuf))
                    : cairo_image_surface_create(CAIRO_FORMAT_RGB24, gdk_pixbuf_get_width(pixbuf),
                                                 gdk_pixbuf_get_height(pixbuf));
            if(surface)
            {
                auto cr = cairo_create(surface);
                gdk_cairo_set_source_pixbuf(cr, pixbuf, 0, 0);
                cairo_paint(cr);
                cairo_destroy(cr);
            }
            return surface;
        }

        cairo_surface_t* load_data_url_image(const std::string& url)
        {
            const auto bytes = litehtml::data_url_bytes(url);
            if(!bytes)
            {
                return nullptr;
            }
            if(data_url_media_type(url) == "image/svg+xml")
            {
                return rasterize_svg_image(*bytes, get_screen_dpi());
            }
            if(bytes->empty())
            {
                return nullptr;
            }
            GdkPixbufLoader* loader = gdk_pixbuf_loader_new();
            if(!loader)
            {
                return nullptr;
            }
            GError* error = nullptr;
            if(!gdk_pixbuf_loader_write(loader, reinterpret_cast<const guchar*>(bytes->data()), bytes->size(),
                                        &error) ||
               !gdk_pixbuf_loader_close(loader, &error))
            {
                if(error)
                {
                    g_error_free(error);
                }
                g_object_unref(loader);
                return nullptr;
            }
            if(error)
            {
                g_error_free(error);
            }
            auto surface = surface_from_pixbuf(gdk_pixbuf_loader_get_pixbuf(loader));
            g_object_unref(loader);
            return surface;
        }

        litehtml::uint_ptr load_image(const std::string& src, const std::string& baseurl,
                                      bool /*redraw_on_ready*/) override
        {
            const auto  data_src = litehtml::data_url(src);
            std::string path;
            if(data_src)
            {
                path = *data_src;
            } else
            {
                make_url(src.c_str(), baseurl.c_str(), path);
            }
            const auto reservation = m_images.reserve(path);
            if(!reservation.inserted)
            {
                return reservation.image_id;
            }
            cairo_surface_t* image_surface = nullptr;
            if(data_src)
            {
                image_surface = load_data_url_image(path);
            } else if(!path.empty())
            {
                const auto url     = urlDecode(path);
                auto       pixbuf  = gdk_pixbuf_new_from_file(url.c_str(), nullptr);
                image_surface      = surface_from_pixbuf(pixbuf);
                if(pixbuf)
                {
                    g_object_unref(pixbuf);
                }
            }

            m_images.add_image(reservation.image_id, image_surface);
            return reservation.image_id;
        }

        cairo_surface_t* get_image(litehtml::uint_ptr image_id) override
        {
            return m_images.get_image(image_id);
        }

        double get_screen_dpi() const override
        {
            return m_converter->get_dpi();
        }
        int get_screen_width() const override
        {
            return m_converter->get_screen_width();
        }
        int get_screen_height() const override
        {
            return m_converter->get_screen_height();
        }
        void set_base_url([[maybe_unused]] const char* base_url) override
        {
            if(base_url)
            {
                m_base_path = base_url;
            }
        }
        void on_anchor_click([[maybe_unused]] const char*                   url,
                             [[maybe_unused]] const litehtml::element::ptr& el) override
        {
        }
        void on_mouse_event([[maybe_unused]] const litehtml::element::ptr& el,
                            [[maybe_unused]] litehtml::mouse_event         event) override
        {
        }
        void set_cursor([[maybe_unused]] const char* cursor) override {}
        void import_css([[maybe_unused]] std::string& text, [[maybe_unused]] const std::string& url,
                        [[maybe_unused]] std::string& baseurl) override
        {
            std::string path;
            make_url(url.c_str(), baseurl.c_str(), path);
            path = urlDecode(path);

            std::stringstream ss;
            std::ifstream(path, std::ios::binary) >> ss.rdbuf();
            text = ss.str();
            if(!text.empty())
            {
                baseurl = path;
            }
        }

        void get_viewport(litehtml::position& viewport) const override
        {
            viewport.width  = m_converter->get_screen_width();
            viewport.height = m_converter->get_screen_height();
            viewport.x      = 0;
            viewport.y      = 0;
        }

        const char* get_default_font_name() const override
        {
            return m_converter->get_default_font();
        }
        cairo_font_options_t* get_font_options() override
        {
            return m_converter->get_font_options();
        }

        void make_url(const char* url, const char* basepath, std::string& out) override
        {
            if(basepath && *basepath)
            {
                out = std::filesystem::path(basepath).parent_path() / url;
            } else if(!m_base_path.empty())
            {
                out = std::filesystem::path(m_base_path) / url;
            } else
            {
                out = url;
            }
        }
    };

    converter::converter(int screen_width /*= 800*/, int screen_height /*= 600*/, double dpi /*= 96*/,
                         const char* default_font /*= nullptr*/, cairo_font_options_t* font_options /*= nullptr*/)
    {
        m_screen_width  = screen_width;
        m_screen_height = screen_height;
        m_dpi           = dpi;
        m_font_options  = font_options;
        if(default_font)
        {
            m_default_font = default_font;
        } else
        {
            m_default_font = "serif";
        }
    }

    GdkPixbuf* converter::to_pixbuf(const std::string& html_file)
    {
        html_config cfg(html_file);

        std::stringstream ss;
        std::ifstream(html_file, std::ios::binary) >> ss.rdbuf();

        std::string base_path = std::filesystem::path(html_file).parent_path().string();

        int       width, height;
        container cont(base_path, this);
        auto      doc = litehtml::document::createFromString(ss.str(), &cont);
        // document::render returns "best fit" width. We can use this width to rerender document
        int best_width = doc->render(m_screen_width);
        if(best_width > 0 && cfg.get_bool("bestfit", true))
        {
            best_width = cfg.get_int("width", best_width);
            std::swap(m_screen_width, best_width);
            doc->render(m_screen_width);
            std::swap(m_screen_width, best_width);
        }

        width  = cfg.get_int("width", doc->width() > 0_px ? doc->width() : 1_px);
        height = cfg.get_int("height", doc->height() > 0_px ? doc->height() : 1_px);

        // Optional output scale factor emulates a HiDPI device: the SVG is laid out in CSS pixels
        // but drawn into a surface with one raster pixel per device pixel.
        double scale = cfg.get_double("scale", 1.0);
        if(scale <= 0)
        {
            scale = 1.0;
        }
        const int surface_width  = std::max(1, static_cast<int>(std::lround(width * scale)));
        const int surface_height = std::max(1, static_cast<int>(std::lround(height * scale)));

        // Draw the document at an offset (drawx/drawy config keys), the way a
        // scrolled view renders it: negative coordinates with a positive clip.
        int draw_x = cfg.get_int("drawx", 0);
        int draw_y = cfg.get_int("drawy", 0);
        // Pre-scroll an inner overflow container (wheel at point keys): the
        // pixels are applied through document::on_scroll at the given point.
        int wheel_at_x = cfg.get_int("wheelatx", 0);
        int wheel_at_y = cfg.get_int("wheelaty", 0);
        int wheel_dy   = cfg.get_int("wheely", 0);
        int wheel_dx   = cfg.get_int("wheelx", 0);
        // Move the mouse pointer to the given viewport position (hover tests).
        const bool hover   = cfg.has_key("mousex") && cfg.has_key("mousey");
        int        mouse_x = hover ? cfg.get_int("mousex", 0) : 0;
        int        mouse_y = hover ? cfg.get_int("mousey", 0) : 0;

        auto* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, surface_width, surface_height);
        if(surface)
        {
            auto* cr = cairo_create(surface);
            cairo_scale(cr, scale, scale);

            // Fill background with white color
            cairo_save(cr);
            cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 1.0);
            cairo_paint(cr);
            cairo_restore(cr);

            // Draw document
            if(wheel_dy != 0 || wheel_dx != 0)
            {
                doc->on_scroll(wheel_dx, wheel_dy, wheel_at_x - draw_x, wheel_at_y - draw_y, wheel_at_x, wheel_at_y);
            }
            if(hover)
            {
                // The document coordinates are the viewport coordinates shifted by the draw offset,
                // the same way the wheel keys are converted.
                doc->on_mouse_over(mouse_x - draw_x, mouse_y - draw_y, mouse_x, mouse_y,
                                   [](const litehtml::position&) {});
                // Optionally move the pointer out again (hover-leave tests).
                if(cfg.has_key("mouseleavex") && cfg.has_key("mouseleavey"))
                {
                    const int leave_x = cfg.get_int("mouseleavex", 0);
                    const int leave_y = cfg.get_int("mouseleavey", 0);
                    doc->on_mouse_over(leave_x - draw_x, leave_y - draw_y, leave_x, leave_y,
                                       [](const litehtml::position&) {});
                }
            }
            // Optional press / drag / release gesture (scrollbar thumb tests). mousedown starts the
            // gesture, mousedrag moves the pointer with the button held and mouseup releases it.
            if(cfg.has_key("mousedownx") && cfg.has_key("mousedowny"))
            {
                const int down_x = cfg.get_int("mousedownx", 0);
                const int down_y = cfg.get_int("mousedowny", 0);
                doc->on_lbutton_down(down_x - draw_x, down_y - draw_y, down_x, down_y,
                                     litehtml::mouse_modifier_none, [](const litehtml::position&) {});
                if(cfg.has_key("mousedragx") && cfg.has_key("mousedragy"))
                {
                    const int drag_x = cfg.get_int("mousedragx", 0);
                    const int drag_y = cfg.get_int("mousedragy", 0);
                    doc->on_mouse_over(drag_x - draw_x, drag_y - draw_y, drag_x, drag_y,
                                       [](const litehtml::position&) {});
                }
                if(cfg.has_key("mouseupx") && cfg.has_key("mouseupy"))
                {
                    const int up_x = cfg.get_int("mouseupx", 0);
                    const int up_y = cfg.get_int("mouseupy", 0);
                    doc->on_lbutton_up(up_x - draw_x, up_y - draw_y, up_x, up_y, litehtml::mouse_modifier_none,
                                       [](const litehtml::position&) {});
                }
            }
            // Focus an element before drawing. focusvisible=false simulates focus moved by the mouse.
            if(const std::string focus_selector = cfg.get_string("focus", ""); !focus_selector.empty())
            {
                if(auto focus_el = doc->root()->select_one(focus_selector))
                {
                    doc->set_focus(focus_el, cfg.get_bool("focusvisible", true), [](const litehtml::position&) {});
                }
            }
            // Scroll an element into view in its scroll containers before drawing.
            if(const std::string ensure_selector = cfg.get_string("ensurevisible", ""); !ensure_selector.empty())
            {
                if(auto ensure_el = doc->root()->select_one(ensure_selector))
                {
                    // The key simulates URL fragment navigation, which aligns the target to the scrollport top.
                    ensure_el->ensure_visible(litehtml::scroll_alignment::top);
                }
            }
            // Simulate a navigation key press: scrolls the current scrollable element (the one
            // clicked or focused above) with document::scroll(). Values: up, down, left, right,
            // page_up, page_down, home, end.
            if(const std::string key_scroll = cfg.get_string("keyscroll", ""); !key_scroll.empty())
            {
                static const std::map<std::string, litehtml::scroll_type> scroll_types = {
                    {"up",        litehtml::scroll_type::up       },
                    {"down",      litehtml::scroll_type::down     },
                    {"left",      litehtml::scroll_type::left     },
                    {"right",     litehtml::scroll_type::right    },
                    {"page_up",   litehtml::scroll_type::page_up  },
                    {"page_down", litehtml::scroll_type::page_down},
                    {"home",      litehtml::scroll_type::home     },
                    {"end",       litehtml::scroll_type::end      },
                };
                if(const auto it = scroll_types.find(key_scroll); it != scroll_types.end())
                {
                    doc->scroll(it->second, [](const litehtml::position&) {});
                }
            }
            litehtml::position clip(0, 0, width, height);
            doc->draw(reinterpret_cast<litehtml::uint_ptr>(cr), draw_x, draw_y, &clip);

            // Repaint a damaged rectangle over the finished image, the way a browser window does an
            // incremental redraw: clip to the rectangle, clear it, then draw the document again.
            if(cfg.has_key("redrawx") || cfg.has_key("redrawy"))
            {
                const int redraw_x = cfg.get_int("redrawx", 0);
                const int redraw_y = cfg.get_int("redrawy", 0);
                const int redraw_w = cfg.get_int("redraww", width - redraw_x);
                const int redraw_h = cfg.get_int("redrawh", height - redraw_y);

                litehtml::position redraw_clip(redraw_x, redraw_y, redraw_w, redraw_h);
                cairo_save(cr);
                cairo_rectangle(cr, redraw_x, redraw_y, redraw_w, redraw_h);
                cairo_clip(cr);
                cairo_rectangle(cr, redraw_x, redraw_y, redraw_w, redraw_h);
                cairo_set_source_rgba(cr, 1.0, 1.0, 1.0, 1.0);
                cairo_fill(cr);
                doc->draw(reinterpret_cast<litehtml::uint_ptr>(cr), draw_x, draw_y, &redraw_clip);
                cairo_restore(cr);
            }

            cairo_surface_flush(surface);
            cairo_destroy(cr);

            GdkPixbuf* pixbuf = gdk_pixbuf_get_from_surface(surface, 0, 0, surface_width, surface_height);
            cairo_surface_destroy(surface);
            return pixbuf;
        }

        return nullptr;
    }

    bool converter::to_png(const std::string& html_file, const std::string& png_file)
    {
        auto pixbuf = to_pixbuf(html_file);
        bool ret    = false;
        if(pixbuf)
        {
            ret = gdk_pixbuf_save(pixbuf, png_file.c_str(), "png", nullptr, nullptr) == TRUE;
            g_object_unref(pixbuf);
        }
        return ret;
    }

    png_diff_t pngcmp(const GdkPixbuf* pixbuf1, const GdkPixbuf* pixbuf2)
    {
        if(gdk_pixbuf_get_height(pixbuf1) != gdk_pixbuf_get_height(pixbuf2) ||
           gdk_pixbuf_get_width(pixbuf1) != gdk_pixbuf_get_width(pixbuf2))
        {
            return png_diff_dimensions;
        }

        if(gdk_pixbuf_get_byte_length(pixbuf1) != gdk_pixbuf_get_byte_length(pixbuf2))
        {
            return png_diff_data;
        }

        const auto sz = gdk_pixbuf_get_byte_length(pixbuf1);

        if(memcmp(gdk_pixbuf_get_pixels(pixbuf1), gdk_pixbuf_get_pixels(pixbuf2), sz) != 0)
        {
            return png_diff_data;
        }

        return png_diff_same;
    }

    png_diff_t pngcmp(const std::string& png_file1, const std::string& png_file2)
    {
        auto pixbuf1 = gdk_pixbuf_new_from_file(png_file1.c_str(), nullptr);
        if(!pixbuf1)
        {
            return png_diff_error;
        }
        auto pixbuf2 = gdk_pixbuf_new_from_file(png_file2.c_str(), nullptr);
        if(!pixbuf2)
        {
            return png_diff_error;
        }

        auto res = pngcmp(pixbuf1, pixbuf2);

        g_object_unref(pixbuf1);
        g_object_unref(pixbuf2);

        return res;
    }

    png_diff_t pngcmp(const GdkPixbuf* pixbuf, const std::string& png_file)
    {
        auto pixbuf2 = gdk_pixbuf_new_from_file(png_file.c_str(), nullptr);
        if(!pixbuf2)
        {
            return png_diff_error;
        }
        auto res = pngcmp(pixbuf, pixbuf2);
        g_object_unref(pixbuf2);
        return res;
    }

} // namespace html2png
