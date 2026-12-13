// Measures document loading and document::render() on a local HTML file.
//
// The benchmark drives the Cairo/Pango reference container, so text metrics are the same as in the
// litehtml_gtkmm4 based browser. Image sizes are read with GdkPixbuf. No drawing happens, only
// parsing, style computation and layout, which is what "re-render" costs in the browser.
//
// usage: litehtml-render-benchmark <html-file> [width] [iterations] [--json] [--phases]
//
//   width       render width in CSS pixels (default 1260)
//   iterations  number of repeated document::render() calls to measure (default 5)
//   --json      print the result as a JSON object
//   --phases    print the litehtml::perf phase counters collected during the measured renders
//               (requires a library built with LITEHTML_ENABLE_PERF, see
//               LITEHTML_BUILD_RENDER_BENCHMARK in the CMake options)
//
// Example:
//   litehtml-render-benchmark ../../html/obama_modern.html 1260 10

#include "container_cairo_pango.h"

#include <gdk-pixbuf/gdk-pixbuf.h>
#include <litehtml.h>
#include <litehtml/perf.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace
{
    using clock = std::chrono::steady_clock;

    double elapsed_ms(clock::time_point from, clock::time_point to)
    {
        return std::chrono::duration<double, std::milli>(to - from).count();
    }

    std::string read_file(const std::string& path)
    {
        std::ifstream                        file(path, std::ios::binary);
        std::istreambuf_iterator<char>       begin(file);
        const std::istreambuf_iterator<char> end;
        return {begin, end};
    }

    // Resolves a possibly relative url against a base directory.
    std::string resolve_url(const std::string& base, const std::string& url)
    {
        const std::filesystem::path path(url);
        if(path.is_absolute() || base.empty())
        {
            return path.string();
        }
        return (std::filesystem::path(base) / path).string();
    }

    // Minimal browser container: it resolves stylesheets and images relative to the HTML file and
    // reports image sizes, but never draws. Text rendering and metrics come from
    // container_cairo_pango, the same as in the browser.
    class benchmark_container final : public container_cairo_pango
    {
      public:
        benchmark_container(std::string base_path, int width, int height) :
            m_base_path(std::move(base_path)),
            m_width(width),
            m_height(height)
        {
        }

        void set_caption(const char*) override {}
        void set_base_url(const char* base_url) override
        {
            if(base_url)
            {
                m_base_path = base_url;
            }
        }
        void link(const std::shared_ptr<litehtml::document>&, const litehtml::element::ptr&) override {}
        void on_anchor_click(const char*, const litehtml::element::ptr&) override {}
        void on_mouse_event(const litehtml::element::ptr&, litehtml::mouse_event) override {}
        void set_cursor(const char*) override {}

        void import_css(std::string& text, const std::string& url, std::string& baseurl) override
        {
            text = read_file(resolve_url(baseurl.empty() ? m_base_path : baseurl, url));
        }

        void get_viewport(litehtml::position& viewport) const override
        {
            viewport = litehtml::position(0, 0, m_width, m_height);
        }
        double get_screen_dpi() const override
        {
            return 96;
        }
        int get_screen_width() const override
        {
            return m_width;
        }
        int get_screen_height() const override
        {
            return m_height;
        }

        litehtml::uint_ptr load_image(const std::string& src, const std::string& baseurl,
                                      bool /*redraw_on_ready*/) override
        {
            GdkPixbuf* pixbuf =
                gdk_pixbuf_new_from_file(resolve_url(baseurl.empty() ? m_base_path : baseurl, src).c_str(), nullptr);
            if(!pixbuf)
            {
                return 0;
            }
            m_images.emplace_back(litehtml::pixel_t(gdk_pixbuf_get_width(pixbuf)),
                                  litehtml::pixel_t(gdk_pixbuf_get_height(pixbuf)));
            g_object_unref(pixbuf);
            return m_images.size();
        }

        void get_image_size(litehtml::uint_ptr image_id, litehtml::size& sz) override
        {
            if(image_id == 0 || image_id > m_images.size())
            {
                sz = litehtml::size();
                return;
            }
            sz = m_images[image_id - 1];
        }

        cairo_surface_t* get_image(litehtml::uint_ptr /*image_id*/) override
        {
            return nullptr;
        }

        void make_url(const char* url, const char* basepath, std::string& out) override
        {
            out = resolve_url(basepath != nullptr && *basepath != '\0' ? basepath : m_base_path, url);
        }

      private:
        std::string                 m_base_path;
        int                         m_width;
        int                         m_height;
        std::vector<litehtml::size> m_images;
    };

    struct options
    {
        std::string       file;
        litehtml::pixel_t width      = 1260;
        int               iterations = 5;
        bool              json       = false;
        bool              phases     = false;
    };

    void print_usage()
    {
        std::cerr << "usage: litehtml-render-benchmark <html-file> [width] [iterations] [--json] [--phases]\n";
    }

    bool parse_options(int argc, char* argv[], options& opts)
    {
        int positional = 0;
        for(int i = 1; i < argc; i++)
        {
            const std::string arg = argv[i];
            if(arg == "--json")
            {
                opts.json = true;
            } else if(arg == "--phases")
            {
                opts.phases = true;
            } else if(arg == "--help" || arg == "-h")
            {
                return false;
            } else if(opts.file.empty())
            {
                opts.file = arg;
            } else if(arg.find_first_not_of("0123456789") == std::string::npos)
            {
                const int value = std::atoi(arg.c_str());
                if(positional++ == 0)
                {
                    opts.width = litehtml::pixel_t(value);
                } else
                {
                    opts.iterations = std::max(1, value);
                }
            } else
            {
                return false;
            }
        }
        return !opts.file.empty();
    }

    void print_stats(const std::string& label, const std::vector<double>& samples, bool json, bool last)
    {
        if(samples.empty())
        {
            return;
        }
        std::vector<double> sorted = samples;
        std::sort(sorted.begin(), sorted.end());
        const double min_value    = sorted.front();
        const double median_value = sorted[sorted.size() / 2];
        const double max_value    = sorted.back();
        if(json)
        {
            std::cout << "\"" << label << "\":{\"min_ms\":" << min_value << ",\"median_ms\":" << median_value
                      << ",\"max_ms\":" << max_value << ",\"samples\":[";
            for(size_t i = 0; i < samples.size(); i++)
            {
                std::cout << (i != 0 ? "," : "") << samples[i];
            }
            std::cout << "]}" << (last ? "" : ",");
        } else
        {
            std::cout << "  " << label << ": min " << min_value << " ms, median " << median_value << " ms, max "
                      << max_value << " ms\n";
        }
    }
} // namespace

