#include "container_cairo.h"
#include "cairo_borders.h"
#include "conic_gradient.h"
#include "litehtml/html.h"
#include "nanosvg/nanosvg.h"
#include "nanosvg/nanosvgrast.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <locale>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

using litehtml::operator""_px;

struct container_cairo_svg_image
{
    NSVGimage* image = nullptr;

    bool  has_view_box = false;
    float view_x       = 0;
    float view_y       = 0;
    float view_width   = 0;
    float view_height  = 0;

    // preserveAspectRatio as nanosvg interprets it. Its default is stretch, unlike the SVG default.
    int nanosvg_align_x    = 0;
    int nanosvg_align_y    = 0;
    int nanosvg_align_type = 0;

    // preserveAspectRatio per the SVG specification (default xMidYMid meet).
    int align_x    = 1;
    int align_y    = 1;
    int align_type = 1;

    // Original source and the color baked into the parsed image. The source is kept only when
    // it contains currentColor so it can be re-parsed when the computed color changes.
    std::string         source;
    bool                uses_current_color = false;
    litehtml::web_color loaded_color       = litehtml::web_color::black;
};

namespace
{
    constexpr int svg_align_min = 0;
    constexpr int svg_align_mid = 1;
    constexpr int svg_align_max = 2;

    constexpr int svg_align_none  = 0;
    constexpr int svg_align_meet  = 1;
    constexpr int svg_align_slice = 2;

    constexpr int       max_svg_dimension = 4096;
    constexpr long long max_svg_pixels    = 16LL * 1024 * 1024;

    bool is_svg_space(char c)
    {
        return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
    }

    constexpr char   current_color_keyword[] = "currentcolor";
    constexpr size_t current_color_length    = sizeof(current_color_keyword) - 1;
    constexpr size_t hex_color_length        = 7;

    bool is_current_color_at(const std::string& source, size_t pos)
    {
        for(size_t i = 0; i < current_color_length; ++i)
        {
            if(std::tolower(static_cast<unsigned char>(source[pos + i])) != current_color_keyword[i])
            {
                return false;
            }
        }
        return true;
    }

    bool source_uses_current_color(const std::string& source)
    {
        if(source.size() < current_color_length)
        {
            return false;
        }
        for(size_t pos = 0; pos + current_color_length <= source.size(); ++pos)
        {
            if(is_current_color_at(source, pos))
            {
                return true;
            }
        }
        return false;
    }

    std::string resolve_current_color(std::string source, const litehtml::web_color& color)
    {
        char hex[8] = {};
        std::snprintf(hex, sizeof(hex), "#%02x%02x%02x", static_cast<unsigned>(color.red),
                      static_cast<unsigned>(color.green), static_cast<unsigned>(color.blue));

        for(size_t pos = 0; pos + current_color_length <= source.size();)
        {
            if(is_current_color_at(source, pos))
            {
                source.replace(pos, current_color_length, hex);
                pos += hex_color_length;
            } else
            {
                ++pos;
            }
        }
        return source;
    }

    NSVGimage* parse_svg_image(const std::string& source, const litehtml::web_color& color, float dpi)
    {
        std::string       resolved = resolve_current_color(source, color);
        std::vector<char> buffer(resolved.begin(), resolved.end());
        buffer.push_back('\0');
        return nsvgParse(buffer.data(), "px", dpi);
    }

    std::vector<std::pair<std::string, std::string>> parse_svg_root_attributes(const char* svg)
    {
        std::vector<std::pair<std::string, std::string>> attributes;
        if(!svg)
        {
            return attributes;
        }

        const char* ptr = svg;
        while(*ptr && *ptr != '<')
        {
            ++ptr;
        }
        if(!*ptr)
        {
            return attributes;
        }

        ++ptr;
        while(*ptr && !is_svg_space(*ptr) && *ptr != '>' && *ptr != '/')
        {
            ++ptr;
        }

        while(*ptr && *ptr != '>')
        {
            while(is_svg_space(*ptr))
            {
                ++ptr;
            }
            if(*ptr == '/' || *ptr == '>')
            {
                break;
            }

            const char* name_start = ptr;
            while(*ptr && !is_svg_space(*ptr) && *ptr != '=' && *ptr != '>' && *ptr != '/')
            {
                ++ptr;
            }
            std::string name(name_start, ptr);

            while(is_svg_space(*ptr))
            {
                ++ptr;
            }

            std::string value;
            if(*ptr == '=')
            {
                ++ptr;
                while(is_svg_space(*ptr))
                {
                    ++ptr;
                }

                if(*ptr == '"' || *ptr == '\'')
                {
                    const char  quote       = *ptr++;
                    const char* value_start = ptr;
                    while(*ptr && *ptr != quote)
                    {
                        ++ptr;
                    }
                    value.assign(value_start, ptr);
                    if(*ptr)
                    {
                        ++ptr;
                    }
                } else
                {
                    const char* value_start = ptr;
                    while(*ptr && !is_svg_space(*ptr) && *ptr != '>')
                    {
                        ++ptr;
                    }
                    value.assign(value_start, ptr);
                }
            }

            if(!name.empty())
            {
                attributes.emplace_back(std::move(name), std::move(value));
            }
        }

        return attributes;
    }

    void parse_svg_view_box(const std::string& value, container_cairo_svg_image& image)
    {
        std::string normalized = value;
        std::replace(normalized.begin(), normalized.end(), ',', ' ');

        std::istringstream stream(normalized);
        // Numbers in the SVG source always use the CSS syntax, independent of the process locale.
        stream.imbue(std::locale::classic());
        float x      = 0;
        float y      = 0;
        float width  = 0;
        float height = 0;
        if(!(stream >> x >> y >> width >> height) || width <= 0 || height <= 0)
        {
            return;
        }

        image.has_view_box = true;
        image.view_x       = x;
        image.view_y       = y;
        image.view_width   = width;
        image.view_height  = height;
    }

    void parse_svg_preserve_aspect_ratio(const std::string& value, container_cairo_svg_image& image)
    {
        if(value.empty())
        {
            return;
        }

        if(value.find("none") != std::string::npos)
        {
            image.nanosvg_align_type = svg_align_none;
            image.align_type         = svg_align_none;
            return;
        }

        const bool x_min = value.find("xMin") != std::string::npos;
        const bool x_mid = value.find("xMid") != std::string::npos;
        const bool x_max = value.find("xMax") != std::string::npos;

        if(x_min)
        {
            image.nanosvg_align_x = image.align_x = svg_align_min;
        } else if(x_mid)
        {
            image.nanosvg_align_x = image.align_x = svg_align_mid;
        } else if(x_max)
        {
            image.nanosvg_align_x = image.align_x = svg_align_max;
        }

        // nanosvg looks for a lowercase "y" in the second half of the value, so standard values such
        // as xMidYMid leave its vertical alignment at the default min. Mirror that when mapping its
        // output, and parse the specification-correct "YMin"/"YMid"/"YMax" for the target box.
        if(value.find("yMin") != std::string::npos)
        {
            image.nanosvg_align_y = svg_align_min;
        } else if(value.find("yMid") != std::string::npos)
        {
            image.nanosvg_align_y = svg_align_mid;
        } else if(value.find("yMax") != std::string::npos)
        {
            image.nanosvg_align_y = svg_align_max;
        }

        if(value.find("YMin") != std::string::npos)
        {
            image.align_y = svg_align_min;
        } else if(value.find("YMid") != std::string::npos)
        {
            image.align_y = svg_align_mid;
        } else if(value.find("YMax") != std::string::npos)
        {
            image.align_y = svg_align_max;
        }

        const int align_type     = value.find("slice") != std::string::npos ? svg_align_slice : svg_align_meet;
        image.nanosvg_align_type = align_type;
        image.align_type         = align_type;
    }

    void parse_svg_viewport(const char* svg, container_cairo_svg_image& image)
    {
        for(const auto& [name, value] : parse_svg_root_attributes(svg))
        {
            if(name == "viewBox")
            {
                parse_svg_view_box(value, image);
            } else if(name == "preserveAspectRatio")
            {
                parse_svg_preserve_aspect_ratio(value, image);
            }
        }
    }

    float view_align(float content, float container, int type)
    {
        if(type == svg_align_max)
        {
            return container - content;
        }
        if(type == svg_align_mid)
        {
            return (container - content) * 0.5f;
        }
        return 0;
    }

    struct svg_mapping
    {
        float scale_x  = 1;
        float scale_y  = 1;
        float offset_x = 0;
        float offset_y = 0;
    };

    svg_mapping view_box_mapping(const container_cairo_svg_image& image, float width, float height, bool nanosvg)
    {
        svg_mapping mapping;
        if(image.view_width <= 0 || image.view_height <= 0 || width <= 0 || height <= 0)
        {
            return mapping;
        }

        mapping.scale_x  = width / image.view_width;
        mapping.scale_y  = height / image.view_height;
        mapping.offset_x = -image.view_x;
        mapping.offset_y = -image.view_y;

        const int align_x    = nanosvg ? image.nanosvg_align_x : image.align_x;
        const int align_y    = nanosvg ? image.nanosvg_align_y : image.align_y;
        const int align_type = nanosvg ? image.nanosvg_align_type : image.align_type;

        if(align_type == svg_align_meet)
        {
            mapping.scale_x = mapping.scale_y = std::min(mapping.scale_x, mapping.scale_y);
        } else if(align_type == svg_align_slice)
        {
            mapping.scale_x = mapping.scale_y = std::max(mapping.scale_x, mapping.scale_y);
        }

        if(align_type != svg_align_none && mapping.scale_x != 0 && mapping.scale_y != 0)
        {
            mapping.offset_x += view_align(image.view_width * mapping.scale_x, width, align_x) / mapping.scale_x;
            mapping.offset_y += view_align(image.view_height * mapping.scale_y, height, align_y) / mapping.scale_y;
        }
        return mapping;
    }

