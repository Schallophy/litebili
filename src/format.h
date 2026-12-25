#pragma once

#include <cstdint>
#include <ctime>
#include <string>

std::string formatCount(uint64_t count);
std::string formatDuration(int seconds);
std::string formatDateLabel(std::time_t now);

std::string trim(std::string value);
std::string lowerAscii(std::string value);
std::string decodeHtmlEntities(std::string value);
