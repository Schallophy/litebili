#pragma once

#include <atomic>
#include <string>
#include <vector>

struct HttpHeader {
    std::string name;
    std::string value;
};

struct HttpResponse {
    long status = 0;
    std::string body;
    std::vector<HttpHeader> headers;
    std::string error;

    bool ok() const { return error.empty() && status >= 200 && status < 300; }
};

// 同步 GET。libcurl 全局初始化是线程安全的，可在多个工作线程里并发调用。
HttpResponse httpGet(const std::string& url,
                     const std::vector<std::string>& request_headers = {},
                     long timeout_seconds = 12,
                     long connect_timeout_seconds = 5,
                     const std::atomic<bool>* cancel = nullptr);