    svg_mapping canvas_to_target(const container_cairo_svg_image& image, float target_width, float target_height)
    {
        if(!image.has_view_box || !image.image)
        {
            return {};
        }

        const svg_mapping from = view_box_mapping(image, image.image->width, image.image->height, true);
        const svg_mapping to   = view_box_mapping(image, target_width, target_height, false);

        svg_mapping result;
        if(from.scale_x == 0 || from.scale_y == 0)
        {
            return result;
        }

        result.scale_x  = to.scale_x / from.scale_x;
        result.scale_y  = to.scale_y / from.scale_y;
        result.offset_x = to.scale_x * (to.offset_x - from.offset_x);
        result.offset_y = to.scale_y * (to.offset_y - from.offset_y);
        return result;
    }

    double svg_device_scale(cairo_t* cr)
    {
        double dx = 1;
        double dy = 0;
        cairo_user_to_device_distance(cr, &dx, &dy);
        const double scale_x = std::hypot(dx, dy);

        dx = 0;
        dy = 1;
        cairo_user_to_device_distance(cr, &dx, &dy);
        const double scale_y = std::hypot(dx, dy);

        return std::max(scale_x, scale_y);
    }

    cairo_surface_t* rasterize_svg(NSVGimage* image, float scale)
    {
        if(!image || image->width <= 0 || image->height <= 0 || scale <= 0)
        {
            return nullptr;
        }

        const int width  = std::max(1, static_cast<int>(std::ceil(image->width * scale)));
        const int height = std::max(1, static_cast<int>(std::ceil(image->height * scale)));
        // Keep memory use bounded for oversized or malicious input.
        if(width > max_svg_dimension || height > max_svg_dimension ||
           static_cast<long long>(width) * height > max_svg_pixels)
        {
            return nullptr;
        }

        std::vector<unsigned char> pixels(static_cast<size_t>(width) * height * 4);
        NSVGrasterizer*            rasterizer = nsvgCreateRasterizer();
        if(!rasterizer)
        {
            return nullptr;
        }
        nsvgRasterize(rasterizer, image, 0, 0, scale, pixels.data(), width, height, width * 4);
        nsvgDeleteRasterizer(rasterizer);

        cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
        if(cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS)
        {
            cairo_surface_destroy(surface);
            return nullptr;
        }

        cairo_surface_flush(surface);
        auto* target = reinterpret_cast<std::uint32_t*>(cairo_image_surface_get_data(surface));
        if(!target)
        {
            cairo_surface_destroy(surface);
            return nullptr;
        }

        // nanosvg returns straight RGBA; Cairo ARGB32 expects premultiplied native-endian words.
        const int stride = cairo_image_surface_get_stride(surface) / 4;
        for(int y = 0; y < height; ++y)
        {
            for(int x = 0; x < width; ++x)
            {
                const unsigned char* src = &pixels[(static_cast<size_t>(y) * width + x) * 4];
                const std::uint32_t  a   = src[3];
                const std::uint32_t  r   = static_cast<std::uint32_t>(src[0]) * a / 255;
                const std::uint32_t  g   = static_cast<std::uint32_t>(src[1]) * a / 255;
                const std::uint32_t  b   = static_cast<std::uint32_t>(src[2]) * a / 255;
                target[y * stride + x]   = (a << 24) | (r << 16) | (g << 8) | b;
            }
        }
        cairo_surface_mark_dirty(surface);
        return surface;
    }
} // namespace

container_cairo::~container_cairo()
{
    for(auto& item : m_svg_images)
    {
        if(item.second)
        {
            nsvgDelete(item.second->image);
            delete item.second;
        }
    }
}

litehtml::pixel_t container_cairo::pt_to_px(float pt) const
{
    double dpi = get_screen_dpi();

    return {static_cast<float>(pt * dpi / 72.0)};
}

litehtml::pixel_t container_cairo::get_default_font_size() const
{
    return pt_to_px(12);
}

void container_cairo::draw_list_marker(litehtml::uint_ptr hdc, const litehtml::list_marker& marker,
                                       const litehtml::clipping* clip)
{
    if(marker.image_id)
    {
        auto img = get_image(*marker.image_id);
        if(img)
        {
            auto* cr = reinterpret_cast<cairo_t*>(hdc);
            cairo_save(cr);
            apply_clip(cr, clip);
            draw_pixbuf(cr, img, marker.pos.x, marker.pos.y, cairo_image_surface_get_width(img),
                        cairo_image_surface_get_height(img));
            cairo_restore(cr);
            cairo_surface_destroy(img);
        }
    } else
    {
        double marker_x      = std::ceil(marker.pos.x.value());
        double marker_y      = std::ceil(marker.pos.y.value());
        double marker_width  = std::ceil(marker.pos.width.value());
        double marker_height = std::ceil(marker.pos.height.value());
        switch(marker.marker_type)
        {
        case litehtml::list_style_type_circle:
            {
                draw_ellipse(reinterpret_cast<cairo_t*>(hdc), static_cast<float>(marker_x),
                             static_cast<float>(marker_y), static_cast<float>(marker_width),
                             static_cast<float>(marker_height), marker.color, 0.2_px, clip);
            }
            break;
        case litehtml::list_style_type_disc:
            {
                fill_ellipse(reinterpret_cast<cairo_t*>(hdc), static_cast<float>(marker_x),
                             static_cast<float>(marker_y), static_cast<float>(marker_width),
                             static_cast<float>(marker_height), marker.color, clip);
            }
            break;
        case litehtml::list_style_type_square:
            if(hdc)
            {
                auto* cr = reinterpret_cast<cairo_t*>(hdc);
                cairo_save(cr);
                apply_clip(cr, clip);

                cairo_new_path(cr);
                cairo_rectangle(cr, marker_x, marker_y, marker_width, marker_height);

                set_color(cr, marker.color);
                cairo_fill(cr);
                cairo_restore(cr);
            }
            break;
        default:
            /*do nothing*/
            break;
        }
    }
}

void container_cairo::draw_combobox_marker(litehtml::uint_ptr hdc, const litehtml::position& pos,
                                           const litehtml::web_color& color, const litehtml::clipping* clip)
{
    auto* cr = reinterpret_cast<cairo_t*>(hdc);
    if(!cr || pos.width <= 0_px || pos.height <= 0_px)
    {
        return;
    }

    // A stroked chevron; the stroke width follows the marker box and the path is inset by half of
    // it, so the round caps stay inside pos.
    const double stroke = std::max(1.0, std::round(static_cast<double>(pos.height) / 3.0));
    const double inset  = stroke / 2.0;

    cairo_save(cr);
    apply_clip(cr, clip);

    set_color(cr, color);
    cairo_set_line_width(cr, stroke);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);

    const double left   = static_cast<double>(pos.left());
    const double right  = static_cast<double>(pos.right());
    const double top    = static_cast<double>(pos.top());
    const double bottom = static_cast<double>(pos.bottom());
    const double center = (left + right) / 2.0;

    cairo_move_to(cr, left + inset, top + inset);
    cairo_line_to(cr, center, bottom - inset);
    cairo_line_to(cr, right - inset, top + inset);
    cairo_stroke(cr);

    cairo_restore(cr);
}

void container_cairo::draw_checkbox_marker(litehtml::uint_ptr hdc, const litehtml::position& pos,
                                           const litehtml::web_color& color, const litehtml::clipping* clip)
{
    auto* cr = reinterpret_cast<cairo_t*>(hdc);
    if(!cr || pos.width <= 0_px || pos.height <= 0_px)
    {
        return;
    }

    const double size   = std::min(static_cast<double>(pos.width), static_cast<double>(pos.height));
    const double stroke = std::max(1.0, std::round(size / 7.0));
    const double inset  = stroke / 2.0 + std::round(size / 8.0);
    const double left   = static_cast<double>(pos.left()) + inset;
    const double right  = static_cast<double>(pos.right()) - inset;
    const double top    = static_cast<double>(pos.top()) + inset;
    const double bottom = static_cast<double>(pos.bottom()) - inset;
    const double width  = right - left;
    const double height = bottom - top;
    if(width <= 0.0 || height <= 0.0)
    {
        return;
    }

    cairo_save(cr);
    apply_clip(cr, clip);

    set_color(cr, color);
    cairo_set_line_width(cr, stroke);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);

    cairo_move_to(cr, left, top + height * 0.55);
    cairo_line_to(cr, left + width * 0.35, bottom);
    cairo_line_to(cr, right, top);
    cairo_stroke(cr);

    cairo_restore(cr);
}

void container_cairo::get_image_size(litehtml::uint_ptr image_id, litehtml::size& sz)
{
    auto img = get_image(image_id);
    if(img)
    {
        sz.width  = cairo_image_surface_get_width(img);
        sz.height = cairo_image_surface_get_height(img);
        cairo_surface_destroy(img);
    } else
    {
        sz.width  = 0;
        sz.height = 0;
    }
}

