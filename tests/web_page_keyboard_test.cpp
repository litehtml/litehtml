#include "html_host.h"
#include "web_page.h"

#include "litehtml/el_select.h"
#include "litehtml/render_item.h"

#include <curl/curl.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <atomic>
#include <cerrno>
#include <condition_variable>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

using litehtml::operator""_px;

namespace
{
    bool check(bool condition, const char* message)
    {
        if(!condition)
        {
            std::cerr << message << '\n';
        }
        return condition;
    }

    class test_host : public litebrowser::html_host_interface
    {
      public:
        int                      popup_count  = 0;
        int                      submit_count = 0;
        std::vector<std::string> opened_urls;

        void open_url(const std::string& url) override
        {
            opened_urls.push_back(url);
        }
        void update_cursor() override {}
        void scroll_to(int /*x*/, int /*y*/) override {}
        void get_viewport(litehtml::position& viewport) const override
        {
            viewport = litehtml::position(0_px, 0_px, 800_px, 600_px);
        }
        void redraw_boxes(const litehtml::position::vector& /*boxes*/) override {}
        int  get_render_width() override
        {
            return 800;
        }
        double get_dpi() override
        {
            return 96.0;
        }
        int get_screen_width() override
        {
            return 800;
        }
        int get_screen_height() override
        {
            return 600;
        }
        cairo_surface_t* load_image(const std::string& /*path*/) override
        {
            return nullptr;
        }
        void show_select_popup(
            const litehtml::element::ptr& /*el*/, const char* /*element_id*/,
            const litehtml::select_control_data& /*data*/,
            const std::function<void(const litehtml::select_control_data&)>& /*on_selected*/) override
        {
            ++popup_count;
        }
        void submit_form(const litehtml::form_data& /*data*/) override
        {
            ++submit_count;
        }
        void transform_text(std::string& /*text*/, litehtml::text_transform /*tt*/) override {}
        void show_tooltip(const litehtml::element::ptr& /*el*/, const litehtml::position& /*pos*/,
                          const std::string& /*text*/) override
        {
        }
        void close_tooltip(const litehtml::element::ptr& /*el*/, const litehtml::position& /*pos*/,
                           const std::string& /*text*/) override
        {
        }
    };

    class test_notifier : public litebrowser::browser_notify_interface
    {
      public:
        std::promise<void> loaded;

        void redraw() override {}
        void render() override {}
        void update_state() override {}
        void on_set_caption(const std::string& /*caption*/) override {}
        void on_page_loaded(uint64_t /*web_page_id*/) override
        {
            try
            {
                loaded.set_value();
            }
            catch(const std::future_error&)
            {
            }
        }
    };

    class image_test_host : public test_host
    {
      public:
        std::promise<void>       decoding_started;
        std::promise<void>       release_decoder;
        std::shared_future<void> released = release_decoder.get_future().share();
        std::atomic<int>         decodes{0};

