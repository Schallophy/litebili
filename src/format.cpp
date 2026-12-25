#include "format.h"

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace {

std::string formatScaled(uint64_t count, uint64_t unit, const char* suffix)
{
    const double value = static_cast<double>(count) / static_cast<double>(unit);
    char buffer[48];
    std::snprintf(buffer, sizeof(buffer), "%.1f", value);
    std::string text(buffer);
    if (text.size() >= 2 && text.compare(text.size() - 2, 2, ".0") == 0)
        text.erase(text.size() - 2);
    return text + suffix;
}

} // namespace

std::string formatCount(uint64_t count)
{
    if (count < 10000)
        return std::to_string(count);
    if (count < 100000000)
        return formatScaled(count, 10000, "万");
    return formatScaled(count, 100000000, "亿");
}

std::string formatDuration(int seconds)
{
    if (seconds < 0)
        seconds = 0;
    const int hours = seconds / 3600;
    const int minutes = (seconds % 3600) / 60;
    const int secs = seconds % 60;
    char buffer[32];
    if (hours > 0)
        std::snprintf(buffer, sizeof(buffer), "%d:%02d:%02d", hours, minutes, secs);
    else
        std::snprintf(buffer, sizeof(buffer), "%02d:%02d", minutes, secs);
    return buffer;
}

std::string formatDateLabel(std::time_t now)
{
    std::tm local{};
    localtime_r(&now, &local);
    static constexpr const char* kWeekdays[] = {
        "周日", "周一", "周二", "周三", "周四", "周五", "周六",
    };
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%d月%d日 %s", local.tm_mon + 1, local.tm_mday,
                  kWeekdays[local.tm_wday % 7]);
    return buffer;
}

std::string trim(std::string value)
{
    const auto isSpace = [](unsigned char ch) {
        return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' || ch == '\f' || ch == '\v';
    };
    size_t begin = 0;
    while (begin < value.size() && isSpace(static_cast<unsigned char>(value[begin])))
        ++begin;
    size_t end = value.size();
    while (end > begin && isSpace(static_cast<unsigned char>(value[end - 1])))
        --end;
    return value.substr(begin, end - begin);
}

std::string lowerAscii(std::string value)
{
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return value;
}

std::string decodeHtmlEntities(std::string value)
{
    struct Entity {
        const char* from;
        const char* to;
    };
    static constexpr Entity kEntities[] = {
        {"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""},
        {"&#39;", "'"}, {"&apos;", "'"},
    };
    for (const auto& entity : kEntities) {
        const std::string from(entity.from);
        const std::string to(entity.to);
        size_t pos = 0;
        while ((pos = value.find(from, pos)) != std::string::npos) {
            value.replace(pos, from.size(), to);
            pos += to.size();
        }
    }
    return value;
}
