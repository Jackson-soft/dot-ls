#pragma once

// 应用层共享的位置编码协商状态

#include "domain/port/position_encoding.hpp"

namespace application::service {

class PositionEncodingState final : public domain::port::PositionEncodingProvider {
public:
    [[nodiscard]] auto Current() const -> domain::value_object::PositionEncoding override {
        return encoding_;
    }

    void Set(domain::value_object::PositionEncoding encoding) {
        encoding_ = encoding;
    }

private:
    domain::value_object::PositionEncoding encoding_{domain::value_object::PositionEncoding::Utf16};
};

}  // namespace application::service
