#include "http.h"

#include "format.h"

#include <curl/curl.h>

#include <mutex>
#include <utility>

namespace {

void ensureCurlInitialized()
{
    static std::once_flag flag;
    std::call_once(flag, [] {
        curl_global_init(CURL_GLOBAL_DEFAULT);
    });
}

size_t writeBody(char* data, size_t size, size_t count, void* userdata)
{
    const size_t bytes = size * count;
    auto* body = static_cast<std::string*>(userdata);
    body->append(data, bytes);
    return bytes;
}

size_t collectHeader(char* data, size_t size, size_t count, void* userdata)
{
    const size_t bytes = size * count;
    auto* headers = static_cast<std::vector<HttpHeader>*>(userdata);
    std::string line(data, bytes);
    line = trim(std::move(line));
    if (line.empty())
        return bytes;

    if (line.rfind("HTTP/", 0) == 0) {
        // 重定向会产生多段响应头；只保留最后一段。
        headers->clear();
        return bytes;
    }

    const size_t colon = line.find(':');
    if (colon == std::string::npos)
        return bytes;
    HttpHeader header;
    header.name = trim(line.substr(0, colon));
    header.value = trim(line.substr(colon + 1));
    if (!header.name.empty())
        headers->push_back(std::move(header));
    return bytes;
}

int progressCancel(void* userdata, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
{
    const auto* cancel = static_cast<const std::atomic<bool>*>(userdata);
    return (cancel && cancel->load(std::memory_order_relaxed)) ? 1 : 0;
}

} // namespace

HttpResponse httpGet(const std::string& url,
                     const std::vector<std::string>& request_headers,
                     long timeout_seconds,
                     long connect_timeout_seconds,
                     const std::atomic<bool>* cancel)
{
    ensureCurlInitialized();

    HttpResponse response;
    CURL* curl = curl_easy_init();
    if (!curl) {
        response.error = "无法初始化网络组件";
        return response;
    }

    curl_slist* header_list = nullptr;
    for (const auto& header : request_headers) {
        if (header.find('\r') == std::string::npos && header.find('\n') == std::string::npos)
            header_list = curl_slist_append(header_list, header.c_str());
    }

    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 4L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, timeout_seconds);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, connect_timeout_seconds);
    curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeBody);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &response.body);
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, collectHeader);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &response.headers);
    if (cancel) {
        curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, progressCancel);
        curl_easy_setopt(curl, CURLOPT_XFERINFODATA, const_cast<std::atomic<bool>*>(cancel));
    }
    if (header_list)
        curl_easy_setopt(curl, CURLOPT_HTTPHEADER, header_list);

    const CURLcode result = curl_easy_perform(curl);
    if (result != CURLE_OK) {
        response.error = curl_easy_strerror(result);
    } else {
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &response.status);
    }

    if (header_list)
        curl_slist_free_all(header_list);
    curl_easy_cleanup(curl);
    return response;
}
