#ifndef LITEHTML_CAIRO_IMAGES_CACHE_H
#define LITEHTML_CAIRO_IMAGES_CACHE_H

#include <mutex>
#include <map>
#include <string>
#include <cairo.h>
#include "litehtml/types.h"

class cairo_surface_wrapper
{
    cairo_surface_t* surface;

  public:
    cairo_surface_wrapper() :
        surface(nullptr)
    {
    }
    cairo_surface_wrapper(const cairo_surface_wrapper& v) :
        surface(v.surface)
    {
        if(v.surface)
        {
            surface = cairo_surface_reference(v.surface);
        }
    }
    explicit cairo_surface_wrapper(cairo_surface_t* v) :
        surface(v)
    {
    }
    cairo_surface_wrapper(cairo_surface_wrapper&& v) noexcept
    {
        surface   = v.surface;
        v.surface = nullptr;
    }
    cairo_surface_wrapper& operator=(const cairo_surface_wrapper& v)
    {
        if(surface != v.surface)
        {
            if(surface)
            {
                cairo_surface_destroy(surface);
            }
            surface = v.surface ? cairo_surface_reference(v.surface) : nullptr;
        }
        return *this;
    }
    ~cairo_surface_wrapper()
    {
        if(surface)
        {
            cairo_surface_destroy(surface);
        }
    }
    cairo_surface_t* get()
    {
        return surface ? cairo_surface_reference(surface) : nullptr;
    }
    bool ready() const
    {
        return surface != nullptr;
    }
};

class cairo_images_cache
{
    struct image_entry
    {
        cairo_surface_wrapper surface;
        bool                  redraw_only = true;
    };
    std::mutex                                m_mutex;
    std::map<std::string, litehtml::uint_ptr> m_urls;
    std::map<litehtml::uint_ptr, image_entry> m_images;

  public:
    struct reservation
    {
        litehtml::uint_ptr image_id;
        bool               inserted;
        bool               render_ready;
    };

    bool add_image(litehtml::uint_ptr image_id, cairo_surface_t* image)
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        auto&                        entry = m_images.at(image_id);
        entry.surface                      = cairo_surface_wrapper(image);
        return entry.redraw_only;
    }

    cairo_surface_t* get_image(litehtml::uint_ptr image_id)
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        return m_images.at(image_id).surface.get();
    }

    reservation reserve(const std::string& url, bool redraw_only = true)
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        const auto                   result   = m_urls.emplace(url, m_images.size());
        const auto                   image_id = result.first->second;
        if(result.second)
        {
            m_images.emplace(image_id, image_entry{});
        }
        auto&      entry        = m_images.at(image_id);
        const bool render_ready = entry.redraw_only && !redraw_only && entry.surface.ready();
        entry.redraw_only       = entry.redraw_only && redraw_only;
        return {image_id, result.second, render_ready};
    }
};

#endif // LITEHTML_CAIRO_IMAGES_CACHE_H
