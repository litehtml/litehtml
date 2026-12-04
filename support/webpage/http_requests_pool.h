#ifndef LITEBROWSER_HTTP_REQUESTS_POOL_H
#define LITEBROWSER_HTTP_REQUESTS_POOL_H

#include <memory>
#include <mutex>
#include <deque>
#include <condition_variable>
#include <thread>
#include <unordered_set>
#include "http_request.h"

namespace litebrowser
{
    class http_engine;

    // Submits requests to the shared http_engine and runs their finish callbacks on pool_size worker threads.
    // Data callbacks run on the engine's network thread.
    class http_requests_pool
    {
        std::shared_ptr<http_engine>                      m_engine;
        std::mutex                                        m_mutex;
        std::condition_variable                           m_condition;
        bool                                              m_stopped     = false;
        size_t                                            m_outstanding = 0; // reported by is_downloading()
        size_t                                            m_unfinished  = 0; // requests whose callbacks may still run
        std::unordered_set<std::shared_ptr<http_request>> m_transfers;       // submitted to the engine
        std::deque<std::shared_ptr<http_request>>         m_finished;        // waiting for a worker
        std::vector<std::thread>                          m_workers;
        std::function<void()>                             m_cb_update_state;

      public:
        explicit http_requests_pool(int pool_size, const std::function<void()>& cb_update_state);
        ~http_requests_pool();

        http_requests_pool(const http_requests_pool&)            = delete;
        http_requests_pool& operator=(const http_requests_pool&) = delete;

        void enqueue(const std::string& url, const http_request::data_callback& cb_on_data,
                     const http_request::finish_callback& cb_on_finish,
                     http_request::finish_thread          finish_on = http_request::finish_thread::worker);
        void enqueue(const std::string& url, const std::vector<std::pair<std::string, std::string>>& form_data,
                     const http_request::data_callback& cb_on_data, const http_request::finish_callback& cb_on_finish);
        void enqueue(const std::shared_ptr<http_request>& request);
        void stop();
        bool is_downloading();

      private:
        void worker_loop();
        void on_transfer_done(const std::shared_ptr<http_request>& request);
        void request_finished();
    };
} // namespace litebrowser

#endif // LITEBROWSER_HTTP_REQUESTS_POOL_H
