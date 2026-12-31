#pragma once

// 请求取消端口：语义 Token 等长耗时计算可通过它提前退出

namespace domain::port {

class Cancellation {
public:
    virtual ~Cancellation() = default;

    [[nodiscard]] virtual bool IsCanceled() const = 0;
};

}  // namespace domain::port
