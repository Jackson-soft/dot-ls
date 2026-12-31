#pragma once

// domain::port::Cancellation 的进程级取消状态实现

#include "domain/port/cancellation.hpp"
#include "infrastructure/common/cancel.hpp"

namespace infrastructure::common {

class CancellationAdapter final : public domain::port::Cancellation {
public:
    [[nodiscard]] bool IsCanceled() const override {
        return infrastructure::common::IsCanceled();
    }
};

}  // namespace infrastructure::common
