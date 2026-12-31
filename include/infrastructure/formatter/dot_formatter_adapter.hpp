#pragma once

#include "domain/port/formatter.hpp"
#include "infrastructure/formatter/dot_formatter.hpp"

namespace infrastructure::formatter {

// domain::port::Formatter 的 Tree-sitter/DotFormatter 适配器实现。
class DotFormatterAdapter final : public domain::port::Formatter {
public:
    auto Format(std::string_view source, const domain::value_object::FormattingOptions &opts) const
        -> std::string override {
        return DotFormatter::Format(source, opts);
    }
};

}  // namespace infrastructure::formatter
