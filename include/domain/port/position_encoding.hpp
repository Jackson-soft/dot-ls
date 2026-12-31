#pragma once

// 位置编码端口：提供当前协商后的客户端位置编码（utf-8 / utf-16 / utf-32）

#include "domain/value_object/text_encoding.hpp"

namespace domain::port {

class PositionEncodingProvider {
public:
    virtual ~PositionEncodingProvider() = default;

    [[nodiscard]] virtual auto Current() const -> value_object::PositionEncoding = 0;
};

}  // namespace domain::port
