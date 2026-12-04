#include "http_requests_pool.h"
#include "http_engine.h"

litebrowser::http_requests_pool::http_requests_pool(int pool_size, const std::function<void()>& cb_update_state) :
    m_engine(http_engine::instance()),
    m_cb_update_state(cb_update_state)
{
    for(int i = 0; i < pool_size; i++)
    {
        m_workers.emplace_back(&http_requests_pool::worker_loop, this);
    }
}

litebrowser::http_requests_pool::~http_requests_pool()
{
    stop();
}

void litebrowser::http_requests_pool::enqueue(const std::string& url, const http_request::data_callback& cb_on_data,
                                              const http_request::finish_callback& cb_on_finish,
                                              http_request::finish_thread          finish_on)
{
    auto request = std::make_shared<http_request>(url, cb_on_data, cb_on_finish);
    request->set_finish_thread(finish_on);
    enqueue(request);
}

void litebrowser::http_requests_pool::enqueue(const std::string&                                      url,
                                              const std::vector<std::pair<std::string, std::string>>& form_data,
                                              const http_request::data_callback&                      cb_on_data,
                                              const http_request::finish_callback&                    cb_on_finish)
{
    auto request = std::make_shared<http_request>(url, cb_on_data, cb_on_finish);
    request->set_post(true);
    for(const auto& field : form_data)
    {
        request->add_form_data(field.first, field.second);
    }
    enqueue(request);
}

void litebrowser::http_requests_pool::enqueue(const std::shared_ptr<http_request>& request)
{
    request->set_on_done([this](const std::shared_ptr<http_request>& done) { on_transfer_done(done); });
    bool started;
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        if(!m_stopped)
        {
            started = ++m_outstanding == 1;
            ++m_unfinished;
            m_transfers.insert(request);
            // Submitted under the lock so that stop() cannot miss the transfer.
            m_engine->add(request);
        } else
        {
            lock.unlock();
            // A stopped pool completes new requests immediately so that callers waiting for them do not block.
            request->set_on_done(nullptr);
            request->cancel();
            request->transfer_done(CURLE_ABORTED_BY_CALLBACK);
            request->finish();
            return;
        }
    }
    if(started && m_cb_update_state)
    {
        m_cb_update_state();
    }
}

void litebrowser::http_requests_pool::on_transfer_done(const std::shared_ptr<http_request>& request)
{
    if(request->get_finish_thread() == http_request::finish_thread::network)
    {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_transfers.erase(request);
        }
        request->finish();
        request_finished();
    } else
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_transfers.erase(request);
        m_finished.push_back(request);
        m_condition.notify_all();
    }
}

void litebrowser::http_requests_pool::request_finished()
{
    bool idle;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        idle = --m_outstanding == 0 && !m_stopped;
    }
    if(idle && m_cb_update_state)
    {
        m_cb_update_state();
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    --m_unfinished;
    m_condition.notify_all();
}

void litebrowser::http_requests_pool::worker_loop()
{
    while(true)
    {
        std::shared_ptr<http_request> request;
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            m_condition.wait(lock, [this] { return !m_finished.empty() || (m_stopped && m_unfinished == 0); });
            if(m_finished.empty())
            {
                return;
            }
            request = std::move(m_finished.front());
            m_finished.pop_front();
        }
        request->finish();
        request_finished();
    }
}

void litebrowser::http_requests_pool::stop()
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if(m_stopped)
        {
            return;
        }
        m_stopped = true;
        for(const auto& request : m_transfers)
        {
            m_engine->cancel(request);
        }
        m_condition.notify_all();
    }
    // Workers finish the remaining callbacks, including those of the canceled transfers, then exit.
    for(auto& worker : m_workers)
    {
        worker.join();
    }
    m_workers.clear();
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        m_condition.wait(lock, [this] { return m_unfinished == 0; });
    }
    if(m_cb_update_state)
    {
        m_cb_update_state();
    }
}

bool litebrowser::http_requests_pool::is_downloading()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return !m_stopped && m_outstanding > 0;
}
