#pragma once

#include <atomic>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

struct ImageResult {
    std::string key;
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgba;
    bool ok = false;
};

// 小型后台图片池：下载 + 系统解码都在工作线程完成，UI 线程只做 Metal 上传。
class ImageLoader {
public:
    explicit ImageLoader(int worker_count = 4);
    ~ImageLoader();

    ImageLoader(const ImageLoader&) = delete;
    ImageLoader& operator=(const ImageLoader&) = delete;

    void request(const std::string& key, const std::string& url, int max_pixel_size);
    bool tryPop(ImageResult& out);

private:
    struct Job {
        std::string key;
        std::string url;
        int max_pixel_size = 480;
    };

    void workerLoop();

    std::vector<std::thread> workers_;
    std::mutex mutex_;
    std::condition_variable condition_;
    std::deque<Job> queue_;
    bool stopping_ = false;
    std::atomic<bool> cancel_{false};

    std::mutex result_mutex_;
    std::deque<ImageResult> results_;
};
