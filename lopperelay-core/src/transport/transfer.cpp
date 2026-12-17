#include "transport/transfer.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>

namespace lopperelay {
namespace transport {

long long TransferJob::nowMs()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

long long TransferJob::wallMs()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

std::string FormatBytes(std::uint64_t bytes)
{
    char buf[64];
    if (bytes < 1024) {
        std::snprintf(buf, sizeof(buf), "%llu B", static_cast<unsigned long long>(bytes));
    } else if (bytes < 1024ull * 1024ull) {
        std::snprintf(buf, sizeof(buf), "%.1f KB", static_cast<double>(bytes) / 1024.0);
    } else if (bytes < 1024ull * 1024ull * 1024ull) {
        std::snprintf(buf, sizeof(buf), "%.1f MB",
                      static_cast<double>(bytes) / (1024.0 * 1024.0));
    } else {
        std::snprintf(buf, sizeof(buf), "%.2f GB",
                      static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0));
    }
    return buf;
}

std::string FormatSpeed(double bytesPerSecond)
{
    if (bytesPerSecond <= 0.5) return "--";
    char buf[64];
    if (bytesPerSecond < 1024.0 * 1024.0) {
        std::snprintf(buf, sizeof(buf), "%.0f KB/s", bytesPerSecond / 1024.0);
    } else {
        std::snprintf(buf, sizeof(buf), "%.1f MB/s", bytesPerSecond / (1024.0 * 1024.0));
    }
    return buf;
}

std::string FormatEta(long long etaMs)
{
    if (etaMs < 0) return "--";
    const long long seconds = (etaMs + 999) / 1000;
    if (seconds <= 1) return "马上好了";
    if (seconds < 60) return "还剩 " + std::to_string(seconds) + " 秒";
    if (seconds < 3600) {
        return "还剩 " + std::to_string(seconds / 60) + " 分 " +
               std::to_string(seconds % 60) + " 秒";
    }
    return "还剩 " + std::to_string(seconds / 3600) + " 小时";
}

std::string ExtensionLabel(const std::string& fileName)
{
    const std::size_t dot = fileName.find_last_of('.');
    std::string ext;
    if (dot != std::string::npos && dot + 1 < fileName.size()) {
        ext = fileName.substr(dot + 1);
    }
    if (ext.empty()) {
        // 没扩展名：退回名字的前两个字节（中文名可能被切，但这里只用于小方块）
        ext = fileName.substr(0, std::min<std::size_t>(2, fileName.size()));
    }
    if (ext.size() > 4) ext.resize(4);
    for (char& c : ext) {
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    }
    return ext;
}

}  // namespace transport
}  // namespace lopperelay
