#pragma once

// file:// URI 与本地文件路径互转（LSP 3.18 workspace/textDocumentContent 使用）

#include <cctype>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace infrastructure::common {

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

inline std::string PercentEncodePath(std::string_view in) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string           out;
    out.reserve(in.size());
    for (const unsigned char c : in) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_'
            || c == '.' || c == '~' || c == '/' || c == ':') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(kHex[c >> 4]);
            out.push_back(kHex[c & 0x0F]);
        }
    }
    return out;
}

// 将本地路径转为 file:// URI（路径分隔符统一为 '/'，必要时进行百分号编码）。
inline std::string PathToFileUri(const std::filesystem::path &path) {
    std::string p = path.generic_string();
#ifdef _WIN32
    // C:/path -> /C:/path，使 file:///C:/path 符合规范
    if (!p.empty() && p[0] != '/')
        p.insert(p.begin(), '/');
#endif
    return "file://" + PercentEncodePath(p);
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

}  // namespace infrastructure::common
