#pragma once

// file:// URI 与本地文件路径互转（LSP 3.18 workspace/textDocumentContent 使用）

#include <cctype>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace infra::common {

inline std::string PercentDecode(std::string_view in) {
    auto hexVal = [](char c) -> int {
        if (c >= '0' && c <= '9')
            return c - '0';
        if (c >= 'a' && c <= 'f')
            return c - 'a' + 10;
        if (c >= 'A' && c <= 'F')
            return c - 'A' + 10;
        return -1;
    };

    std::string out;
    out.reserve(in.size());
    for (std::size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '%' && i + 2 < in.size()) {
            const int hi = hexVal(in[i + 1]);
            const int lo = hexVal(in[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back(static_cast<char>((hi << 4) | lo));
                i += 2;
                continue;
            }
        }
        out.push_back(in[i]);
    }
    return out;
}

// 将 file:// URI 转为本地路径；非 file scheme 返回 nullopt。
inline std::optional<std::filesystem::path> FileUriToPath(std::string_view uri) {
    constexpr std::string_view kPrefix = "file://";
    if (uri.rfind(kPrefix, 0) != 0)
        return std::nullopt;

    std::string rest(uri.substr(kPrefix.size()));
    // 跳过可选 authority（空或 localhost）
    if (!rest.empty() && rest[0] != '/') {
        const auto slash = rest.find('/');
        if (slash == std::string::npos)
            return std::nullopt;
        rest = rest.substr(slash);
    }
#ifdef _WIN32
    // file:///C:/path -> C:/path
    if (rest.size() >= 3 && rest[0] == '/' && std::isalpha(static_cast<unsigned char>(rest[1])) && rest[2] == ':')
        rest = rest.substr(1);
#endif
    return std::filesystem::path(PercentDecode(rest));
}

}  // namespace infra::common
