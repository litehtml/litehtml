#include <cstdint>
#include <cstdio>
#include <set>
#include <sstream>
#include "http_request.h"

litebrowser::http_request::http_request(std::string url, data_callback cb_on_data, finish_callback cb_on_finish) :
    m_on_data(std::move(cb_on_data)),
    m_on_finish(std::move(cb_on_finish)),
    m_url(std::move(url))
{
    if(!m_url.empty() && m_url[0] == '/')
    {
        std::set<char>    chars_to_escape = {' ', ':'};
        std::stringstream new_url;
        new_url << "file://";
        for(auto ch : m_url)
        {
            if(chars_to_escape.find(ch) != chars_to_escape.end())
            {
                new_url << '%' << std::hex << static_cast<uint32_t>(ch);
            } else
            {
                new_url << ch;
            }
        }
        m_url = new_url.str();
    }
}

litebrowser::http_request::~http_request()
{
    release_handle_data();
}

bool litebrowser::http_request::open()
{
    CURL* curl = curl_easy_init();
    if(!curl)
    {
        transfer_done(CURLE_FAILED_INIT);
        finish();
        return false;
    }
    configure(curl);
    CURLcode res = curl_easy_perform(curl);
    transfer_done(res);
    curl_easy_cleanup(curl);
    finish();
    return true;
}

void litebrowser::http_request::configure(CURL* curl)
{
    m_handle      = curl;
    m_downloaded  = 0;
    m_total       = 0;
    m_http_status = 0;
    m_result      = CURLE_OK;
    m_error[0]    = 0;

    curl_easy_setopt(curl, CURLOPT_URL, m_url.c_str());
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, (long) 1);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, (long) 10);

    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, http_request::write_function);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, this);

    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, (long) 0);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, http_request::progress_function);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, this);

    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, (long) 512);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, (long) 30);

    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, (long) 1);
    curl_easy_setopt(curl, CURLOPT_TCP_KEEPALIVE, (long) 1);
    // An empty string enables every content encoding supported by this libcurl build.
    curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(curl, CURLOPT_HTTP_VERSION, (long) CURL_HTTP_VERSION_2TLS);
    // Prefer waiting for an existing connection that can be multiplexed over opening a new one.
    curl_easy_setopt(curl, CURLOPT_PIPEWAIT, (long) 1);

    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, (long) 0);

    curl_easy_setopt(curl, CURLOPT_ERRORBUFFER, m_error);
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, (long) 1);
    if(!m_user_agent.empty())
    {
        curl_easy_setopt(curl, CURLOPT_USERAGENT, m_user_agent.c_str());
    } else
    {
        curl_easy_setopt(curl, CURLOPT_USERAGENT,
                         "Mozilla/5.0 (X11; Linux x86_64; rv:122.0) Gecko/20100101 Firefox/122.0");
    }

    if(!m_headers.empty())
    {
        for(auto& item : m_headers)
        {
            m_headers_list = curl_slist_append(m_headers_list, item.c_str());
        }
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, m_headers_list);
    }

    if(m_is_post)
    {
        curl_easy_setopt(curl, CURLOPT_POST, 1L);
    }

    if(!m_form_data.empty())
    {
        m_post_body.clear();
        for(const auto& field : m_form_data)
        {
            if(!m_post_body.empty())
            {
                m_post_body += '&';
            }
            m_post_body += field.first;
            m_post_body += '=';
            m_post_body += field.second;
        }
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, (long) m_post_body.size());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, m_post_body.c_str());
    }
}

void litebrowser::http_request::transfer_done(CURLcode result)
{
    m_result = result;
    if(m_handle)
    {
        curl_easy_getinfo(m_handle, CURLINFO_RESPONSE_CODE, &m_http_status);
    }
    if(m_canceled && m_result == CURLE_OK)
    {
        m_result = CURLE_ABORTED_BY_CALLBACK;
    }
    if(m_result != CURLE_OK && m_error[0] == 0)
    {
        snprintf(m_error, sizeof(m_error), "%s", curl_easy_strerror(m_result));
    }
    m_handle = nullptr;
    release_handle_data();
    if(m_on_done)
    {
        m_on_done(shared_from_this());
    }
}

void litebrowser::http_request::finish()
{
    if(m_on_finish)
    {
        m_on_finish(static_cast<u_int32_t>(m_http_status), static_cast<u_int32_t>(m_result), m_error, m_url);
    }
    // Release the callbacks: they may hold resources owned by the caller.
    m_on_finish = nullptr;
    m_on_data   = nullptr;
    m_on_done   = nullptr;
}

void litebrowser::http_request::release_handle_data()
{
    if(m_headers_list)
    {
        curl_slist_free_all(m_headers_list);
        m_headers_list = nullptr;
    }
    m_post_body.clear();
    m_form_data.clear();
    m_headers.clear();
}

size_t litebrowser::http_request::write_function(void* ptr, size_t size, size_t nmemb, void* stream)
{
    auto pThis = static_cast<http_request*>(stream);
    if(pThis->m_canceled)
    {
        return 0;
    }

    pThis->m_downloaded += size * nmemb;
    if(!pThis->m_total)
    {
        curl_off_t sz = 0;
        curl_easy_getinfo(pThis->m_handle, CURLINFO_CONTENT_LENGTH_DOWNLOAD_T, &sz);
        if(sz > 0)
        {
            pThis->m_total = static_cast<size_t>(sz);
        }
    }
    if(pThis->m_on_data)
    {
        pThis->m_on_data(ptr, size * nmemb, pThis->m_downloaded, pThis->m_total);
    }

    return size * nmemb;
}

int litebrowser::http_request::progress_function(void* clientp, curl_off_t /*dltotal*/, curl_off_t /*dlnow*/,
                                                 curl_off_t /*ultotal*/, curl_off_t /*ulnow*/)
{
    auto pThis = static_cast<http_request*>(clientp);
    return pThis->m_canceled ? 1 : 0;
}