litehtml::uint_ptr container_cairo::svg_load(const char* svg_code)
{
    if(!svg_code || !*svg_code)
    {
        return 0;
    }

    std::string code(svg_code);

    auto* entry = new container_cairo_svg_image;
    parse_svg_viewport(code.c_str(), *entry);

    entry->uses_current_color = source_uses_current_color(code);
    if(entry->uses_current_color)
    {
        entry->source = code;
    }
    // Parse with the CSS initial color; svg_draw() re-parses when the actual computed color differs.
    entry->loaded_color = litehtml::web_color::black;
    entry->image        = parse_svg_image(code, entry->loaded_color, static_cast<float>(get_screen_dpi()));
    if(!entry->image)
    {
        delete entry;
        return 0;
    }

    std::lock_guard<std::mutex> lock(m_svg_mutex);
    litehtml::uint_ptr          id = m_next_svg_id++;
    if(id == 0)
    {
        id = m_next_svg_id++;
    }
    m_svg_images[id] = entry;
    return id;
}

litehtml::size container_cairo::svg_size(litehtml::uint_ptr svg_id)
{
    std::lock_guard<std::mutex> lock(m_svg_mutex);
    const auto                  iter = m_svg_images.find(svg_id);
    if(iter == m_svg_images.end() || !iter->second->image)
    {
        return {};
    }
    return {iter->second->image->width, iter->second->image->height};
}

void container_cairo::svg_draw(litehtml::uint_ptr hdc, litehtml::uint_ptr svg_id, const litehtml::position& pos,
                               const litehtml::web_color& current_color, const litehtml::clipping* clip)
{
    auto* cr = reinterpret_cast<cairo_t*>(hdc);
    if(!cr || pos.width <= 0_px || pos.height <= 0_px)
    {
        return;
    }

    std::lock_guard<std::mutex> lock(m_svg_mutex);
    const auto                  iter = m_svg_images.find(svg_id);
    if(iter == m_svg_images.end())
    {
        return;
    }

    container_cairo_svg_image& svg = *iter->second;
    if(svg.uses_current_color)
    {
        const litehtml::web_color color = current_color.is_current_color ? litehtml::web_color::black : current_color;
        if(color != svg.loaded_color)
        {
            if(NSVGimage* image = parse_svg_image(svg.source, color, static_cast<float>(get_screen_dpi())))
            {
                nsvgDelete(svg.image);
                svg.image = image;
            }
            // Avoid re-parsing on every draw when the new image could not be created.
            svg.loaded_color = color;
        }
    }
    if(!svg.image)
    {
        return;
    }

    const svg_mapping mapping = canvas_to_target(svg, pos.width.value(), pos.height.value());
    if(mapping.scale_x <= 0 || mapping.scale_y <= 0)
    {
        return;
    }

    const double device_scale = svg_device_scale(cr);
    if(device_scale <= 0)
    {
        return;
    }

    // Rasterize at the physical resolution so a raster pixel covers one device pixel where possible.
    auto raster_scale = static_cast<float>(std::max(mapping.scale_x, mapping.scale_y) * device_scale);
    raster_scale      = std::max(raster_scale, 0.05f);

    const NSVGimage* image        = svg.image;
    const double     largest_side = std::max(image->width, image->height);
    const double     pixel_count  = static_cast<double>(image->width) * image->height;
    // Keep memory use bounded; oversized images are downscaled rather than skipped.
    if(largest_side > 0)
    {
        raster_scale = std::min(raster_scale, static_cast<float>(max_svg_dimension / largest_side));
    }
    if(pixel_count > 0)
    {
        raster_scale =
            std::min(raster_scale, static_cast<float>(std::sqrt(static_cast<double>(max_svg_pixels) / pixel_count)));
    }
    if(raster_scale <= 0)
    {
        return;
    }

    cairo_surface_t* surface = rasterize_svg(svg.image, raster_scale);
    if(!surface)
    {
        return;
    }

    // Align the raster origin to the device pixel grid. On fractional HiDPI scales this avoids
    // resampling a correctly-sized bitmap at a half-pixel offset.
    double origin_x = pos.x.value() + mapping.offset_x;
    double origin_y = pos.y.value() + mapping.offset_y;
    double device_x = origin_x;
    double device_y = origin_y;
    cairo_user_to_device(cr, &device_x, &device_y);
    device_x = std::round(device_x);
    device_y = std::round(device_y);
    cairo_device_to_user(cr, &device_x, &device_y);
    origin_x = device_x;
    origin_y = device_y;

    cairo_save(cr);
    apply_clip(cr, clip);
    cairo_rectangle(cr, pos.x, pos.y, pos.width, pos.height);
    cairo_clip(cr);

    cairo_translate(cr, origin_x, origin_y);
    cairo_scale(cr, mapping.scale_x / raster_scale, mapping.scale_y / raster_scale);
    cairo_set_source_surface(cr, surface, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BILINEAR);
    cairo_paint(cr);
    cairo_restore(cr);

    cairo_surface_destroy(surface);
}

void container_cairo::clip_background_layer(cairo_t* cr, const litehtml::background_layer& layer)
{
    rounded_rectangle(cr, layer.border_box, layer.border_radius);
    cairo_clip(cr);

    cairo_rectangle(cr, layer.clip_box.x, layer.clip_box.y, layer.clip_box.width, layer.clip_box.height);
    cairo_clip(cr);
}

void container_cairo::draw_image(litehtml::uint_ptr hdc, const litehtml::background_layer& layer,
                                 litehtml::uint_ptr image_id, const litehtml::clipping* clip)
{
    if(layer.clip_box.width == 0_px && layer.clip_box.height == 0_px)
    {
        return;
    }

    auto* cr = reinterpret_cast<cairo_t*>(hdc);
    cairo_save(cr);
    apply_clip(cr, clip);

    clip_background_layer(cr, layer);

    auto* bgbmp = get_image(image_id);
    if(bgbmp)
    {
        int image_width  = litehtml::round_f(layer.origin_box.width);
        int image_height = litehtml::round_f(layer.origin_box.height);

        if(image_width != cairo_image_surface_get_width(bgbmp) || image_height != cairo_image_surface_get_height(bgbmp))
        {
            auto* new_img = scale_surface(bgbmp, image_width, image_height);
            cairo_surface_destroy(bgbmp);
            bgbmp = new_img;
        }

        cairo_pattern_t* pattern = cairo_pattern_create_for_surface(bgbmp);
        cairo_matrix_t   flib_m;
        cairo_matrix_init_identity(&flib_m);
        cairo_matrix_translate(&flib_m, -layer.origin_box.x, -layer.origin_box.y);
        cairo_pattern_set_extend(pattern, CAIRO_EXTEND_REPEAT);
        cairo_pattern_set_matrix(pattern, &flib_m);

        switch(layer.repeat)
        {
        case litehtml::background_repeat_no_repeat:
            draw_pixbuf(cr, bgbmp, layer.origin_box.x, layer.origin_box.y, cairo_image_surface_get_width(bgbmp),
                        cairo_image_surface_get_height(bgbmp));
            break;

        case litehtml::background_repeat_repeat_x:
            cairo_set_source(cr, pattern);
            cairo_rectangle(cr, layer.clip_box.left(), layer.origin_box.y, layer.clip_box.width,
                            cairo_image_surface_get_height(bgbmp));
            cairo_fill(cr);
            break;

        case litehtml::background_repeat_repeat_y:
            cairo_set_source(cr, pattern);
            cairo_rectangle(cr, layer.origin_box.x, layer.clip_box.top(), cairo_image_surface_get_width(bgbmp),
                            layer.clip_box.height);
            cairo_fill(cr);
            break;

        case litehtml::background_repeat_repeat:
            cairo_set_source(cr, pattern);
            cairo_rectangle(cr, layer.clip_box.left(), layer.clip_box.top(), layer.clip_box.width,
                            layer.clip_box.height);
            cairo_fill(cr);
            break;
        }

        cairo_pattern_destroy(pattern);
        cairo_surface_destroy(bgbmp);
    }
    cairo_restore(cr);
}

void container_cairo::draw_solid_fill(litehtml::uint_ptr hdc, const litehtml::background_layer& layer,
                                      const litehtml::web_color& color, const litehtml::clipping* clip)
{
    if(color == litehtml::web_color::transparent)
    {
        return;
    }

    auto* cr = reinterpret_cast<cairo_t*>(hdc);
    cairo_save(cr);
    apply_clip(cr, clip);

    clip_background_layer(cr, layer);

    set_color(cr, color);
    cairo_paint(cr);

    cairo_restore(cr);
}

/**
 * @brief Draw pattern using layer.repeat property.
 *
 * Pattern must be defined relatively to the (layer.origin_box.x, layer.origin_box.y) point.
 * Function calculates rectangles for repeat-x/repeat-y properties and transform pattern to the correct position.
 * Then call draw callback to draw single pattern.
 *
 * @param cr - cairo context
 * @param pattern - cairo pattern
 * @param layer - background layer
 * @param draw - pattern draw function
 */