int main(int argc, char* argv[])
{
    options opts;
    if(!parse_options(argc, argv, opts))
    {
        print_usage();
        return 1;
    }

    const std::string html = read_file(opts.file);
    if(html.empty())
    {
        std::cerr << "cannot read " << opts.file << "\n";
        return 1;
    }
    const std::string base_path = std::filesystem::path(opts.file).parent_path().string();

    benchmark_container container(base_path, static_cast<int>(opts.width.value()), 720);

    if(opts.phases)
    {
        litehtml::perf::instance().reset();
        litehtml::perf::instance().start();
    }

    const auto   parse_start = clock::now();
    const auto   doc         = litehtml::document::createFromString(html, &container);
    const auto   parse_end   = clock::now();
    const double parse_ms    = elapsed_ms(parse_start, parse_end);

    const auto              first_start = clock::now();
    const litehtml::pixel_t best        = doc->render(opts.width);
    const double            first_ms    = elapsed_ms(first_start, clock::now());

    std::vector<double> samples;
    samples.reserve(opts.iterations);
    for(int i = 0; i < opts.iterations; i++)
    {
        const auto start = clock::now();
        doc->render(opts.width);
        samples.push_back(elapsed_ms(start, clock::now()));
    }
    if(opts.phases)
    {
        litehtml::perf::instance().stop();
    }

    std::vector<double> sorted = samples;
    std::sort(sorted.begin(), sorted.end());
    const double render_min    = sorted.empty() ? 0.0 : sorted.front();
    const double render_median = sorted.empty() ? 0.0 : sorted[sorted.size() / 2];
    const double render_max    = sorted.empty() ? 0.0 : sorted.back();

    if(opts.json)
    {
        std::cout << "{\"file\":\"" << opts.file << "\",\"width\":" << opts.width.value()
                  << ",\"best_width\":" << best.value() << ",\"iterations\":" << opts.iterations
                  << ",\"parse_ms\":" << parse_ms << ",\"first_render_ms\":" << first_ms
                  << ",\"document_width\":" << doc->width().value() << ",\"document_height\":" << doc->height().value()
                  << ",";
        print_stats("render", samples, true, true);
        std::cout << "}\n";
    } else
    {
        std::cout << "file: " << opts.file << "\n";
        std::cout << "width: " << opts.width.value() << " px, iterations: " << opts.iterations << "\n";
        std::cout << "parse + style: " << parse_ms << " ms\n";
        std::cout << "first render: " << first_ms << " ms (best width " << best.value() << " px)\n";
        std::cout << "document: " << doc->width().value() << " x " << doc->height().value() << " px\n";
        std::cout << "re-render (" << opts.iterations << "): min " << render_min << " ms, median " << render_median
                  << " ms, max " << render_max << " ms\n";
        std::cout << "re-render samples:";
        for(const double sample : samples)
        {
            std::cout << " " << sample;
        }
        std::cout << "\n";
    }

    if(opts.phases)
    {
        litehtml::perf::instance().print_all();
    }
    return 0;
}