        cairo_surface_t* load_image(const std::string&) override
        {
            if(++decodes == 1)
            {
                decoding_started.set_value();
            }
            released.wait();
            return cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 20, 10);
        }
    };

    class image_test_notifier : public test_notifier
    {
      public:
        std::mutex              mutex;
        std::condition_variable changed;
        int                     renders = 0;
        int                     redraws = 0;

        void render() override
        {
            std::lock_guard<std::mutex> lock(mutex);
            ++renders;
            changed.notify_all();
        }
        void redraw() override
        {
            std::lock_guard<std::mutex> lock(mutex);
            ++redraws;
            changed.notify_all();
        }
    };

    class data_image_test_host : public test_host
    {
      public:
        int         decodes = 0;
        bool        png     = false;
        std::string bytes;
        std::string path;

        cairo_surface_t* load_image(const std::string& filename) override
        {
            ++decodes;
            path = filename;
            std::ifstream input(filename, std::ios::binary);
            bytes.assign(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
            auto* surface = png ? cairo_image_surface_create_from_png(filename.c_str())
                                : cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
            if(cairo_surface_status(surface) != CAIRO_STATUS_SUCCESS)
            {
                cairo_surface_destroy(surface);
                return nullptr;
            }
            return surface;
        }
    };

    class data_image_test_notifier : public test_notifier
    {
      public:
        int              renders = 0;
        int              redraws = 0;
        std::atomic<int> updates{0};

        void render() override
        {
            ++renders;
        }
        void redraw() override
        {
            ++redraws;
        }
        void update_state() override
        {
            ++updates;
        }
    };

    bool data_image_tests()
    {
        bool ok       = true;
        auto host     = std::make_shared<data_image_test_host>();
        auto notifier = std::make_shared<data_image_test_notifier>();
        auto page     = std::make_shared<litebrowser::web_page>(host.get(), notifier, 1);

        const std::string png_base64 =
            "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAIAAACQd1PeAAAADElEQVR4nGP4z8AAAAMBAQDJ/pLvAAAAAElFTkSuQmCC";
        const std::string png_percent = "%89%50%4E%47%0D%0A%1A%0A%00%00%00%0D%49%48%44%52%00%00%00%01%00%00%00%01"
                                        "%08%02%00%00%00%90%77%53%DE%00%00%00%0C%49%44%41%54%78%9C%63%F8%CF%C0%00"
                                        "%00%03%01%01%00%C9%FE%92%EF%00%00%00%00%49%45%4E%44%AE%42%60%82";
        host->png                     = true;
        const auto first = page->load_image("data:image/png;base64," + png_base64, "https://example.invalid/", true);
        litehtml::size dimensions;
        page->get_image_size(first, dimensions);
        ok                   &= check(dimensions.width == 1_px && dimensions.height == 1_px,
                                      "Base64 Data URLs decode a real PNG synchronously");
        const auto png_bytes  = host->bytes;
        ok                   &= check(!host->path.empty() && !std::filesystem::exists(host->path),
                                      "Data URL temporary files are removed after decoding");
        const auto again      = page->load_image("data:image/png;base64," + png_base64, "/different/base/", false);
        ok &= check(first == again && host->decodes == 1 && notifier->redraws == 1 && notifier->renders == 1,
                    "Data URLs share IDs across bases and promote ready images to layout once");
        page->load_image("data:image/png;base64," + png_base64, {}, false);
        ok &= check(notifier->renders == 1, "repeated intrinsic-size loads do not request layout again");
        const auto percent = page->load_image("data:image/png," + png_percent, {}, false);
        page->get_image_size(percent, dimensions);
        ok &= check(dimensions.width == 1_px && dimensions.height == 1_px && host->bytes == png_bytes &&
                        notifier->renders == 2,
                    "percent-encoded PNG bytes and intrinsic-size completion match Base64 loading");

        host->png = false;
        struct decode_case
        {
            const char* url;
            std::string bytes;
        };
        const std::vector<decode_case> cases = {
            {"DATA:;BASE64,SGVsbG8=", "Hello"},
            {"data:image/unknown;charset=UTF-8; base64  ,SGVs%62G8%3D", "Hello"},
            {"data:;base64,SGVsbG8", "Hello"},
            {"data:;base64, S G%09V%0As%0Db%0CG8= ", "Hello"},
            {"data:;base64,AAECA/7/", std::string("\0\1\2\3\xfe\xff", 6)},
            {"data:;base64,%2Bw%3D%3D", std::string("\xfb", 1)},
            {"data:;base64,+w==", std::string("\xfb", 1)},
            {"data:;base64,TQ==#not-base64", "M"},
            {"data:,%00%01%aF+", std::string("\0\1\xaf+", 4)},
            {"data:,a+b,c?d%23e#fragment", "a+b,c?d#e"},
            {"data:;charset=UTF-8,%25%2G%1%", "%%2G%1%"},
            {"data:image/png;base64=value,SGVsbG8=", "SGVsbG8="},
            {"data:image/png;base64;other=value,SGVsbG8=", "SGVsbG8="},
            {" \x01" "data:;base64,\n  SGVs\r\nbG8=\t\x1f ", "Hello"},
            {"data:,a\tb\nc\rd e", "abcd e"},
        };
        for(const auto& item : cases)
        {
            const int before = host->decodes;
            page->load_image(item.url, "file:///ignored/", true);
            ok &= check(host->decodes == before + 1 && host->bytes == item.bytes,
                        "Data URL payload matches the specification's exact bytes");
            ok &= check(!std::filesystem::exists(host->path), "decoded Data URL temporary file is cleaned up");
        }

        const char* invalid[]     = {"data:image/png;base64", "data:image/png#fragment,ignored",
                                     "data:;base64,A",        "data:;base64,A===",
                                     "data:;base64,AA=",      "data:;base64,AA===",
                                     "data:;base64,AA=A",     "data:;base64,AAAA!",
                                     "data:;base64,-_==",     "data:;base64,%FF",
                                     "data:;base64,AA%Q0"};
        const int   before        = host->decodes;
        const int   notifications = notifier->renders + notifier->redraws;
        for(const auto* url : invalid)
        {
            const auto id  = page->load_image(url, {}, true);
            ok            &= check(page->get_image(id) == nullptr, "malformed Data URLs retain a failed image ID");
            ok &= check(page->load_image(url, {}, false) == id, "malformed Data URLs retain their cached ID");
        }
        ok &= check(host->decodes == before && notifier->renders + notifier->redraws == notifications,
                    "malformed Data URLs do not reach the image decoder or notify success");

        host->png             = true;
        const auto bad_image  = page->load_image("data:image/png,not-a-png", {}, true);
        ok                   &= check(page->get_image(bad_image) == nullptr && !std::filesystem::exists(host->path),
                                      "invalid image content fails decoding and removes its temporary file");
        const auto empty      = page->load_image("data:,", {}, false);
        ok &= check(page->get_image(empty) == nullptr && host->bytes.empty() && !std::filesystem::exists(host->path),
                    "empty Data URLs reach the decoder and clean up on failure");
        const int failed_decodes = host->decodes;
        ok &= check(page->load_image("data:image/png,not-a-png", {}, false) == bad_image &&
                        host->decodes == failed_decodes && notifier->renders + notifier->redraws == notifications,
                    "failed image decodes remain cached without successful completion notifications");
        ok &= check(!page->is_downloading() && notifier->updates == 0, "Data URL loading never enqueues network work");
        page->stop_loading();
        return ok;
    }

    bool image_id_tests()
    {
        bool               ok = true;
        cairo_images_cache cache;
        const auto         pending = cache.reserve("image", true);
        ok                &= check(cache.get_image(pending.image_id) == nullptr, "pending IDs have no decoded surface");
        const auto shared  = cache.reserve("image", false);
        ok                &= check(shared.image_id == pending.image_id && !shared.inserted,
                                   "repeated loads reserve one ID before decoding");
        auto* surface      = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 20, 10);
        ok &= check(!cache.add_image(pending.image_id, surface), "intrinsic-size callers promote completion to layout");
        auto* referenced  = cache.get_image(shared.image_id);
        ok               &= check(referenced == surface && cairo_surface_get_reference_count(surface) == 2,
                                  "ID lookup returns an owned reference to the completed surface");
        cairo_surface_destroy(referenced);
        cache.add_image(pending.image_id, nullptr);
        ok &= check(cache.get_image(shared.image_id) == nullptr && cache.reserve("image").image_id == pending.image_id,
                    "failed resources retain their ID and null surfaces are safe");
        const auto failed = cache.reserve("");
        cache.add_image(failed.image_id, nullptr);
        ok               &= check(failed.image_id != pending.image_id && cache.reserve("").image_id == failed.image_id,
                                  "invalid URLs still receive a stable distinct ID");
        const auto ready  = cache.reserve("ready");
        cache.add_image(ready.image_id, cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1));
        ok &= check(cache.reserve("ready", false).render_ready && !cache.reserve("ready", false).render_ready,
                    "late intrinsic-size callers request layout once for an already-ready resource");

        const auto image_path =
            std::filesystem::temp_directory_path() / ("litehtml-webpage-image-" + std::to_string(getpid()) + ".data");
        {
            std::ofstream image(image_path);
            image << "test image data";
        }
        auto       host       = std::make_shared<image_test_host>();
        auto       notifier   = std::make_shared<image_test_notifier>();
        auto       page       = std::make_shared<litebrowser::web_page>(host.get(), notifier, 1);
        auto       decoding   = host->decoding_started.get_future();
        const auto image_url  = "file://localhost" + image_path.string();
        const auto first      = page->load_image(image_url, {}, true);
        const bool started    = decoding.wait_for(std::chrono::seconds(10)) == std::future_status::ready;
        ok                   &= check(started, "local image request reaches the decoder");
        const auto again      = page->load_image(image_path.filename().string(),
                                                 "file://localhost" + image_path.parent_path().string() + "/", false);
        ok                   &= check(first == again, "equivalent resolved URLs reuse the pending webpage ID");
        litehtml::size dimensions;
        page->get_image_size(first, dimensions);
        ok &= check(dimensions.width == 0_px && dimensions.height == 0_px, "pending webpage images report zero size");
        host->release_decoder.set_value();
        {
            std::unique_lock<std::mutex> lock(notifier->mutex);
            ok &= check(notifier->changed.wait_for(lock, std::chrono::seconds(10),
                                                   [&] { return notifier->renders + notifier->redraws > 0; }),
                        "image completion notifies the host");
            ok &= check(notifier->renders == 1 && notifier->redraws == 0,
                        "a shared intrinsic-size image completes with layout rather than redraw");
        }
        page->get_image_size(first, dimensions);
        ok &= check(dimensions.width == 20_px && dimensions.height == 10_px,
                    "decoding updates dimensions without changing the webpage ID");
        ok &= check(page->load_image(image_url, {}, true) == first && host->decodes == 1,
                    "ready images retain their ID and are not decoded again");
        page->stop_loading();
        std::filesystem::remove(image_path);
        return ok;
    }

    int listen_local(int& port)
    {
        int         fd = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in addr{};
        addr.sin_family      = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t len        = sizeof(addr);
        if(fd < 0 || bind(fd, reinterpret_cast<sockaddr*>(&addr), len) != 0 || listen(fd, 8) != 0 ||
           getsockname(fd, reinterpret_cast<sockaddr*>(&addr), &len) != 0)
        {
            if(fd >= 0)
            {
                close(fd);
            }
            return -1;
        }
        port = ntohs(addr.sin_port);
        return fd;
    }

    // Minimal HTTP/1.1 server answering every request with "ok" and keeping connections open.
    class keep_alive_server
    {
        int               m_listen = -1;
        int               m_conn   = -1;
        std::mutex        m_conn_mutex;
        std::thread       m_thread;
        std::atomic<bool> m_stop{false};

      public:
        int              port = 0;
        std::atomic<int> connections{0};
        std::atomic<int> requests{0};

        keep_alive_server()
        {
            m_listen = listen_local(port);
            if(m_listen >= 0)
            {
                m_thread = std::thread([this] { run(); });
            }
        }
        ~keep_alive_server()
        {
            if(m_listen < 0)
            {
                return;
            }
            {
                std::lock_guard<std::mutex> lock(m_conn_mutex);
                m_stop = true;
                if(m_conn >= 0)
                {
                    // shutdown() wakes a blocked recv() on a connected socket on every platform.
                    shutdown(m_conn, SHUT_RDWR);
                }
            }
            m_thread.join();
            close(m_listen);
        }

      private:
        void run()
        {
            while(!m_stop)
            {
                // poll() with a timeout lets the destructor stop the thread on every platform:
                // shutdown() on a listening socket does not wake a blocking accept() on macOS/BSD.
                pollfd pfd{};
                pfd.fd     = m_listen;
                pfd.events = POLLIN;
                const int ready = poll(&pfd, 1, 100);
                if(ready < 0)
                {
                    if(m_stop || errno != EINTR)
                    {
                        return;
                    }
                    continue;
                }
                if(ready == 0)
                {
                    continue;
                }
                if((pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0)
                {
                    return;
                }

                const int conn = accept(m_listen, nullptr, nullptr);
                if(conn < 0)
                {
                    continue;
                }
#ifdef SO_NOSIGPIPE
                int no_sigpipe = 1;
                setsockopt(conn, SOL_SOCKET, SO_NOSIGPIPE, &no_sigpipe,
                           static_cast<socklen_t>(sizeof(no_sigpipe)));
#endif
                {
                    std::lock_guard<std::mutex> lock(m_conn_mutex);
                    if(m_stop)
                    {
                        close(conn);
                        return;
                    }
                    m_conn = conn;
                }
                ++connections;
                std::string buffer;
                char        chunk[4096];
                ssize_t     received;
                while(!m_stop && (received = recv(conn, chunk, sizeof(chunk), 0)) > 0)
                {
                    buffer.append(chunk, static_cast<size_t>(received));
                    size_t end;
                    while((end = buffer.find("\r\n\r\n")) != std::string::npos)
                    {
                        buffer.erase(0, end + 4);
                        ++requests;
                        static const char response[] = "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok";
                        send(conn, response, sizeof(response) - 1, MSG_NOSIGNAL);
                    }
                }
                {
                    std::lock_guard<std::mutex> lock(m_conn_mutex);
                    close(conn);
                    m_conn = -1;
                }
            }
        }
    };

    bool request_pool_tests()
    {
        bool ok = true;

        keep_alive_server server;
        ok &= check(server.port > 0, "the local HTTP server should start");
        const auto url = "http://127.0.0.1:" + std::to_string(server.port) + "/";
        const auto get = [&](litebrowser::http_requests_pool& pool, const std::string& path) {
            auto result = std::make_shared<std::promise<std::string>>();
            auto future = result->get_future();
            auto body   = std::make_shared<std::string>();
            pool.enqueue(
                url + path,
                [body](void* data, size_t len, size_t, size_t) { body->append(static_cast<char*>(data), len); },
                [result, body](u_int32_t status, u_int32_t err, const std::string&, const std::string&) {
                    result->set_value(err == 0 && status == 200 ? *body : "error");
                });
            return future.wait_for(std::chrono::seconds(10)) == std::future_status::ready ? future.get() : "timeout";
        };
        {
            auto first = std::make_unique<litebrowser::http_requests_pool>(2, nullptr);
            ok        &= check(get(*first, "a") == "ok" && get(*first, "b") == "ok", "pooled GET requests succeed");
            // A page replacing another one (navigation) keeps using the open connection.
            litebrowser::http_requests_pool second(2, nullptr);
            first.reset();
            ok &= check(get(second, "c") == "ok" && get(second, "d") == "ok", "requests from a new pool succeed");
        }
        ok &= check(server.requests == 4 && server.connections == 1,
                    "sequential requests to one host reuse a keep-alive connection across pools");

        int  silent_port = 0;
        int  silent      = listen_local(silent_port);
        auto aborted     = std::make_shared<std::promise<u_int32_t>>();
        auto aborted_err = aborted->get_future();
        {
            litebrowser::http_requests_pool pool(1, nullptr);
            const auto hanging_url = "http://127.0.0.1:" + std::to_string(silent_port) + "/";
            pool.enqueue(hanging_url, nullptr,
                         [aborted](u_int32_t, u_int32_t err, const std::string&, const std::string&) {
                             aborted->set_value(err);
                         });
            ok              &= check(pool.is_downloading(), "a pending request is reported as downloading");
            const auto start = std::chrono::steady_clock::now();
            pool.stop();
            ok &= check(std::chrono::steady_clock::now() - start < std::chrono::seconds(5) &&
                            aborted_err.wait_for(std::chrono::seconds(0)) == std::future_status::ready &&
                            aborted_err.get() == CURLE_ABORTED_BY_CALLBACK && !pool.is_downloading(),
                        "stop() aborts in-flight transfers and runs their finish callbacks");
            u_int32_t late_err = 0;
            pool.enqueue(hanging_url, nullptr,
                         [&late_err](u_int32_t, u_int32_t err, const std::string&, const std::string&) {
                             late_err = err;
                         });
            ok &= check(late_err == CURLE_ABORTED_BY_CALLBACK, "requests queued after stop() finish as aborted");
        }
        if(silent >= 0)
        {
            close(silent);
        }
        return ok;
    }

    class counting_host : public test_host
    {
      public:
        std::atomic<int> decodes{0};

        cairo_surface_t* load_image(const std::string& /*path*/) override
        {
            ++decodes;
            return nullptr;
        }
    };

    bool single_worker_page_tests()
    {
        bool       ok  = true;
        const auto dir = std::filesystem::temp_directory_path() / ("litehtml-webpage-load-" + std::to_string(getpid()));
        std::filesystem::create_directories(dir);
        {
            std::ofstream(dir / "style.css") << "#box{width:123px;height:45px}";
            std::ofstream(dir / "a.png") << "a";
            std::ofstream(dir / "b.png") << "b";
            std::ofstream(dir / "page.html") << "<!doctype html><link rel=stylesheet href=\"style.css\">"
                                                "<div id=box></div><img src=\"a.png\"><img src=\"b.png\">";
        }
        auto host     = std::make_shared<counting_host>();
        auto notifier = std::make_shared<test_notifier>();
        auto page     = std::make_shared<litebrowser::web_page>(host.get(), notifier, 1);
        auto loaded   = notifier->loaded.get_future();
        page->open((dir / "page.html").string(), "");
        // With one worker the page callback waits for the stylesheet while occupying the only worker.
        const bool page_loaded  = loaded.wait_for(std::chrono::seconds(10)) == std::future_status::ready;
        ok                     &= check(page_loaded, "a page with a stylesheet loads with a single worker");
        if(page_loaded)
        {
            litehtml::pixel_t width = 0;
            page->run_with_document([&](const std::shared_ptr<litehtml::document>& doc) {
                if(auto box = doc->root()->select_one("#box"))
                {
                    width = box->get_placement().width;
                }
            });
            ok &= check(width == 123_px, "the external stylesheet is applied");
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
            while((page->is_downloading() || host->decodes < 2) && std::chrono::steady_clock::now() < deadline)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            ok &= check(host->decodes == 2 && !page->is_downloading(), "all page images are downloaded");
        }
        page->stop_loading();
        std::filesystem::remove_all(dir);
        return ok;
    }

    // A page laid out before its images were decoded must use their dimensions when they arrive:
    // floats, inline blocks and table cells are sized from the intrinsic sizes cached by render().
    bool image_layout_invalidation_tests()
    {
        bool       ok = true;
        const auto dir =
            std::filesystem::temp_directory_path() / ("litehtml-webpage-images-" + std::to_string(getpid()));
        std::filesystem::create_directories(dir);
        {
            std::ofstream(dir / "a.png") << "a";
            std::ofstream(dir / "b.png") << "b";
            std::ofstream(dir / "page.html") << "<!doctype html><style>body,ul{margin:0;padding:0}"
                                                "li{float:left}</style><ul>"
                                                "<li id=\"first\"><img src=\"a.png\"></li>"
                                                "<li id=\"second\"><img src=\"b.png\"></li></ul>";
        }
        // The decoder blocks until the page is loaded, so the first layout always sees 0x0 images.
        auto host     = std::make_shared<image_test_host>();
        auto notifier = std::make_shared<test_notifier>();
        auto page     = std::make_shared<litebrowser::web_page>(host.get(), notifier, 2);
        auto loaded   = notifier->loaded.get_future();
        page->open((dir / "page.html").string(), "");
        ok &= check(loaded.wait_for(std::chrono::seconds(10)) == std::future_status::ready,
                    "the image layout page loads");
        host->release_decoder.set_value();
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while((page->is_downloading() || host->decodes < 2) && std::chrono::steady_clock::now() < deadline)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        ok &= check(host->decodes == 2 && !page->is_downloading(), "both layout images are downloaded");
        // This is what html_widget::render() runs for the render notification of a finished image.
        page->render(800);
        litehtml::position first;
        litehtml::position second;
        page->run_with_document([&](const std::shared_ptr<litehtml::document>& doc) {
            if(auto el = doc->root()->select_one("#first"))
            {
                first = el->get_placement();
            }
            if(auto el = doc->root()->select_one("#second"))
            {
                second = el->get_placement();
            }
        });
        ok &= check(first.width == 20_px && second.x == 20_px && second.width == 20_px,
                    "floated images are laid out with the decoded dimensions after the late render");
        page->stop_loading();
        std::filesystem::remove_all(dir);
        return ok;
    }

    // A percentage-sized image in an auto-height container takes its height from the decoded
    // aspect ratio. Its completion must invalidate the layout cache and request a render, not only
    // a redraw, or the image keeps its initial empty box until an unrelated resize.
    bool percentage_image_layout_invalidation_tests()
    {
        bool       ok = true;
        const auto dir =
            std::filesystem::temp_directory_path() / ("litehtml-webpage-percent-images-" + std::to_string(getpid()));
        std::filesystem::create_directories(dir);
        {
            std::ofstream(dir / "a.png") << "a";
            std::ofstream(dir / "img.html") << "<!doctype html><style>body{margin:0}"
                                               ".media{width:250px}"
                                               ".media a{display:block;width:100%;height:100%}"
                                               ".media img{display:block;width:100%;height:100%}"
                                               "</style><div class=media><a><img id=target src=a.png></a></div>";
            std::ofstream(dir / "input.html")
                << "<!doctype html><style>body{margin:0}"
                   ".media{width:250px}"
                   ".media input{display:block;width:100%;height:100%}"
                   "</style><div class=media><input id=target type=image src=a.png></div>";
            std::ofstream(dir / "fixed.html") << "<!doctype html><style>body{margin:0}"
                                                 "#target{display:block;width:100px;height:40px}"
                                                 "</style><img id=target src=a.png>";
        }
        const auto placement = [](const std::shared_ptr<litebrowser::web_page>& page, const char* selector) {
            litehtml::position result;
            page->run_with_document([&](const std::shared_ptr<litehtml::document>& doc) {
                if(auto el = doc->root()->select_one(selector))
                {
                    result = el->get_placement();
                }
            });
            return result;
        };
        const auto wait_for_image = [](const std::shared_ptr<litebrowser::web_page>& page,
                                       const std::shared_ptr<image_test_host>&       host) {
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
            while((page->is_downloading() || host->decodes < 1) && std::chrono::steady_clock::now() < deadline)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            return host->decodes == 1 && !page->is_downloading();
        };

        {
            auto host     = std::make_shared<image_test_host>();
            auto notifier = std::make_shared<image_test_notifier>();
            auto page     = std::make_shared<litebrowser::web_page>(host.get(), notifier, 1);
            auto loaded   = notifier->loaded.get_future();
            page->open((dir / "img.html").string(), "");
            ok &= check(loaded.wait_for(std::chrono::seconds(10)) == std::future_status::ready,
                        "the percentage-sized image page loads");
            ok &= check(placement(page, "#target").height == 0_px,
                        "the image starts with an unresolved percentage height");
            host->release_decoder.set_value();
            ok &= check(wait_for_image(page, host), "the percentage-sized image is decoded");
            {
                std::unique_lock<std::mutex> lock(notifier->mutex);
                ok &= check(notifier->changed.wait_for(lock, std::chrono::seconds(10),
                                                       [&] { return notifier->renders + notifier->redraws > 0; }),
                            "the percentage-sized image completion notifies the host");
                ok &= check(notifier->renders == 1 && notifier->redraws == 0,
                            "a percentage-sized image must request layout instead of only a redraw");
            }
            page->render_if_needed(800);
            const auto target  = placement(page, "#target");
            ok                &= check(target.width == 250_px && target.height == 125_px,
                                       "render_if_needed must lay out the decoded percentage-sized image");
            page->stop_loading();
        }

        {
            auto host     = std::make_shared<image_test_host>();
            auto notifier = std::make_shared<image_test_notifier>();
            auto page     = std::make_shared<litebrowser::web_page>(host.get(), notifier, 1);
            auto loaded   = notifier->loaded.get_future();
            page->open((dir / "input.html").string(), "");
            ok &= check(loaded.wait_for(std::chrono::seconds(10)) == std::future_status::ready,
                        "the percentage-sized image input page loads");
            host->release_decoder.set_value();
            ok &= check(wait_for_image(page, host), "the percentage-sized image input is decoded");
            {
                std::unique_lock<std::mutex> lock(notifier->mutex);
                ok &= check(notifier->changed.wait_for(lock, std::chrono::seconds(10),
                                                       [&] { return notifier->renders + notifier->redraws > 0; }),
                            "the percentage-sized image input completion notifies the host");
                ok &= check(notifier->renders == 1 && notifier->redraws == 0,
                            "a percentage-sized image input must request layout instead of only a redraw");
            }
            page->render_if_needed(800);
            const auto target = placement(page, "#target");
            // Form controls keep the decoded height rather than transferring the image ratio.
            ok &= check(target.width == 250_px && target.height == 10_px,
                        "render_if_needed must lay out the decoded percentage-sized image input");
            page->stop_loading();
        }

        {
            auto host     = std::make_shared<image_test_host>();
            auto notifier = std::make_shared<image_test_notifier>();
            auto page     = std::make_shared<litebrowser::web_page>(host.get(), notifier, 1);
            auto loaded   = notifier->loaded.get_future();
            page->open((dir / "fixed.html").string(), "");
            ok                &= check(loaded.wait_for(std::chrono::seconds(10)) == std::future_status::ready,
                                       "the fixed-size image page loads");
            const auto before  = placement(page, "#target");
            ok                &= check(before.width == 100_px && before.height == 40_px,
                                       "the fixed-size image has a definite box before decoding");
            host->release_decoder.set_value();
            ok &= check(wait_for_image(page, host), "the fixed-size image is decoded");
            {
                std::unique_lock<std::mutex> lock(notifier->mutex);
                ok &= check(notifier->changed.wait_for(lock, std::chrono::seconds(10),
                                                       [&] { return notifier->renders + notifier->redraws > 0; }),
                            "the fixed-size image completion notifies the host");
                ok &= check(notifier->renders == 0 && notifier->redraws == 1,
                            "a fixed-size image completion only requests a redraw");
            }
            page->stop_loading();
        }

        std::filesystem::remove_all(dir);
        return ok;
    }

    // More font files than cairo-ft keeps open (10), so faces are evicted while other threads use them.
    std::string many_fonts_html(int size_offset)
    {
        std::string       html = "<!doctype html><body>";
        PangoFontFamily** families{};
        int               count{};
        pango_font_map_list_families(pango_cairo_font_map_get_default(), &families, &count);
        for(int i = 0; i < count && i < 60; i++)
        {
            const std::string name = pango_font_family_get_name(families[i]);
            for(const char* style : {"", "font-weight:bold;", "font-style:italic;"})
            {
                html += "<p style=\"font-family:'" + name + "';" + style + "font-size:" + std::to_string(8 + (i + size_offset) % 120) +
                        "px\">The quick brown fox " + std::to_string(i) + " jumps over the lazy dog</p>";
            }
        }
        g_free(families);
        return html + "<input value=\"input text\"></body>";
    }

    bool concurrent_text_tests()
    {
        const auto dir = std::filesystem::temp_directory_path() / ("litehtml-webpage-fonts-" + std::to_string(getpid()));
        std::filesystem::create_directories(dir);
        const auto page_path = (dir / "page.html").string();
        std::ofstream(page_path) << many_fonts_html(0);

        auto host     = std::make_shared<test_host>();
        auto notifier = std::make_shared<test_notifier>();
        auto drawn    = std::make_shared<litebrowser::web_page>(host.get(), notifier, 4);
        auto loaded   = notifier->loaded.get_future();
        drawn->open(page_path, "");
        bool ok = check(loaded.wait_for(std::chrono::seconds(30)) == std::future_status::ready,
                        "the many-fonts page loads");

        std::atomic<bool> stop{false};
        std::thread       painter([&] {
            cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 800, 600);
            cairo_t*         cr      = cairo_create(surface);
            litehtml::position clip(0, 0, 800, 600);
            while(!stop)
            {
                drawn->draw(reinterpret_cast<litehtml::uint_ptr>(cr), 0, 0, &clip);
            }
            cairo_destroy(cr);
            cairo_surface_destroy(surface);
        });

        // Documents are built and measured on the pool workers while the painter draws.
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        int        built    = 0;
        int        round    = 0;
        while(ok && std::chrono::steady_clock::now() < deadline)
        {
            // New font sizes every round defeat the glyph caches, so FreeType faces keep being reopened.
            const auto round_path = (dir / ("round" + std::to_string(++round) + ".html")).string();
            std::ofstream(round_path) << many_fonts_html(round * 7);
            std::vector<std::pair<std::shared_ptr<test_notifier>, std::shared_ptr<litebrowser::web_page>>> pages;
            std::vector<std::future<void>>                                                             futures;
            for(int i = 0; i < 4; i++)
            {
                auto n = std::make_shared<test_notifier>();
                futures.push_back(n->loaded.get_future());
                pages.emplace_back(n, std::make_shared<litebrowser::web_page>(host.get(), n, 4));
                pages.back().second->open(round_path, "");
            }
            for(auto& f : futures)
            {
                ok &= check(f.wait_for(std::chrono::seconds(30)) == std::future_status::ready,
                            "a page loads while another page is drawn");
                built++;
            }
            for(auto& p : pages)
            {
                p.second->stop_loading();
            }
        }
        stop = true;
        painter.join();
        ok &= check(built > 0, "pages were built concurrently with drawing");
        drawn->stop_loading();
        std::filesystem::remove_all(dir);
        return ok;
    }

    std::vector<int> selected_flags(const litehtml::element::ptr& el)
    {
        std::vector<int> flags;
        const auto       data = el->get_control_data();
        if(const auto* select = std::get_if<litehtml::select_control_data>(&data))
        {
            for(const auto& group : select->groups)
            {
                for(const auto& option : group.options)
                {
                    flags.push_back(option.selected ? 1 : 0);
                }
            }
        }
        return flags;
    }

    litebrowser::key_event_result press(const std::shared_ptr<litebrowser::web_page>& page,
                                        decltype(litebrowser::key_event::kind) kind, bool shift = false,
                                        bool ctrl = false)
    {
        litebrowser::key_event event;
        event.kind  = kind;
        event.shift = shift;
        event.ctrl  = ctrl;
        return page->on_key_event(event);
    }

    litebrowser::key_event_result type_text(const std::shared_ptr<litebrowser::web_page>& page, const std::string& text)
    {
        litebrowser::key_event event;
        event.kind = litebrowser::key_event::kind::character;
        event.text = text;
        return page->on_key_event(event);
    }
} // namespace