static void draw_pattern(
    cairo_t* cr, cairo_pattern_t* pattern, const litehtml::background_layer& layer,
    const std::function<void(cairo_t* cr, cairo_pattern_t* pattern, litehtml::pixel_t x, litehtml::pixel_t y,
                             litehtml::pixel_t width, litehtml::pixel_t height)>& draw)
{
    litehtml::pixel_t start_x = layer.origin_box.x;
    int               num_x   = 1;
    litehtml::pixel_t start_y = layer.origin_box.y;
    int               num_y   = 1;
    if(layer.repeat == litehtml::background_repeat_repeat_x || layer.repeat == litehtml::background_repeat_repeat)
    {
        if(layer.origin_box.left() > layer.clip_box.left())
        {
            int num_left = static_cast<int>((layer.origin_box.left() - layer.clip_box.left()) / layer.origin_box.width);
            if(layer.origin_box.left() - num_left * layer.origin_box.width > layer.clip_box.left())
            {
                num_left++;
            }
            start_x  = layer.origin_box.left() - litehtml::pixel_t(num_left) * layer.origin_box.width;
            num_x   += num_left;
        }
        if(layer.origin_box.right() < layer.clip_box.right())
        {
            int num_right =
                static_cast<int>((layer.clip_box.right() - layer.origin_box.right()) / layer.origin_box.width);
            if(layer.origin_box.left() + litehtml::pixel_t(num_right) * layer.origin_box.width < layer.clip_box.right())
            {
                num_right++;
            }
            num_x += num_right;
        }
    }
    if(layer.repeat == litehtml::background_repeat_repeat_y || layer.repeat == litehtml::background_repeat_repeat)
    {
        if(layer.origin_box.top() > layer.clip_box.top())
        {
            int num_top = static_cast<int>((layer.origin_box.top() - layer.clip_box.top()) / layer.origin_box.height);
            if(layer.origin_box.top() - num_top * layer.origin_box.height > layer.clip_box.top())
            {
                num_top++;
            }
            start_y  = layer.origin_box.top() - litehtml::pixel_t(num_top) * layer.origin_box.height;
            num_y   += num_top;
        }
        if(layer.origin_box.bottom() < layer.clip_box.bottom())
        {
            int num_bottom =
                static_cast<int>((layer.clip_box.bottom() - layer.origin_box.bottom()) / layer.origin_box.height);
            if(layer.origin_box.bottom() + litehtml::pixel_t(num_bottom) * layer.origin_box.height <
               layer.clip_box.bottom())
            {
                num_bottom++;
            }
            num_y += num_bottom;
        }
    }

    for(int i_x = 0; i_x < num_x; i_x++)
    {
        for(int i_y = 0; i_y < num_y; i_y++)
        {
            cairo_matrix_t flib_m;
            cairo_matrix_init_translate(&flib_m, -(start_x + litehtml::pixel_t(i_x) * layer.origin_box.width),
                                        -(start_y + litehtml::pixel_t(i_y) * layer.origin_box.height));
            cairo_pattern_set_matrix(pattern, &flib_m);
            draw(cr, pattern, start_x + litehtml::pixel_t(i_x) * layer.origin_box.width,
                 start_y + litehtml::pixel_t(i_y) * layer.origin_box.height, layer.origin_box.width,
                 layer.origin_box.height);
        }
    }
}

void container_cairo::draw_linear_gradient(litehtml::uint_ptr hdc, const litehtml::background_layer& layer,
                                           const litehtml::background_layer::linear_gradient& gradient,
                                           const litehtml::clipping*                          clip)
{
    auto* cr = reinterpret_cast<cairo_t*>(hdc);
    cairo_save(cr);
    apply_clip(cr, clip);

    clip_background_layer(cr, layer);

    // Translate pattern to the (layer.origin_box.x, layer.origin_box.y) point
    cairo_pattern_t* pattern = cairo_pattern_create_linear(gradient.start.x - static_cast<float>(layer.origin_box.x),
                                                           gradient.start.y - static_cast<float>(layer.origin_box.y),
                                                           gradient.end.x - static_cast<float>(layer.origin_box.x),
                                                           gradient.end.y - static_cast<float>(layer.origin_box.y));

    for(const auto& color_stop : gradient.color_points)
    {
        cairo_pattern_add_color_stop_rgba(pattern, color_stop.offset, color_stop.color.red / 255.0,
                                          color_stop.color.green / 255.0, color_stop.color.blue / 255.0,
                                          color_stop.color.alpha / 255.0);
    }

    draw_pattern(cr, pattern, layer,
                 [](cairo_t* cr, cairo_pattern_t* pattern, litehtml::pixel_t x, litehtml::pixel_t y,
                    litehtml::pixel_t width, litehtml::pixel_t height) {
                     cairo_set_source(cr, pattern);
                     cairo_rectangle(cr, x, y, width, height);
                     cairo_fill(cr);
                 });

    cairo_pattern_destroy(pattern);
    cairo_restore(cr);
}

void container_cairo::make_url(const char* url, const char* /*basepath*/, std::string& out)
{
    out = url;
}

void container_cairo::add_path_arc(cairo_t* cr, double x, double y, double rx, double ry, double a1, double a2,
                                   bool neg)
{
    if(rx > 0 && ry > 0)
    {

        cairo_save(cr);

        cairo_translate(cr, x, y);
        cairo_scale(cr, 1, ry / rx);
        cairo_translate(cr, -x, -y);

        if(neg)
        {
            cairo_arc_negative(cr, x, y, rx, a1, a2);
        } else
        {
            cairo_arc(cr, x, y, rx, a1, a2);
        }

        cairo_restore(cr);
    } else
    {
        cairo_move_to(cr, x, y);
    }
}

void container_cairo::draw_borders(litehtml::uint_ptr hdc, const litehtml::borders& borders,
                                   const litehtml::position& draw_pos, bool /*root*/, const litehtml::clipping* clip)
{
    auto* cr = reinterpret_cast<cairo_t*>(hdc);
    cairo_save(cr);
    apply_clip(cr, clip);

    cairo_new_path(cr);

    litehtml::pixel_t bdr_top    = 0;
    litehtml::pixel_t bdr_bottom = 0;
    litehtml::pixel_t bdr_left   = 0;
    litehtml::pixel_t bdr_right  = 0;

    if(borders.top.width != 0_px && borders.top.style > litehtml::border_style_hidden)
    {
        bdr_top = borders.top.width;
    }
    if(borders.bottom.width != 0_px && borders.bottom.style > litehtml::border_style_hidden)
    {
        bdr_bottom = borders.bottom.width;
    }
    if(borders.left.width != 0_px && borders.left.style > litehtml::border_style_hidden)
    {
        bdr_left = borders.left.width;
    }
    if(borders.right.width != 0_px && borders.right.style > litehtml::border_style_hidden)
    {
        bdr_right = borders.right.width;
    }

    // draw right border
    if(bdr_right != 0_px)
    {
        cairo_matrix_t save_matrix;
        cairo_get_matrix(cr, &save_matrix);
        cairo_translate(cr, draw_pos.left(), draw_pos.top());
        cairo_rotate(cr, M_PI);
        cairo_translate(cr, -draw_pos.left(), -draw_pos.top());

        cairo::border border(cr, draw_pos.left() - draw_pos.width, draw_pos.top() - draw_pos.height, draw_pos.top());
        border.real_side           = cairo::border::right_side;
        border.color               = borders.right.color;
        border.style               = borders.right.style;
        border.border_width        = bdr_right;
        border.top_border_width    = bdr_bottom;
        border.bottom_border_width = bdr_top;
        border.radius_top_x        = borders.radius.bottom_right_x;
        border.radius_top_y        = borders.radius.bottom_right_y;
        border.radius_bottom_x     = borders.radius.top_right_x;
        border.radius_bottom_y     = borders.radius.top_right_y;
        border.draw_border();

        cairo_set_matrix(cr, &save_matrix);
    }

    // draw bottom border
    if(bdr_bottom != 0_px)
    {
        cairo_matrix_t save_matrix;
        cairo_get_matrix(cr, &save_matrix);
        cairo_translate(cr, draw_pos.left(), draw_pos.top());
        cairo_rotate(cr, -M_PI / 2.0);
        cairo_translate(cr, -draw_pos.left(), -draw_pos.top());

        cairo::border border(cr, draw_pos.left() - draw_pos.height, draw_pos.top(), draw_pos.top() + draw_pos.width);
        border.real_side           = cairo::border::bottom_side;
        border.color               = borders.bottom.color;
        border.style               = borders.bottom.style;
        border.border_width        = bdr_bottom;
        border.top_border_width    = bdr_left;
        border.bottom_border_width = bdr_right;
        border.radius_top_x        = borders.radius.bottom_left_x;
        border.radius_top_y        = borders.radius.bottom_left_y;
        border.radius_bottom_x     = borders.radius.bottom_right_x;
        border.radius_bottom_y     = borders.radius.bottom_right_y;
        border.draw_border();

        cairo_set_matrix(cr, &save_matrix);
    }

    // draw top border
    if(bdr_top != 0_px)
    {
        cairo_matrix_t save_matrix;
        cairo_get_matrix(cr, &save_matrix);
        cairo_translate(cr, draw_pos.left(), draw_pos.top());
        cairo_rotate(cr, M_PI / 2.0);
        cairo_translate(cr, -draw_pos.left(), -draw_pos.top());

        cairo::border border(cr, draw_pos.left(), draw_pos.top() - draw_pos.width, draw_pos.top());
        border.real_side           = cairo::border::top_side;
        border.color               = borders.top.color;
        border.style               = borders.top.style;
        border.border_width        = bdr_top;
        border.top_border_width    = bdr_right;
        border.bottom_border_width = bdr_left;
        border.radius_top_x        = borders.radius.top_right_x;
        border.radius_top_y        = borders.radius.top_right_y;
        border.radius_bottom_x     = borders.radius.top_left_x;
        border.radius_bottom_y     = borders.radius.top_left_y;
        border.draw_border();

        cairo_set_matrix(cr, &save_matrix);
    }

    // draw left border
    if(bdr_left != 0_px)
    {
        cairo::border border(cr, draw_pos.left(), draw_pos.top(), draw_pos.bottom());
        border.real_side           = cairo::border::left_side;
        border.color               = borders.left.color;
        border.style               = borders.left.style;
        border.border_width        = bdr_left;
        border.top_border_width    = bdr_top;
        border.bottom_border_width = bdr_bottom;
        border.radius_top_x        = borders.radius.top_left_x;
        border.radius_top_y        = borders.radius.top_left_y;
        border.radius_bottom_x     = borders.radius.bottom_left_x;
        border.radius_bottom_y     = borders.radius.bottom_left_y;
        border.draw_border();
    }
    cairo_restore(cr);
}

