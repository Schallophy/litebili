#include "image_loader.h"

#include "http.h"
#include "image_decode.h"

#include <atomic>
#include <condition_variable>
#include <utility>

namespace {

constexpr size_t kMaxResultBacklog = 64;

} // namespace

ImageLoader::ImageLoader(int worker_count)
{
    worker_count = worker_count < 1 ? 1 : worker_count;
    workers_.reserve(static_cast<size_t>(worker_count));
    for (int i = 0; i < worker_count; ++i)
        workers_.emplace_back(&ImageLoader::workerLoop, this);
}

ImageLoader::~ImageLoader()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
        cancel_.store(true, std::memory_order_relaxed);
    }
    condition_.notify_all();
    for (auto& worker : workers_) {
        if (worker.joinable())
            worker.join();
    }
}

void ImageLoader::request(const std::string& key, const std::string& url, int max_pixel_size)
{
    if (key.empty() || url.empty())
        return;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stopping_)
            return;
        queue_.push_back(Job{key, url, max_pixel_size});
    }
    condition_.notify_one();
}

bool ImageLoader::tryPop(ImageResult& out)
{
    std::lock_guard<std::mutex> lock(result_mutex_);
    if (results_.empty())
        return false;
    out = std::move(results_.front());
    results_.pop_front();
    return true;
}

void ImageLoader::workerLoop()
{
    for (;;) {
        Job job;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            condition_.wait(lock, [this] { return stopping_ || !queue_.empty(); });
            if (stopping_)
                return;
            job = std::move(queue_.front());
            queue_.pop_front();
        }

        ImageResult result;
        result.key = job.key;
        const std::vector<std::string> headers = {
            "User-Agent: Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7) AppleWebKit/537.36 "
            "(KHTML, like Gecko) Chrome/131.0.0.0 Safari/537.36",
            "Referer: https://www.bilibili.com/",
            "Accept: image/avif,image/webp,image/apng,image/*,*/*;q=0.8",
        };
        const HttpResponse response = httpGet(job.url, headers, 10, 4, &cancel_);
        if (!response.error.empty() || response.status < 200 || response.status >= 300) {
            result.ok = false;
        } else {
            const std::vector<uint8_t> bytes(response.body.begin(), response.body.end());
            DecodedImage decoded;
            if (decodeImageRgba(bytes, job.max_pixel_size, decoded)) {
                result.ok = true;
                result.width = decoded.width;
                result.height = decoded.height;
                result.rgba = std::move(decoded.rgba);
            }
        }

        {
            std::lock_guard<std::mutex> lock(result_mutex_);
            if (results_.size() < kMaxResultBacklog)
                results_.push_back(std::move(result));
        }
    }
}
