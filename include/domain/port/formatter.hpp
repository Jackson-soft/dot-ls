#pragma once

#include "domain/value_object/formatting_options.hpp"

#include <string>
#include <string_view>

namespace domain::port {

// DOT 格式化端口；由基础设施层提供实现。
class Formatter {
public:
    virtual ~Formatter() = default;

    virtual auto Format(std::string_view source, const domain::value_object::FormattingOptions &opts) const
        -> std::string
        = 0;
};

}  // namespace domain::port