// Three box-blur passes approximate a Gaussian blur. Integer arithmetic keeps the result
// deterministic, so golden test images do not depend on the platform's libm.
static void blur_a8_surface(cairo_surface_t* surface, int radius)
{
    if(radius <= 0)
    {
        return;
    }
    const int width  = cairo_image_surface_get_width(surface);
    const int height = cairo_image_surface_get_height(surface);
    if(width <= 0 || height <= 0)
    {
        return;
    }
    unsigned char* data = cairo_image_surface_get_data(surface);
    if(!data)
    {
        return;
    }
    const int stride = cairo_image_surface_get_stride(surface);

    const size_t     size = static_cast<size_t>(width) * static_cast<size_t>(height);
    std::vector<int> a(size);
    std::vector<int> b(size);
    for(int y = 0; y < height; y++)
    {
        const unsigned char* row = data + static_cast<size_t>(y) * stride;
        for(int x = 0; x < width; x++)
        {
            a[static_cast<size_t>(y) * width + x] = row[x];
        }
    }

    const int  window = 2 * radius + 1;
    const auto clamp  = [](int value, int limit) { return value < 0 ? 0 : (value >= limit ? limit - 1 : value); };

    for(int pass = 0; pass < 3; pass++)
    {
        for(int y = 0; y < height; y++)
        {
            const size_t row = static_cast<size_t>(y) * width;
            int          sum = 0;
            for(int i = -radius; i <= radius; i++)
            {
                sum += a[row + clamp(i, width)];
            }
            for(int x = 0; x < width; x++)
            {
                b[row + x]  = sum / window;
                sum        -= a[row + clamp(x - radius, width)];
                sum        += a[row + clamp(x + radius + 1, width)];
            }
        }
        for(int x = 0; x < width; x++)
        {
            int sum = 0;
            for(int i = -radius; i <= radius; i++)
            {
                sum += b[static_cast<size_t>(clamp(i, height)) * width + x];
            }
            for(int y = 0; y < height; y++)
            {
                a[static_cast<size_t>(y) * width + x]  = sum / window;
                sum                                   -= b[static_cast<size_t>(clamp(y - radius, height)) * width + x];
                sum += b[static_cast<size_t>(clamp(y + radius + 1, height)) * width + x];
            }
        }
    }

    for(int y = 0; y < height; y++)
    {
        unsigned char* row = data + static_cast<size_t>(y) * stride;
        for(int x = 0; x < width; x++)
        {
            row[x] = static_cast<unsigned char>(a[static_cast<size_t>(y) * width + x]);
        }
    }
    cairo_surface_mark_dirty(surface);
}

static litehtml::border_radiuses adjust_border_radius(const litehtml::border_radiuses& radius, litehtml::pixel_t delta)
{
    litehtml::border_radiuses result;
    result.top_left_x     = std::max(0_px, radius.top_left_x + delta);
    result.top_left_y     = std::max(0_px, radius.top_left_y + delta);
    result.top_right_x    = std::max(0_px, radius.top_right_x + delta);
    result.top_right_y    = std::max(0_px, radius.top_right_y + delta);
    result.bottom_right_x = std::max(0_px, radius.bottom_right_x + delta);
    result.bottom_right_y = std::max(0_px, radius.bottom_right_y + delta);
    result.bottom_left_x  = std::max(0_px, radius.bottom_left_x + delta);
    result.bottom_left_y  = std::max(0_px, radius.bottom_left_y + delta);
    return result;
}

void container_cairo::draw_box_shadow(litehtml::uint_ptr hdc, const litehtml::position& box,
                                      const litehtml::border_radiuses& radius, const litehtml::shadow_paint& shadow,
                                      const litehtml::clipping* clip)
{
    if(!hdc || box.width <= 0_px || box.height <= 0_px || shadow.color.alpha == 0)
    {
        return;
    }

    // Cap the blur so the mask surface and the integer blur radius stay in range; oversized
    // shadows are skipped below anyway.
    const litehtml::pixel_t blur = std::min(std::max(0_px, shadow.blur), 4096_px);
    const int blur_radius        = blur > 0_px ? std::max(1, static_cast<int>(std::lround(blur.value() / 2.0))) : 0;
    const int padding            = blur_radius * 3 + 2;

    // The mask covers the shadow shape plus the blur reach. For an inset shadow the mask area is the
    // box (it is clipped to the box when composited); the "hole" is cleared out of it.
    litehtml::position mask_area = box;
    if(!shadow.inset)
    {
        mask_area   += litehtml::margins{shadow.spread, shadow.spread, shadow.spread, shadow.spread};
        mask_area.x += shadow.x;
        mask_area.y += shadow.y;
    }
    mask_area.x      -= litehtml::pixel_t(padding);
    mask_area.y      -= litehtml::pixel_t(padding);
    mask_area.width  += litehtml::pixel_t(padding * 2);
    mask_area.height += litehtml::pixel_t(padding * 2);
    mask_area.round();
    if(mask_area.width <= 0_px || mask_area.height <= 0_px || mask_area.width > 8192_px || mask_area.height > 8192_px)
    {
        return;
    }

    const int surface_width  = static_cast<int>(mask_area.width);
    const int surface_height = static_cast<int>(mask_area.height);
    const int origin_x       = static_cast<int>(mask_area.x);
    const int origin_y       = static_cast<int>(mask_area.y);
    if(static_cast<long long>(surface_width) * surface_height > 8ll * 1024 * 1024)
    {
        return;
    }

    cairo_surface_t* mask = cairo_image_surface_create(CAIRO_FORMAT_A8, surface_width, surface_height);
    if(cairo_surface_status(mask) != CAIRO_STATUS_SUCCESS)
    {
        cairo_surface_destroy(mask);
        return;
    }

    cairo_t* mask_cr = cairo_create(mask);
    cairo_translate(mask_cr, -origin_x, -origin_y);
    if(shadow.inset)
    {
        cairo_set_source_rgba(mask_cr, 1, 1, 1, 1);
        cairo_paint(mask_cr);

        litehtml::position hole  = box;
        hole.x                  += shadow.spread + shadow.x;
        hole.y                  += shadow.spread + shadow.y;
        hole.width              -= shadow.spread * 2;
        hole.height             -= shadow.spread * 2;
        if(hole.width > 0_px && hole.height > 0_px)
        {
            const litehtml::border_radiuses hole_radius = adjust_border_radius(radius, -shadow.spread);
            cairo_set_operator(mask_cr, CAIRO_OPERATOR_CLEAR);
            rounded_rectangle(mask_cr, hole, hole_radius);
            cairo_fill(mask_cr);
            cairo_set_operator(mask_cr, CAIRO_OPERATOR_OVER);
        }
    } else
    {
        litehtml::position shape  = box;
        shape                    += litehtml::margins{shadow.spread, shadow.spread, shadow.spread, shadow.spread};
        shape.x                  += shadow.x;
        shape.y                  += shadow.y;
        if(shape.width <= 0_px || shape.height <= 0_px)
        {
            cairo_destroy(mask_cr);
            cairo_surface_destroy(mask);
            return;
        }
        litehtml::border_radiuses shape_radius = adjust_border_radius(radius, shadow.spread);
        shape_radius.fix_values(shape.width, shape.height);
        cairo_set_source_rgba(mask_cr, 1, 1, 1, 1);
        rounded_rectangle(mask_cr, shape, shape_radius);
        cairo_fill(mask_cr);
    }
    cairo_destroy(mask_cr);

    cairo_surface_flush(mask);
    blur_a8_surface(mask, blur_radius);

    if(!shadow.inset)
    {
        // An outer shadow is painted outside the border box only. Remove the blurred shadow from
        // behind the element, so transparent backgrounds and images do not show it through.
        cairo_t* cut = cairo_create(mask);
        cairo_translate(cut, -origin_x, -origin_y);
        cairo_set_operator(cut, CAIRO_OPERATOR_CLEAR);
        rounded_rectangle(cut, box, radius);
        cairo_fill(cut);
        cairo_destroy(cut);
        cairo_surface_mark_dirty(mask);
    }

    auto* cr = reinterpret_cast<cairo_t*>(hdc);
    cairo_save(cr);
    apply_clip(cr, clip);
    if(shadow.inset)
    {
        rounded_rectangle(cr, box, radius);
        cairo_clip(cr);
    }
    set_color(cr, shadow.color);
    cairo_mask_surface(cr, mask, origin_x, origin_y);
    cairo_restore(cr);

    cairo_surface_destroy(mask);
}

