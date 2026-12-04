#ifndef LITEBROWSER_HTTP_ENGINE_H
#define LITEBROWSER_HTTP_ENGINE_H

#include <curl/curl.h>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>
#include "http_request.h"

namespace litebrowser
{
    // Process-wide transfer engine: one network thread driving a curl_multi handle. Connections, DNS results and
    // TLS sessions are reused by all requests, and HTTP/2 connections are multiplexed. The engine lives as long as
    // a reference returned by instance() exists.
    class http_engine
    {
        CURLM*                                           m_multi = nullptr;
        std::mutex                                       m_mutex;
        bool                                             m_exit = false;
        std::vector<std::shared_ptr<http_request>>       m_to_add;
        std::vector<std::shared_ptr<http_request>>       m_to_cancel;
        std::unordered_map<CURL*, std::shared_ptr<http_request>> m_active; // network thread only
        std::thread                                      m_thread;

      public:
        static constexpr long max_host_connections  = 6;
        static constexpr long max_total_connections = 32;

        static std::shared_ptr<http_engine> instance();

        http_engine();
        ~http_engine();

        http_engine(const http_engine&)            = delete;
        http_engine& operator=(const http_engine&) = delete;

        // Starts the transfer. The request's done callback is called on the network thread when it ends.
        void add(const std::shared_ptr<http_request>& request);
        // Aborts the transfer; it ends with CURLE_ABORTED_BY_CALLBACK unless it has already finished.
        void cancel(const std::shared_ptr<http_request>& request);

      private:
        void thread_loop();
        void start_transfer(const std::shared_ptr<http_request>& request);
        void end_transfer(CURL* handle, CURLcode result);
    };
} // namespace litebrowser

#endif // LITEBROWSER_HTTP_ENGINE_H
