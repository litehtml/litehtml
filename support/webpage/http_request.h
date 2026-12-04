#ifndef LITEBROWSER_HTTP_REQUEST_H
#define LITEBROWSER_HTTP_REQUEST_H

#include <curl/curl.h>
#include <atomic>
#include <functional>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>
#include <memory>

namespace litebrowser
{
    class http_request : public std::enable_shared_from_this<http_request>
    {
      public:
        using data_callback   = std::function<void(void* data, size_t len, size_t downloaded, size_t total)>;
        using finish_callback = std::function<void(u_int32_t http_status, u_int32_t err_code,
                                                   const std::string& err_text, const std::string& url)>;
        using done_callback   = std::function<void(const std::shared_ptr<http_request>& request)>;

        // Thread on which a pooled request reports completion.
        enum class finish_thread
        {
            worker,  // a callback worker of the owning pool (default)
            network, // the network thread; the callback must be short and must not wait for other requests
        };

      private:
        data_callback                                    m_on_data;
        finish_callback                                  m_on_finish;
        done_callback                                    m_on_done;
        std::atomic<bool>                                m_canceled{false};
        bool                                             m_is_post = false;
        finish_thread                                    m_finish_thread = finish_thread::worker;
        size_t                                           m_downloaded    = 0;
        size_t                                           m_total         = 0;
        CURL*                                            m_handle        = nullptr;
        curl_slist*                                      m_headers_list  = nullptr;
        std::vector<std::string>                         m_headers;
        std::vector<std::pair<std::string, std::string>> m_form_data;
        std::string                                      m_post_body;
        std::string                                      m_user_agent;
        std::string                                      m_url;
        char                                             m_error[CURL_ERROR_SIZE] = {};
        long                                             m_http_status            = 0;
        CURLcode                                         m_result                 = CURLE_OK;

      public:
        http_request(std::string url, data_callback cb_on_data, finish_callback cb_on_finish);
        ~http_request();

        http_request(const http_request&)            = delete;
        http_request& operator=(const http_request&) = delete;

        // Performs the transfer synchronously on the calling thread and then calls the finish callback.
        bool open();
        void cancel()
        {
            m_canceled = true;
        }
        [[nodiscard]]
        bool is_canceled() const
        {
            return m_canceled;
        }
        void add_header(const std::string& header)
        {
            m_headers.push_back(header);
        }
        void clear_headers()
        {
            m_headers.clear();
        }
        void add_form_data(const std::string& field, const std::string& value)
        {
            m_form_data.emplace_back(field, value);
        }
        void clear_form_data()
        {
            m_form_data.clear();
        }
        void set_post(bool is_post)
        {
            m_is_post = is_post;
        }
        void set_user_agent(const std::string& user_agent)
        {
            m_user_agent = user_agent;
        }
        void set_finish_thread(finish_thread thread)
        {
            m_finish_thread = thread;
        }
        [[nodiscard]]
        finish_thread get_finish_thread() const
        {
            return m_finish_thread;
        }
        // Called once the transfer has ended (by the engine, on the network thread).
        void set_on_done(done_callback cb_on_done)
        {
            m_on_done = std::move(cb_on_done);
        }
        const std::string& get_url()
        {
            return m_url;
        }

        // Engine interface. configure() attaches the request to an easy handle; transfer_done() records the
        // result, detaches the handle (the caller cleans it up) and invokes the done callback.
        void configure(CURL* handle);
        [[nodiscard]]
        CURL* handle() const
        {
            return m_handle;
        }
        void transfer_done(CURLcode result);
        // Invokes the finish callback with the recorded result.
        void finish();

      private:
        void          release_handle_data();
        static size_t write_function(void* ptr, size_t size, size_t nmemb, void* stream);
        static int    progress_function(void* clientp, curl_off_t dltotal, curl_off_t dlnow, curl_off_t ultotal,
                                        curl_off_t ulnow);
    };
} // namespace litebrowser

#endif // LITEBROWSER_HTTP_REQUEST_H