void container_cairo::push_opacity(litehtml::uint_ptr hdc, float opacity)
{
    auto* cr = reinterpret_cast<cairo_t*>(hdc);
    if(!cr)
    {
        return;
    }
    m_opacity_stack.push_back(opacity);
    // The group surface inherits the current clip; every draw callback sets its own clip inside
    // this group, and pop_opacity() restores this state before compositing.
    cairo_push_group(cr);
}

void container_cairo::push_blend(litehtml::uint_ptr hdc, litehtml::mix_blend_mode mode)
{
    auto* cr = reinterpret_cast<cairo_t*>(hdc);
    if(!cr)
    {
        return;
    }
    m_blend_stack.push_back(mode);
    // As push_opacity(): the element is drawn into a group, composited when it ends
    cairo_push_group(cr);
}

void container_cairo::pop_blend(litehtml::uint_ptr hdc)
{
    auto* cr = reinterpret_cast<cairo_t*>(hdc);
    if(!cr || m_blend_stack.empty())
    {
        return;
    }
    const litehtml::mix_blend_mode mode = m_blend_stack.back();
    m_blend_stack.pop_back();

    cairo_operator_t op = CAIRO_OPERATOR_OVER;
    switch(mode)
    {
    case litehtml::mix_blend_mode_multiply:
        op = CAIRO_OPERATOR_MULTIPLY;
        break;
    case litehtml::mix_blend_mode_screen:
        op = CAIRO_OPERATOR_SCREEN;
        break;
    case litehtml::mix_blend_mode_overlay:
        op = CAIRO_OPERATOR_OVERLAY;
        break;
    case litehtml::mix_blend_mode_darken:
        op = CAIRO_OPERATOR_DARKEN;
        break;
    case litehtml::mix_blend_mode_lighten:
        op = CAIRO_OPERATOR_LIGHTEN;
        break;
    case litehtml::mix_blend_mode_color_dodge:
        op = CAIRO_OPERATOR_COLOR_DODGE;
        break;
    case litehtml::mix_blend_mode_color_burn:
        op = CAIRO_OPERATOR_COLOR_BURN;
        break;
    case litehtml::mix_blend_mode_hard_light:
        op = CAIRO_OPERATOR_HARD_LIGHT;
        break;
    case litehtml::mix_blend_mode_soft_light:
        op = CAIRO_OPERATOR_SOFT_LIGHT;
        break;
    case litehtml::mix_blend_mode_difference:
        op = CAIRO_OPERATOR_DIFFERENCE;
        break;
    case litehtml::mix_blend_mode_exclusion:
        op = CAIRO_OPERATOR_EXCLUSION;
        break;
    case litehtml::mix_blend_mode_hue:
        op = CAIRO_OPERATOR_HSL_HUE;
        break;
    case litehtml::mix_blend_mode_saturation:
        op = CAIRO_OPERATOR_HSL_SATURATION;
        break;
    case litehtml::mix_blend_mode_color:
        op = CAIRO_OPERATOR_HSL_COLOR;
        break;
    case litehtml::mix_blend_mode_luminosity:
        op = CAIRO_OPERATOR_HSL_LUMINOSITY;
        break;
    case litehtml::mix_blend_mode_plus_lighter:
        op = CAIRO_OPERATOR_ADD;
        break;
    default:
        // normal, and plus-darker (no Cairo operator): drawn normally
        break;
    }

    cairo_pop_group_to_source(cr);
    cairo_save(cr);
    cairo_set_operator(cr, op);
    cairo_paint(cr);
    cairo_restore(cr);
}

void container_cairo::pop_opacity(litehtml::uint_ptr hdc)
{
    auto* cr = reinterpret_cast<cairo_t*>(hdc);
    if(!cr || m_opacity_stack.empty())
    {
        return;
    }
    const float opacity = m_opacity_stack.back();
    m_opacity_stack.pop_back();
    cairo_pop_group_to_source(cr);
    cairo_paint_with_alpha(cr, opacity);
}

static double srgb_to_linear(double channel)
{
    return channel <= 0.04045 ? channel / 12.92 : std::pow((channel + 0.055) / 1.055, 2.4);
}

// Replaces the alpha of an ARGB32 surface with the relative luminance of its (unpremultiplied)
// color multiplied by its original alpha: https://drafts.csswg.org/css-masking-1/#mask-processing
static void apply_luminance_mask(cairo_surface_t* surface)
{
    cairo_surface_flush(surface);

    auto* data   = cairo_image_surface_get_data(surface);
    int   width  = cairo_image_surface_get_width(surface);
    int   height = cairo_image_surface_get_height(surface);
    int   stride = cairo_image_surface_get_stride(surface);
    if(!data)
    {
        return;
    }

    for(int y = 0; y < height; y++)
    {
        auto* row = reinterpret_cast<std::uint32_t*>(data + static_cast<size_t>(y) * static_cast<size_t>(stride));
        for(int x = 0; x < width; x++)
        {
            const std::uint32_t pixel = row[x];
            const std::uint32_t alpha = pixel >> 24;
            if(alpha == 0)
            {
                row[x] = 0;
                continue;
            }

            // ARGB32 stores premultiplied color channels; the luminance is computed from the
            // unpremultiplied sRGB values.
            const double alpha_f = static_cast<double>(alpha) / 255.0;
            const double red     = static_cast<double>((pixel >> 16) & 0xff) / 255.0 / alpha_f;
            const double green   = static_cast<double>((pixel >> 8) & 0xff) / 255.0 / alpha_f;
            const double blue    = static_cast<double>(pixel & 0xff) / 255.0 / alpha_f;

            const double luminance = 0.2126 * srgb_to_linear(std::clamp(red, 0.0, 1.0)) +
                                     0.7152 * srgb_to_linear(std::clamp(green, 0.0, 1.0)) +
                                     0.0722 * srgb_to_linear(std::clamp(blue, 0.0, 1.0));

            const auto mask_alpha =
                static_cast<std::uint32_t>(std::lround(std::clamp(luminance, 0.0, 1.0) * static_cast<double>(alpha)));
            row[x] = mask_alpha << 24;
        }
    }

    cairo_surface_mark_dirty(surface);
}

static void apply_mask_mode(cairo_surface_t* surface, litehtml::mask_mode mode)
{
    // match-source resolves to alpha for <image> mask references, which is all litehtml supports.
    if(mode == litehtml::mask_mode_luminance)
    {
        apply_luminance_mask(surface);
    }
}

static cairo_operator_t mask_composite_operator(litehtml::mask_composite composite)
{
    switch(composite)
    {
    case litehtml::mask_composite_subtract:
        return CAIRO_OPERATOR_OUT;
    case litehtml::mask_composite_intersect:
        return CAIRO_OPERATOR_IN;
    case litehtml::mask_composite_exclude:
        return CAIRO_OPERATOR_XOR;
    case litehtml::mask_composite_add:
    default:
        return CAIRO_OPERATOR_OVER;
    }
}

cairo_surface_t* container_cairo::build_mask_surface(const mask_group_state& state)
{
    cairo_surface_t* combined = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, state.width, state.height);
    if(cairo_surface_status(combined) != CAIRO_STATUS_SUCCESS)
    {
        cairo_surface_destroy(combined);
        return nullptr;
    }

    cairo_t* combined_cr = cairo_create(combined);
    cairo_set_operator(combined_cr, CAIRO_OPERATOR_CLEAR);
    cairo_paint(combined_cr);
    cairo_set_operator(combined_cr, CAIRO_OPERATOR_OVER);

    const litehtml::position surface_box(litehtml::pixel_t(0), litehtml::pixel_t(0),
                                         litehtml::pixel_t(static_cast<float>(state.width)),
                                         litehtml::pixel_t(static_cast<float>(state.height)));

    // Layers are listed topmost first; compositing starts with the bottom one.
    for(int i = static_cast<int>(state.layers.size()) - 1; i >= 0; i--)
    {
        const auto& layer = state.layers[static_cast<size_t>(i)];

        cairo_surface_t* layer_surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, state.width, state.height);
        if(cairo_surface_status(layer_surface) != CAIRO_STATUS_SUCCESS)
        {
            cairo_surface_destroy(layer_surface);
            continue;
        }

        cairo_t* layer_cr = cairo_create(layer_surface);
        cairo_set_operator(layer_cr, CAIRO_OPERATOR_CLEAR);
        cairo_paint(layer_cr);
        cairo_set_operator(layer_cr, CAIRO_OPERATOR_OVER);
        // The boxes below are already relative to the mask surface origin; the surface itself
        // starts at state.origin_x/y. Translating here as well would shift the mask content by
        // the group origin a second time (the group is only offset, not translated, when it is
        // created by cairo_push_group()).

        if(!layer.no_clip)
        {
            cairo_rectangle(layer_cr, static_cast<double>(layer.clip_box.x) - state.origin_x,
                            static_cast<double>(layer.clip_box.y) - state.origin_y,
                            static_cast<double>(layer.clip_box.width), static_cast<double>(layer.clip_box.height));
            cairo_clip(layer_cr);
        }

        litehtml::position origin_box;
        origin_box.x      = layer.origin_box.x - litehtml::pixel_t(static_cast<float>(state.origin_x));
        origin_box.y      = layer.origin_box.y - litehtml::pixel_t(static_cast<float>(state.origin_y));
        origin_box.width  = layer.origin_box.width;
        origin_box.height = layer.origin_box.height;

        litehtml::position clip_box;
        clip_box.x      = layer.clip_box.x - litehtml::pixel_t(static_cast<float>(state.origin_x));
        clip_box.y      = layer.clip_box.y - litehtml::pixel_t(static_cast<float>(state.origin_y));
        clip_box.width  = layer.clip_box.width;
        clip_box.height = layer.clip_box.height;

        litehtml::background_layer bg_layer;
        bg_layer.border_box = surface_box;
        bg_layer.clip_box   = layer.no_clip ? surface_box : clip_box;
        bg_layer.origin_box = origin_box;
        bg_layer.repeat     = layer.repeat;

        litehtml::background source;
        source.m_image.push_back(layer.source);
        source.draw_layer(reinterpret_cast<litehtml::uint_ptr>(layer_cr), 0, bg_layer, this, nullptr);

        cairo_destroy(layer_cr);
        apply_mask_mode(layer_surface, layer.mode);

        // The compositing operator of the bottom layer is ignored.
        cairo_set_operator(combined_cr, i == static_cast<int>(state.layers.size()) - 1
                                            ? CAIRO_OPERATOR_OVER
                                            : mask_composite_operator(layer.composite));
        cairo_set_source_surface(combined_cr, layer_surface, 0, 0);
        cairo_paint(combined_cr);
        cairo_surface_destroy(layer_surface);
    }

    cairo_destroy(combined_cr);
    return combined;
}

