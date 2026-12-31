#include "container_cairo.h"
#include "svg.h"
#include "litehtml/html.h"
#include "nanosvg/nanosvg.h"
#include "nanosvg/nanosvgrast.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <locale>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

using litehtml::operator""_px;

container_cairo_svg_image::~container_cairo_svg_image()
{
    if(image)
    {
        nsvgDelete(image);
    }
}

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

    std::string svg_fill_value(const litehtml::svg_paint& fill)
    {
        switch(fill.type)
        {
        case litehtml::svg_paint::paint_none:
            return "none";
        case litehtml::svg_paint::paint_url:
            return "url(" + fill.url + ")";
        case litehtml::svg_paint::paint_color:
            break;
        }
        char hex[8] = {};
        std::snprintf(hex, sizeof(hex), "#%02x%02x%02x", static_cast<unsigned>(fill.color.red),
                      static_cast<unsigned>(fill.color.green), static_cast<unsigned>(fill.color.blue));
        return hex;
    }

    // Removes the fill and (optionally) fill-opacity declarations from a style attribute value.
    std::string without_fill_declarations(const std::string& style, bool remove_opacity)
    {
        std::string result;
        size_t      pos = 0;
        while(pos <= style.size())
        {
            const size_t      semicolon   = style.find(';', pos);
            const size_t      end         = semicolon == std::string::npos ? style.size() : semicolon;
            const std::string declaration = litehtml::trim(style.substr(pos, end - pos));
            const size_t      colon       = declaration.find(':');

            std::string name =
                colon == std::string::npos ? std::string() : litehtml::trim(declaration.substr(0, colon));
            litehtml::lcase(name);
            if(!declaration.empty() && name != "fill" && !(remove_opacity && name == "fill-opacity"))
            {
                if(!result.empty())
                {
                    result += "; ";
                }
                result += declaration;
            }

            if(semicolon == std::string::npos)
            {
                break;
            }
            pos = semicolon + 1;
        }
        return result;
    }

    // Applies the computed CSS fill to the root <svg> element of the markup. The root's own fill (attribute
    // or style declaration) is replaced because litehtml already cascaded it with the correct priority;
    // inner shapes keep their own fill and inherit the root value when they don't set one.
    // A fill with alpha is applied through fill-opacity because nanosvg colors have no alpha channel.
    std::string apply_root_fill(const std::string& source, const litehtml::svg_paint& fill)
    {
        const size_t tag_open = source.find('<');
        if(tag_open == std::string::npos)
        {
            return source;
        }

        size_t pos = tag_open + 1;
        while(pos < source.size() && !is_svg_space(source[pos]) && source[pos] != '>' && source[pos] != '/')
        {
            ++pos;
        }
        if(pos == tag_open + 1)
        {
            return source;
        }
        const size_t name_end = pos;

        struct attribute_span
        {
            size_t      begin = 0;
            size_t      end   = 0;
            std::string name;
            std::string value;
        };

        std::vector<attribute_span> attributes;
        bool                        self_closing = false;
        while(pos < source.size())
        {
            while(pos < source.size() && is_svg_space(source[pos]))
            {
                ++pos;
            }
            if(pos >= source.size())
            {
                return source;
            }
            if(source[pos] == '/')
            {
                self_closing = true;
                ++pos;
                continue;
            }
            if(source[pos] == '>')
            {
                ++pos;
                break;
            }

            attribute_span attr;
            attr.begin = pos;
            while(pos < source.size() && !is_svg_space(source[pos]) && source[pos] != '=' && source[pos] != '>' &&
                  source[pos] != '/')
            {
                ++pos;
            }
            attr.name = source.substr(attr.begin, pos - attr.begin);
            if(attr.name.empty())
            {
                return source;
            }

            size_t value_pos = pos;
            while(value_pos < source.size() && is_svg_space(source[value_pos]))
            {
                ++value_pos;
            }
            if(value_pos < source.size() && source[value_pos] == '=')
            {
                pos = value_pos + 1;
                while(pos < source.size() && is_svg_space(source[pos]))
                {
                    ++pos;
                }

                if(pos < source.size() && (source[pos] == '"' || source[pos] == '\''))
                {
                    const char quote       = source[pos++];
                    const auto value_start = pos;
                    while(pos < source.size() && source[pos] != quote)
                    {
                        ++pos;
                    }
                    attr.value = source.substr(value_start, pos - value_start);
                    if(pos < source.size())
                    {
                        ++pos;
                    }
                } else
                {
                    const auto value_start = pos;
                    while(pos < source.size() && !is_svg_space(source[pos]) && source[pos] != '>')
                    {
                        ++pos;
                    }
                    attr.value = source.substr(value_start, pos - value_start);
                }
            }
            attr.end = pos;
            attributes.push_back(std::move(attr));
        }

        const bool remove_opacity = fill.type == litehtml::svg_paint::paint_color && fill.color.alpha < 255;

        std::string tag = source.substr(0, name_end);
        for(const auto& attr : attributes)
        {
            if(attr.name == "fill" || (remove_opacity && attr.name == "fill-opacity"))
            {
                continue;
            }
            if(attr.name == "style")
            {
                const std::string style = without_fill_declarations(attr.value, remove_opacity);
                if(!style.empty())
                {
                    tag += " style=\"" + style + "\"";
                }
                continue;
            }
            tag += ' ';
            tag += source.substr(attr.begin, attr.end - attr.begin);
        }

        tag += " fill=\"" + svg_fill_value(fill) + "\"";
        if(remove_opacity)
        {
            char opacity[16] = {};
            std::snprintf(opacity, sizeof(opacity), "%.4g", fill.color.alpha / 255.0);
            tag += " fill-opacity=\"";
            tag += opacity;
            tag += '"';
        }
        tag += self_closing ? "/>" : ">";
        return tag + source.substr(pos);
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

cairo_surface_t* rasterize_svg_image(const std::string& svg_code, double dpi)
{
    if(svg_code.empty())
    {
        return nullptr;
    }

    container_cairo_svg_image svg;
    parse_svg_viewport(svg_code.c_str(), svg);
    svg.image = parse_svg_image(svg_code, litehtml::web_color::black, static_cast<float>(dpi));
    if(!svg.image || svg.image->width <= 0 || svg.image->height <= 0)
    {
        return nullptr;
    }

    const int width  = std::max(1, static_cast<int>(std::ceil(svg.image->width)));
    const int height = std::max(1, static_cast<int>(std::ceil(svg.image->height)));
    if(width > max_svg_dimension || height > max_svg_dimension ||
       static_cast<long long>(width) * height > max_svg_pixels)
    {
        return nullptr;
    }

    const svg_mapping mapping = canvas_to_target(svg, static_cast<float>(width), static_cast<float>(height));
    float             raster_scale = std::max(mapping.scale_x, mapping.scale_y);
    if(raster_scale <= 0)
    {
        raster_scale = 1;
    }
    raster_scale = std::max(raster_scale, 0.05f);
    const double largest_side = std::max(svg.image->width, svg.image->height);
    if(largest_side > 0)
    {
        raster_scale = std::min(raster_scale, static_cast<float>(max_svg_dimension / largest_side));
    }
    const double pixel_count = static_cast<double>(svg.image->width) * svg.image->height;
    if(pixel_count > 0)
    {
        raster_scale =
            std::min(raster_scale, static_cast<float>(std::sqrt(static_cast<double>(max_svg_pixels) / pixel_count)));
    }
    if(raster_scale <= 0)
    {
        return nullptr;
    }

    cairo_surface_t* raster = rasterize_svg(svg.image, raster_scale);
    if(!raster)
    {
        return nullptr;
    }

    cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
    if(cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS)
    {
        cairo_surface_destroy(surface);
        cairo_surface_destroy(raster);
        return nullptr;
    }

    cairo_t* cr = cairo_create(surface);
    cairo_rectangle(cr, 0, 0, width, height);
    cairo_clip(cr);
    cairo_translate(cr, mapping.offset_x, mapping.offset_y);
    cairo_scale(cr, mapping.scale_x / raster_scale, mapping.scale_y / raster_scale);
    cairo_set_source_surface(cr, raster, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BILINEAR);
    cairo_paint(cr);
    cairo_destroy(cr);
    cairo_surface_destroy(raster);
    return surface;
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

    // Parse with the CSS initial color and fill; svg_draw() re-parses when the computed values differ.
    entry->source             = code;
    entry->uses_current_color = source_uses_current_color(code);
    entry->loaded_color       = litehtml::web_color::black;
    entry->image              = parse_svg_image(code, entry->loaded_color, static_cast<float>(get_screen_dpi()));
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
                               const litehtml::web_color& current_color, const litehtml::svg_paint& fill,
                               const litehtml::clipping* clip)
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

    const litehtml::web_color color = current_color.is_current_color ? litehtml::web_color::black : current_color;
    if(!svg.loaded_fill || *svg.loaded_fill != fill || (svg.uses_current_color && color != svg.loaded_color))
    {
        const std::string source = apply_root_fill(svg.source, fill);
        if(NSVGimage* image = parse_svg_image(source, color, static_cast<float>(get_screen_dpi())))
        {
            nsvgDelete(svg.image);
            svg.image              = image;
            svg.uses_current_color = source_uses_current_color(source);
        }
        // Avoid re-parsing on every draw when the new image could not be created.
        svg.loaded_fill  = fill;
        svg.loaded_color = color;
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
