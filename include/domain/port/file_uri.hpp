#pragma once

// file:// URI 与本地路径转换端口

#include <optional>
#include <string>
#include <string_view>

namespace domain::port {

class FileUri {
public:
    virtual ~FileUri() = default;

    [[nodiscard]] virtual auto ToPath(std::string_view uri) const -> std::optional<std::string> = 0;
    [[nodiscard]] virtual auto FromPath(std::string_view path) const -> std::string             = 0;
};

}  // namespace domain::port