void container_cairo::push_mask(litehtml::uint_ptr hdc, const std::vector<litehtml::mask_layer>& layers)
{
    mask_group_state state;
    state.layers = layers;

    auto* cr = reinterpret_cast<cairo_t*>(hdc);
    if(cr && !layers.empty())
    {
        double x1 = 0;
        double y1 = 0;
        double x2 = 0;
        double y2 = 0;
        cairo_clip_extents(cr, &x1, &y1, &x2, &y2);

        state.origin_x = std::floor(x1);
        state.origin_y = std::floor(y1);
        state.width    = static_cast<int>(std::ceil(x2) - state.origin_x);
        state.height   = static_cast<int>(std::ceil(y2) - state.origin_y);

        // Very large documents would allocate oversized offscreen surfaces; such elements are
        // drawn unmasked rather than exhausting memory.
        if(state.width > 0 && state.height > 0 && state.width <= 8192 && state.height <= 8192)
        {
            cairo_push_group(cr);
            state.active = true;
        }
    }

    m_mask_stack.push_back(std::move(state));
}

void container_cairo::pop_mask(litehtml::uint_ptr hdc)
{
    if(m_mask_stack.empty())
    {
        return;
    }

    mask_group_state state = std::move(m_mask_stack.back());
    m_mask_stack.pop_back();

    auto* cr = reinterpret_cast<cairo_t*>(hdc);
    if(!cr || !state.active)
    {
        return;
    }

    cairo_pattern_t* content      = cairo_pop_group(cr);
    cairo_surface_t* mask_surface = build_mask_surface(state);
    if(mask_surface)
    {
        cairo_set_source(cr, content);
        cairo_mask_surface(cr, mask_surface, state.origin_x, state.origin_y);
        cairo_surface_destroy(mask_surface);
    }
    // A mask that could not be built is fully transparent, so the element paints nothing.
    cairo_pattern_destroy(content);
}

char32_t container_cairo::text_case_mapper::upper(char32_t ch) const
{
    return (ch >= 'a' && ch <= 'z') ? ch - 'a' + 'A' : ch;
}

char32_t container_cairo::text_case_mapper::lower(char32_t ch) const
{
    return (ch >= 'A' && ch <= 'Z') ? ch - 'A' + 'a' : ch;
}

std::string container_cairo::text_case_mapper::to_upper(const std::string& text) const
{
    std::string                   ret;
    const litehtml::utf8_to_utf32 utf32(text);
    for(const char32_t* ch = utf32; *ch; ch++)
    {
        litehtml::append_char(ret, upper(*ch));
    }
    return ret;
}

std::string container_cairo::text_case_mapper::to_lower(const std::string& text) const
{
    std::string                   ret;
    const litehtml::utf8_to_utf32 utf32(text);
    for(const char32_t* ch = utf32; *ch; ch++)
    {
        litehtml::append_char(ret, lower(*ch));
    }
    return ret;
}

std::string container_cairo::text_case_mapper::to_title(char32_t ch) const
{
    std::string ret;
    litehtml::append_char(ret, upper(ch));
    return ret;
}

bool container_cairo::text_case_mapper::is_word_char(char32_t ch) const
{
    if(ch < 0x80)
    {
        return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
    }
    // Latin-1 punctuation/symbols (except ª µ º), × ÷, general and CJK punctuation separate words
    if(ch <= 0xBF)
    {
        return ch == 0xAA || ch == 0xB5 || ch == 0xBA;
    }
    return ch != 0xD7 && ch != 0xF7 && (ch < 0x2000 || ch > 0x206F) && (ch < 0x3000 || ch > 0x303F);
}

void container_cairo::apply_text_transform(std::string& text, litehtml::text_transform tt,
                                           const text_case_mapper& mapper)
{
    switch(tt)
    {
    case litehtml::text_transform_uppercase:
        text = mapper.to_upper(text);
        break;
    case litehtml::text_transform_lowercase:
        text = mapper.to_lower(text);
        break;
    case litehtml::text_transform_capitalize:
        {
            std::u32string str = static_cast<const char32_t*>(litehtml::utf8_to_utf32(text));
            std::string    ret;
            bool           in_word = false;
            for(size_t i = 0; i < str.size(); i++)
            {
                char32_t ch = str[i];
                if(mapper.is_word_char(ch))
                {
                    if(in_word)
                    {
                        litehtml::append_char(ret, ch);
                    } else
                    {
                        ret     += mapper.to_title(ch);
                        in_word  = true;
                    }
                } else
                {
                    // An apostrophe between letters does not start a new word: "don't" -> "Don't"
                    in_word = in_word && (ch == '\'' || ch == 0x2019) && i + 1 < str.size() &&
                              mapper.is_word_char(str[i + 1]);
                    litehtml::append_char(ret, ch);
                }
            }
            text = ret;
        }
        break;
    default:
        break;
    }
}

void container_cairo::transform_text(std::string& text, litehtml::text_transform tt)
{
    apply_text_transform(text, tt, text_case_mapper{});
}

void container_cairo::apply_clip(cairo_t* cr, const litehtml::clipping* clip)
{
    litehtml::clipping::apply(clip, [cr, this](const litehtml::clipping& region) {
        const auto& pos = region.pos();
        if(region.clips_x() && region.clips_y())
        {
            rounded_rectangle(cr, pos, region.radius());
        } else
        {
            double left, top, right, bottom;
            cairo_clip_extents(cr, &left, &top, &right, &bottom);
            cairo_new_path(cr);
            cairo_rectangle(cr, region.clips_x() ? pos.x.value() : left, region.clips_y() ? pos.y.value() : top,
                            region.clips_x() ? pos.width.value() : right - left,
                            region.clips_y() ? pos.height.value() : bottom - top);
        }
        cairo_clip(cr);
    });
}

void container_cairo::draw_ellipse(cairo_t* cr, litehtml::pixel_t x, litehtml::pixel_t y, litehtml::pixel_t width,
                                   litehtml::pixel_t height, const litehtml::web_color& color,
                                   litehtml::pixel_t line_width, const litehtml::clipping* clip)
{
    if(!cr || width == 0_px || height == 0_px)
    {
        return;
    }
    cairo_save(cr);

    apply_clip(cr, clip);

    cairo_new_path(cr);

    cairo_translate(cr, x.value() + (width.value() / 2.0), (height.value() / 2.0) + y.value());
    cairo_scale(cr, width.value() / 2.0, height.value() / 2.0);
    cairo_arc(cr, 0, 0, 1, 0, 2 * M_PI);

    set_color(cr, color);
    cairo_set_line_width(cr, line_width);
    cairo_stroke(cr);

    cairo_restore(cr);
}

void container_cairo::fill_ellipse(cairo_t* cr, litehtml::pixel_t x, litehtml::pixel_t y, litehtml::pixel_t width,
                                   litehtml::pixel_t height, const litehtml::web_color& color,
                                   const litehtml::clipping* clip)
{
    if(!cr || width == 0_px || height == 0_px)
    {
        return;
    }
    cairo_save(cr);

    apply_clip(cr, clip);

    cairo_new_path(cr);

    cairo_translate(cr, x.value() + (width.value() / 2.0), (height.value() / 2.0) + y.value());
    cairo_scale(cr, width.value() / 2.0, height.value() / 2.0);
    cairo_arc(cr, 0, 0, 1, 0, 2 * M_PI);

    set_color(cr, color);
    cairo_fill(cr);

    cairo_restore(cr);
}

void container_cairo::clear_images()
{
    /*	for(images_map::iterator i = m_images.begin(); i != m_images.end(); i++)
        {
            if(i->second)
            {
                delete i->second;
            }
        }
        m_images.clear();
    */
}

