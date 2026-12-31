#pragma once

// LSP 方法路由：维护 method → handler 映射

#include <functional>
#include <nlohmann/json.hpp>
#include <string>
#include <unordered_map>
#include <utility>

namespace presentation {

class MessageRouter {
public:
    using Handler = std::function<nlohmann::json(const nlohmann::json &)>;

    void Register(const std::string &method, Handler handler) {
        handlers_.emplace(method, std::move(handler));
    }

    [[nodiscard]] auto Find(const std::string &method) const -> const Handler * {
        const auto it = handlers_.find(method);
        return it != handlers_.end() ? &it->second : nullptr;
    }

private:
    std::unordered_map<std::string, Handler> handlers_;
};

}  // namespace presentation
