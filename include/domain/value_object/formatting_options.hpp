#pragma once

#include <cstddef>

namespace domain::value_object {

// 格式化选项值对象（领域层不依赖 LSP 协议类型）。
struct FormattingOptions {
    std::size_t tabSize{4};
    bool        insertSpaces{true};  // true = 空格，false = 制表符
    bool        trimTrailingWhitespace{false};
    bool        insertFinalNewline{true};
    bool        trimFinalNewlines{false};
};

}  // namespace domain::value_object