const char* container_cairo::get_default_font_name() const
{
    return "Times New Roman";
}

std::shared_ptr<litehtml::element> container_cairo::create_element(const char* /*tag_name*/,
                                                                   const litehtml::string_map& /*attributes*/,
                                                                   const std::shared_ptr<litehtml::document>& /*doc*/)
{
    return nullptr;
}

void container_cairo::rounded_rectangle(cairo_t* cr, const litehtml::position& pos,
                                        const litehtml::border_radiuses& radius)
{
    cairo_new_path(cr);
    if(radius.top_left_x != 0_px && radius.top_left_y != 0_px)
    {
        add_path_arc(cr, pos.left() + radius.top_left_x, pos.top() + radius.top_left_y, radius.top_left_x,
                     radius.top_left_y, M_PI, M_PI * 3.0 / 2.0, false);
    } else
    {
        cairo_move_to(cr, pos.left(), pos.top());
    }

    cairo_line_to(cr, pos.right() - radius.top_right_x, pos.top());

    if(radius.top_right_x != 0_px && radius.top_right_y != 0_px)
    {
        add_path_arc(cr, pos.right() - radius.top_right_x, pos.top() + radius.top_right_y, radius.top_right_x,
                     radius.top_right_y, M_PI * 3.0 / 2.0, 2.0 * M_PI, false);
    }

    cairo_line_to(cr, pos.right(), pos.bottom() - radius.bottom_right_x);

    if(radius.bottom_right_x != 0_px && radius.bottom_right_y != 0_px)
    {
        add_path_arc(cr, pos.right() - radius.bottom_right_x, pos.bottom() - radius.bottom_right_y,
                     radius.bottom_right_x, radius.bottom_right_y, 0, M_PI / 2.0, false);
    }

    cairo_line_to(cr, pos.left() - radius.bottom_left_x, pos.bottom());

    if(radius.bottom_left_x != 0_px && radius.bottom_left_y != 0_px)
    {
        add_path_arc(cr, pos.left() + radius.bottom_left_x, pos.bottom() - radius.bottom_left_y, radius.bottom_left_x,
                     radius.bottom_left_y, M_PI / 2.0, M_PI, false);
    }
}

cairo_surface_t* container_cairo::scale_surface(cairo_surface_t* surface, int width, int height)
{
    int              s_width  = cairo_image_surface_get_width(surface);
    int              s_height = cairo_image_surface_get_height(surface);
    cairo_surface_t* result  = cairo_surface_create_similar(surface, cairo_surface_get_content(surface), width, height);
    cairo_pattern_t* pattern = cairo_pattern_create_for_surface(surface);
    cairo_t*         cr      = cairo_create(result);
    cairo_pattern_set_filter(pattern, CAIRO_FILTER_BILINEAR);
    cairo_pattern_set_extend(pattern, CAIRO_EXTEND_PAD);
    cairo_scale(cr, static_cast<double>(width) / static_cast<double>(s_width),
                static_cast<double>(height) / static_cast<double>(s_height));
    cairo_set_source(cr, pattern);
    cairo_rectangle(cr, 0, 0, s_width, s_height);
    cairo_fill(cr);
    cairo_destroy(cr);
    cairo_pattern_destroy(pattern);
    return result;
}

void container_cairo::draw_pixbuf(cairo_t* cr, cairo_surface_t* bmp, litehtml::pixel_t x, litehtml::pixel_t y, int cx,
                                  int cy)
{
    cairo_save(cr);

    {
        cairo_matrix_t flip_m;
        cairo_matrix_init(&flip_m, 1, 0, 0, -1, 0, 0);

        if(cx != cairo_image_surface_get_width(bmp) || cy != cairo_image_surface_get_height(bmp))
        {
            auto* bmp_scaled = scale_surface(bmp, cx, cy);
            cairo_set_source_surface(cr, bmp_scaled, x, y);
            cairo_paint(cr);
            cairo_surface_destroy(bmp_scaled);
        } else
        {
            cairo_set_source_surface(cr, bmp, x, y);
            cairo_paint(cr);
        }
    }

    cairo_restore(cr);
}

void container_cairo::get_media_features(litehtml::media_features& media) const
{
    litehtml::position viewport;
    get_viewport(viewport);
    media.type          = litehtml::media_type_screen;
    media.width         = viewport.width;
    media.height        = viewport.height;
    media.device_width  = get_screen_width();
    media.device_height = get_screen_height();
    media.color         = 8;
    media.monochrome    = 0;
    media.color_index   = 256;
    media.resolution    = 96;
    // The reference container targets desktop rendering; override get_media_features
    // in a subclass for touch-only devices.
    media.hover       = litehtml::media_hover_hover;
    media.any_hover   = litehtml::media_hover_hover;
    media.pointer     = litehtml::media_pointer_fine;
    media.any_pointer = litehtml::media_pointer_fine;
}

void container_cairo::get_language(std::string& language, std::string& culture) const
{
    language = "en";
    culture  = "";
}

void container_cairo::link(const std::shared_ptr<litehtml::document>& /*ptr*/, const litehtml::element::ptr& /*el*/) {}

void container_cairo::draw_radial_gradient(litehtml::uint_ptr hdc, const litehtml::background_layer& layer,
                                           const litehtml::background_layer::radial_gradient& gradient,
                                           const litehtml::clipping*                          clip)
{
    auto* cr = reinterpret_cast<cairo_t*>(hdc);
    cairo_save(cr);
    apply_clip(cr, clip);

    clip_background_layer(cr, layer);

    // Translate pattern to the (layer.origin_box.x, layer.origin_box.y) point
    litehtml::pointF position  = gradient.position;
    position.x                -= static_cast<float>(layer.origin_box.x);
    position.y                -= static_cast<float>(layer.origin_box.y);

    cairo_pattern_t* pattern =
        cairo_pattern_create_radial(position.x, position.y, 0, position.x, position.y, gradient.radius.x);

    for(const auto& color_stop : gradient.color_points)
    {
        cairo_pattern_add_color_stop_rgba(pattern, color_stop.offset, color_stop.color.red / 255.0,
                                          color_stop.color.green / 255.0, color_stop.color.blue / 255.0,
                                          color_stop.color.alpha / 255.0);
    }

    draw_pattern(cr, pattern, layer,
                 [&gradient, &position](cairo_t* cr, cairo_pattern_t* pattern, litehtml::pixel_t x, litehtml::pixel_t y,
                                        litehtml::pixel_t w, litehtml::pixel_t h) {
                     cairo_matrix_t save_matrix;
                     cairo_get_matrix(cr, &save_matrix);

                     auto top    = static_cast<float>(y);
                     auto height = static_cast<float>(h);
                     if(gradient.radius.x != gradient.radius.y)
                     {
                         litehtml::pointF pos  = position;
                         pos.x                += static_cast<float>(x);
                         pos.y                += static_cast<float>(y);
                         // Scale height and top of the origin box
                         float aspect_ratio  = gradient.radius.x / gradient.radius.y;
                         height             *= aspect_ratio;
                         auto center_y       = (pos.y - static_cast<float>(y)) * aspect_ratio;
                         top                 = pos.y - center_y;

                         cairo_translate(cr, pos.x, pos.y);
                         cairo_scale(cr, 1, gradient.radius.y / gradient.radius.x);
                         cairo_translate(cr, -pos.x, -pos.y);
                     }

                     cairo_set_source(cr, pattern);
                     cairo_rectangle(cr, x, top, w, height);
                     cairo_fill(cr);

                     cairo_set_matrix(cr, &save_matrix);
                 });

    cairo_pattern_destroy(pattern);
    cairo_restore(cr);
}

void container_cairo::draw_conic_gradient(litehtml::uint_ptr hdc, const litehtml::background_layer& layer,
                                          const litehtml::background_layer::conic_gradient& gradient,
                                          const litehtml::clipping*                         clip)
{
    auto* cr = reinterpret_cast<cairo_t*>(hdc);
    cairo_save(cr);
    apply_clip(cr, clip);

    clip_background_layer(cr, layer);

    cairo_pattern_t* pattern = create_conic_gradient_pattern(gradient.angle * M_PI / 180.0 - M_PI / 2.0,
                                                             gradient.radius, gradient.color_points);
    if(!pattern)
    {
        return;
    }

    // Translate a pattern to the (layer.origin_box.x, layer.origin_box.y) point
    litehtml::pointF position = gradient.position;

    position.x -= static_cast<float>(layer.origin_box.x);
    position.y -= static_cast<float>(layer.origin_box.y);

    draw_pattern(cr, pattern, layer,
                 [&position](cairo_t* cr, cairo_pattern_t* pattern, litehtml::pixel_t x, litehtml::pixel_t y,
                             litehtml::pixel_t w, litehtml::pixel_t h) {
                     cairo_matrix_t flib_m;
                     cairo_matrix_init_translate(&flib_m, -(position.x + static_cast<float>(x)),
                                                 -(position.y + static_cast<float>(y)));
                     cairo_pattern_set_matrix(pattern, &flib_m);

                     cairo_set_source(cr, pattern);
                     cairo_rectangle(cr, x, y, w, h);
                     cairo_fill(cr);
                 });

    cairo_pattern_destroy(pattern);
    cairo_restore(cr);
}