int main()
{
    if(curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK)
    {
        std::cerr << "curl_global_init failed\n";
        return 1;
    }

    std::cout << "data image tests" << std::endl;
    bool ok  = data_image_tests();
    std::cout << "image id tests" << std::endl;
    ok      &= image_id_tests();
    std::cout << "request pool tests" << std::endl;
    ok      &= request_pool_tests();
    std::cout << "single worker page tests" << std::endl;
    ok      &= single_worker_page_tests();
    std::cout << "image layout invalidation tests" << std::endl;
    ok      &= image_layout_invalidation_tests();
    std::cout << "percentage image layout invalidation tests" << std::endl;
    ok      &= percentage_image_layout_invalidation_tests();
    std::cout << "concurrent text tests" << std::endl;
    ok      &= concurrent_text_tests();

    std::cout << "webpage keyboard tests" << std::endl;
    const auto html_path =
        std::filesystem::temp_directory_path() / ("litehtml-webpage-keyboard-" + std::to_string(getpid()) + ".html");

    {
        std::ofstream html(html_path);
        html << "<!doctype html><style>body{margin:0;font-size:16px;line-height:20px}</style>"
                "<a id=link_fragment href='#target'>fragment</a>"
                "<a id=link_external href='https://example.com/page'>external</a>"
                "<a id=link_nohref tabindex='0'>no href</a>"
                "<div id=focusable tabindex='0'>focusable</div>"
                "<div id=target>target</div>"
                "<select id=s size=4><option>one</option><option>two</option><option>three</option>"
                "<option disabled>four</option><option>five</option><option>six</option></select>"
                "<select id=m multiple size=4><option>one</option><option>two</option><option>three</option>"
                "<option disabled>four</option><option>five</option><option>six</option></select>"
                "<select id=g multiple size=3><option>top</option><optgroup label=\"Group A\">"
                "<option>a1</option><option>a2</option></optgroup><optgroup label=\"Group B\">"
                "<option>b1</option></optgroup></select>"
                "<select id=d><option>alpha</option><option>beta</option></select>"
                "<div id=scroller style='width:120px;height:40px;overflow:auto'>"
                "<div style='height:40px'></div><div style='height:40px'></div>"
                "<div style='height:40px'><a id=scroll_link href='#target'>scroll link</a></div>"
                "<div style='height:40px'>"
                "<input id=scroll_input type=text style='display:block;width:80px;height:20px;margin:0;"
                "padding:0;border:0'></div>"
                "<div style='height:40px'></div></div>";
    }

    auto host     = std::make_shared<test_host>();
    auto notifier = std::make_shared<test_notifier>();
    auto page     = std::make_shared<litebrowser::web_page>(host.get(), notifier, 1);

    auto loaded = notifier->loaded.get_future();
    page->open(html_path.string(), "");
    if(loaded.wait_for(std::chrono::seconds(10)) != std::future_status::ready)
    {
        std::cerr << "web page did not load\n";
        std::filesystem::remove(html_path);
        curl_global_cleanup();
        return 1;
    }

    const auto focus = [&](const char* id) {
        litehtml::element::ptr element;
        page->run_with_document([&](const std::shared_ptr<litehtml::document>& doc) {
            element = doc->root()->select_one(id);
            doc->set_focus(element, true, [](const litehtml::position&) {});
        });
        return element;
    };

    const auto focused_id = [&]() {
        std::string id;
        page->run_with_document([&](const std::shared_ptr<litehtml::document>& doc) {
            if(const auto element = doc->get_focused_element())
            {
                if(const char* attr = element->get_attr("id"))
                {
                    id = attr;
                }
            }
        });
        return id;
    };

    const auto no_redraw = [](const litehtml::position&) {};

    host->opened_urls.clear();
    ok &=
        check(page->focus_next(no_redraw) && focused_id() == "link_fragment", "focus_next should focus the first link");
    ok &= check(press(page, litebrowser::key_event::kind::enter).handled,
                "Enter should activate a keyboard-focused link");
    ok &= check(host->opened_urls.size() == 1 && host->opened_urls.back() == html_path.string() + "#target",
                "Enter should open the focused fragment link");

    ok &= check(page->focus_next(no_redraw) && focused_id() == "link_external",
                "focus_next should move to the next link");
    ok &= check(!press(page, litebrowser::key_event::kind::space).handled && host->opened_urls.size() == 1,
                "Space should not activate a focused link");
    ok &=
        check(press(page, litebrowser::key_event::kind::enter).handled, "Enter should activate the next focused link");
    ok &= check(host->opened_urls.size() == 2 && host->opened_urls.back() == "https://example.com/page",
                "Enter should open the focused absolute link");

    ok &= check(page->focus_next(no_redraw) && focused_id() == "link_nohref",
                "focus_next should focus an anchor without href");
    ok &= check(!press(page, litebrowser::key_event::kind::enter).handled && host->opened_urls.size() == 2,
                "Enter should not activate an anchor without href");

    ok &= check(page->focus_next(no_redraw) && focused_id() == "focusable",
                "focus_next should focus a non-link tabindex element");
    ok &= check(!press(page, litebrowser::key_event::kind::enter).handled && host->opened_urls.size() == 2,
                "Enter should not activate a non-link focused element");

    page->run_with_document(
        [&](const std::shared_ptr<litehtml::document>& doc) { doc->set_focus(nullptr, false, no_redraw); });
    ok &= check(!press(page, litebrowser::key_event::kind::enter).handled && host->opened_urls.size() == 2,
                "Enter without focus should not activate a link");

    const auto single  = focus("#s");
    ok                &= check(single != nullptr, "single listbox should exist");

    ok &= check(press(page, litebrowser::key_event::kind::down).handled, "Down should be consumed by a listbox");
    ok &= check(selected_flags(single) == std::vector<int>({1, 0, 0, 0, 0, 0}), "Down should select the first option");
    press(page, litebrowser::key_event::kind::down);
    ok &= check(selected_flags(single) == std::vector<int>({0, 1, 0, 0, 0, 0}), "Down should move to the next option");
    press(page, litebrowser::key_event::kind::up);
    ok &=
        check(selected_flags(single) == std::vector<int>({1, 0, 0, 0, 0, 0}), "Up should move to the previous option");
    press(page, litebrowser::key_event::kind::end);
    ok &= check(selected_flags(single) == std::vector<int>({0, 0, 0, 0, 0, 1}), "End should select the last option");
    press(page, litebrowser::key_event::kind::home);
    ok &= check(selected_flags(single) == std::vector<int>({1, 0, 0, 0, 0, 0}), "Home should select the first option");
    press(page, litebrowser::key_event::kind::page_down);
    ok &= check(selected_flags(single) == std::vector<int>({0, 0, 0, 0, 1, 0}),
                "PageDown should skip the disabled option");
    press(page, litebrowser::key_event::kind::page_up);
    ok &= check(selected_flags(single) == std::vector<int>({0, 1, 0, 0, 0, 0}), "PageUp should move back by a page");
    press(page, litebrowser::key_event::kind::down, false, true);
    ok &= check(selected_flags(single) == std::vector<int>({0, 0, 1, 0, 0, 0}),
                "Ctrl+Down should still move a single-selection listbox");
    press(page, litebrowser::key_event::kind::down, true, false);
    ok &= check(selected_flags(single) == std::vector<int>({0, 0, 0, 0, 1, 0}),
                "Shift+Down should move a single-selection listbox");

    const auto multi         = focus("#m");
    const auto multi_widget  = dynamic_cast<litehtml::el_select*>(multi.get());
    ok                      &= check(multi != nullptr && multi_widget != nullptr, "multiple listbox should exist");

    ok &=
        check(press(page, litebrowser::key_event::kind::down).handled, "Down should be consumed by a multiple listbox");
    ok &= check(selected_flags(multi) == std::vector<int>({1, 0, 0, 0, 0, 0}),
                "Down should select only the first option");
    press(page, litebrowser::key_event::kind::down);
    ok &=
        check(selected_flags(multi) == std::vector<int>({0, 1, 0, 0, 0, 0}), "Down should select only the next option");
    press(page, litebrowser::key_event::kind::down, true, false);
    ok &=
        check(selected_flags(multi) == std::vector<int>({0, 1, 1, 0, 0, 0}), "Shift+Down should extend the selection");
    press(page, litebrowser::key_event::kind::down, false, true);
    ok &= check(selected_flags(multi) == std::vector<int>({0, 1, 1, 0, 0, 0}),
                "Ctrl+Down should not change the selection");
    ok &= check(multi_widget->active_option() == 4, "Ctrl+Down should move the active option");

    press(page, litebrowser::key_event::kind::space);
    ok &= check(selected_flags(multi) == std::vector<int>({0, 1, 1, 0, 1, 0}),
                "Space should toggle the active option on");
    press(page, litebrowser::key_event::kind::home, false, true);
    ok &= check(selected_flags(multi) == std::vector<int>({0, 1, 1, 0, 1, 0}),
                "Ctrl+Home should not change the selection");
    press(page, litebrowser::key_event::kind::space);
    ok &= check(selected_flags(multi) == std::vector<int>({1, 1, 1, 0, 1, 0}),
                "Space should add the active option to the selection");
    press(page, litebrowser::key_event::kind::space);
    ok &= check(selected_flags(multi) == std::vector<int>({0, 1, 1, 0, 1, 0}),
                "Space should toggle an active selected option off");

    ok &= check(type_text(page, "t").handled, "type-ahead should be consumed");
    ok &= check(selected_flags(multi) == std::vector<int>({0, 1, 0, 0, 0, 0}),
                "type-ahead should select a matching option");
    type_text(page, "h");
    ok &= check(selected_flags(multi) == std::vector<int>({0, 0, 1, 0, 0, 0}), "type-ahead should refine the prefix");
    std::this_thread::sleep_for(std::chrono::milliseconds(1100));
    type_text(page, "f");
    ok &= check(selected_flags(multi) == std::vector<int>({0, 0, 0, 0, 1, 0}),
                "type-ahead should skip disabled matches and reset after a pause");

    press(page, litebrowser::key_event::kind::home);
    press(page, litebrowser::key_event::kind::end, true, false);
    ok &= check(selected_flags(multi) == std::vector<int>({1, 1, 1, 0, 1, 1}),
                "Shift+End should select the range and skip disabled options");

    const auto grouped  = focus("#g");
    ok                 &= check(grouped != nullptr, "grouped listbox should exist");
    press(page, litebrowser::key_event::kind::down);
    ok &= check(selected_flags(grouped) == std::vector<int>({1, 0, 0, 0}), "Down should select the first row");
    press(page, litebrowser::key_event::kind::page_down);
    ok &= check(selected_flags(grouped) == std::vector<int>({0, 1, 0, 0}),
                "PageDown should count the optgroup label row");
    press(page, litebrowser::key_event::kind::page_down);
    ok &= check(selected_flags(grouped) == std::vector<int>({0, 0, 0, 1}),
                "PageDown should skip the second optgroup label row");
    press(page, litebrowser::key_event::kind::page_up);
    ok &=
        check(selected_flags(grouped) == std::vector<int>({0, 0, 1, 0}), "PageUp should count the optgroup label row");
    press(page, litebrowser::key_event::kind::home);
    ok &= check(selected_flags(grouped) == std::vector<int>({1, 0, 0, 0}), "Home should select the first option");
    press(page, litebrowser::key_event::kind::end);
    ok &= check(selected_flags(grouped) == std::vector<int>({0, 0, 0, 1}), "End should select the last option");

    const auto dropdown  = focus("#d");
    ok                  &= check(dropdown != nullptr, "dropdown should exist");
    host->popup_count    = 0;
    ok &= check(press(page, litebrowser::key_event::kind::down).handled, "Down should open a dropdown popup");
    ok &= check(host->popup_count == 1, "Down should request the dropdown popup");
    press(page, litebrowser::key_event::kind::space);
    ok &= check(host->popup_count == 2, "Space should request the dropdown popup");
    ok &= check(!press(page, litebrowser::key_event::kind::page_down).handled,
                "PageDown should not be consumed by a dropdown");
    ok &= check(host->popup_count == 2, "PageDown should not open a dropdown popup");

    // Keyboard navigation keys scroll the focused scrollable overflow container before the document.
    const auto scroll_top = [&]() {
        litehtml::pixel_t top = -1_px;
        page->run_with_document([&](const std::shared_ptr<litehtml::document>& doc) {
            if(const auto scroller = doc->root()->select_one("#scroller"))
            {
                if(const auto ri = scroller->get_render_item())
                {
                    top = ri->get_scroll_top();
                }
            }
        });
        return top;
    };

    const auto scroll_link  = focus("#scroll_link");
    ok                     &= check(scroll_link != nullptr, "the scrollable link should exist");
    // Focus reveals the inline link with minimal scrolling: its bottom aligns with the scrollport
    // bottom instead of the old top alignment that moved the link row to the scrollport top (80px).
    const litehtml::pixel_t link_focus_top = scroll_top();
    ok &= check(link_focus_top > 0_px && link_focus_top < 80_px,
                "focusing the scroll link should scroll the minimum needed to reveal it");
    ok &= check(press(page, litebrowser::key_event::kind::down).handled && scroll_top() == link_focus_top + 40_px,
                "Down should be consumed by the focused element's scroller");
    ok &= check(press(page, litebrowser::key_event::kind::down).handled && scroll_top() == link_focus_top + 80_px,
                "Down should keep scrolling the focused element's scroller");
    ok &= check(press(page, litebrowser::key_event::kind::down).handled && scroll_top() == 160_px,
                "Down should clamp at the end of the scroll range");
    ok &= check(!press(page, litebrowser::key_event::kind::down).handled && scroll_top() == 160_px,
                "Down at the end of the scroll range should leave the key for document scrolling");
    ok &= check(press(page, litebrowser::key_event::kind::page_up).handled && scroll_top() == 120_px,
                "PageUp should scroll the focused element's scroller by a page");

    focus("#link_fragment");
    ok &= check(!press(page, litebrowser::key_event::kind::down).handled,
                "focusing an element outside the scroller should clear the keyboard scroll target");

    focus("#scroll_input");
    ok &= check(scroll_top() == 120_px, "focusing the text input should reveal it in the scroller");
    ok &= check(press(page, litebrowser::key_event::kind::down).handled && scroll_top() == 120_px,
                "Down in a focused text input should stay consumed by the caret");
    ok &= check(press(page, litebrowser::key_event::kind::page_down).handled && scroll_top() == 160_px,
                "PageDown in a focused text input should scroll its scroller");
    ok &= check(!press(page, litebrowser::key_event::kind::page_down).handled && scroll_top() == 160_px,
                "PageDown at the end of the scroll range should leave the key for document scrolling");

    page->stop_loading();
    page.reset();
    std::filesystem::remove(html_path);
    curl_global_cleanup();

    if(!ok)
    {
        return 1;
    }
    std::cout << "All webpage keyboard tests passed\n";
    return 0;
}
