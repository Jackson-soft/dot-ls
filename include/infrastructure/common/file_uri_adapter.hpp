#pragma once

// domain::port::FileUri 的 file:// URI 适配器

#include "domain/port/file_uri.hpp"
#include "infrastructure/common/uri.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace infrastructure::common {

class FileUriAdapter final : public domain::port::FileUri {
public:
    [[nodiscard]] auto ToPath(std::string_view uri) const -> std::optional<std::string> override {
        const auto path = FileUriToPath(uri);
        if (!path)
            return std::nullopt;
        return path->generic_string();
    }

    [[nodiscard]] auto FromPath(std::string_view path) const -> std::string override {
        return PathToFileUri(std::filesystem::path(std::string(path)));
    }
};

}  // namespace infrastructure::common
