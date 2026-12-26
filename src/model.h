#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct VideoItem {
    std::string bvid;
    std::string title;
    std::string cover_url;
    std::string author;
    uint64_t author_mid = 0;
    std::string author_face;
    uint64_t views = 0;
    uint64_t danmaku = 0;
    int duration_seconds = 0;
    int64_t pubdate = 0;
    std::string reason;
};

struct UserProfile {
    uint64_t mid = 0;
    std::string uname;
    std::string face_url;
    int level = 0;

    bool valid() const { return mid != 0 && !uname.empty(); }
};

inline std::string watchUrl(const VideoItem& video)
{
    return "https://www.bilibili.com/video/" + video.bvid;
}

inline std::string authorSpaceUrl(const VideoItem& video)
{
    if (video.author_mid == 0)
        return {};
    return "https://space.bilibili.com/" + std::to_string(video.author_mid);
}
