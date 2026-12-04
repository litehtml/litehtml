#include "http_engine.h"
#include <stdexcept>

std::shared_ptr<litebrowser::http_engine> litebrowser::http_engine::instance()
{
    static std::mutex                 instance_mutex;
    static std::weak_ptr<http_engine> instance;

    std::lock_guard<std::mutex> lock(instance_mutex);
    auto                        engine = instance.lock();
    if(!engine)
    {
        engine   = std::make_shared<http_engine>();
        instance = engine;
    }
    return engine;
}

litebrowser::http_engine::http_engine()
{
    m_multi = curl_multi_init();
    if(!m_multi)
    {
        throw std::runtime_error("curl_multi_init failed");
    }
    curl_multi_setopt(m_multi, CURLMOPT_PIPELINING, (long) CURLPIPE_MULTIPLEX);
    curl_multi_setopt(m_multi, CURLMOPT_MAX_HOST_CONNECTIONS, max_host_connections);
    curl_multi_setopt(m_multi, CURLMOPT_MAX_TOTAL_CONNECTIONS, max_total_connections);
    m_thread = std::thread(&http_engine::thread_loop, this);
}

litebrowser::http_engine::~http_engine()
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_exit = true;
    }
    curl_multi_wakeup(m_multi);
    m_thread.join();
    curl_multi_cleanup(m_multi);
}

void litebrowser::http_engine::add(const std::shared_ptr<http_request>& request)
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_to_add.push_back(request);
    }
    curl_multi_wakeup(m_multi);
}

void litebrowser::http_engine::cancel(const std::shared_ptr<http_request>& request)
{
    request->cancel();
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_to_cancel.push_back(request);
    }
    curl_multi_wakeup(m_multi);
}

void litebrowser::http_engine::thread_loop()
{
    std::vector<std::shared_ptr<http_request>> to_add;
    std::vector<std::shared_ptr<http_request>> to_cancel;
    while(true)
    {
        bool exit;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            exit = m_exit;
            to_add.swap(m_to_add);
            to_cancel.swap(m_to_cancel);
        }

        // Requests are added before cancellations are processed, so a cancel always finds its transfer.
        for(const auto& request : to_add)
        {
            start_transfer(request);
        }
        to_add.clear();
        for(const auto& request : to_cancel)
        {
            if(CURL* handle = request->handle(); handle && m_active.count(handle))
            {
                end_transfer(handle, CURLE_ABORTED_BY_CALLBACK);
            }
        }
        to_cancel.clear();

        if(exit)
        {
            while(!m_active.empty())
            {
                end_transfer(m_active.begin()->first, CURLE_ABORTED_BY_CALLBACK);
            }
            return;
        }

        int running = 0;
        curl_multi_perform(m_multi, &running);

        int      queued = 0;
        CURLMsg* msg;
        while((msg = curl_multi_info_read(m_multi, &queued)) != nullptr)
        {
            if(msg->msg == CURLMSG_DONE)
            {
                end_transfer(msg->easy_handle, msg->data.result);
            }
        }

        curl_multi_poll(m_multi, nullptr, 0, 1000, nullptr);
    }
}

void litebrowser::http_engine::start_transfer(const std::shared_ptr<http_request>& request)
{
    if(request->is_canceled())
    {
        request->transfer_done(CURLE_ABORTED_BY_CALLBACK);
        return;
    }
    CURL* handle = curl_easy_init();
    if(!handle)
    {
        request->transfer_done(CURLE_FAILED_INIT);
        return;
    }
    request->configure(handle);
    if(curl_multi_add_handle(m_multi, handle) != CURLM_OK)
    {
        request->transfer_done(CURLE_FAILED_INIT);
        curl_easy_cleanup(handle);
        return;
    }
    m_active.emplace(handle, request);
}

void litebrowser::http_engine::end_transfer(CURL* handle, CURLcode result)
{
    auto it = m_active.find(handle);
    if(it == m_active.end())
    {
        return;
    }
    auto request = std::move(it->second);
    m_active.erase(it);
    curl_multi_remove_handle(m_multi, handle);
    request->transfer_done(result);
    curl_easy_cleanup(handle);
}
