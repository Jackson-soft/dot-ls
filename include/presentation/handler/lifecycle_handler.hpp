#pragma once

// 生命周期 / 配置 / trace 相关方法注册

#include "application/app.hpp"
#include "presentation/handler/server_hooks.hpp"
#include "presentation/router/message_router.hpp"

#include <functional>
#include <memory>
#include <nlohmann/json.hpp>
#include <string>
#include <utility>

namespace presentation::handler {

// 注册 initialize/initialized/shutdown/exit 等生命周期方法。
// shutdown/exit/$setTrace 需要操作服务器状态，由调用方注入回调。
class LifecycleHandler {
public:
    using JsonCallback = std::function<nlohmann::json(const nlohmann::json &)>;

    LifecycleHandler(MessageRouter                    &router,
                     std::shared_ptr<application::App> app,
                     ServerHooks                      &hooks,
                     JsonCallback                      onShutdown,
                     JsonCallback                      onExit,
                     JsonCallback                      onSetTrace)
        : hooks_(hooks) {
        router.Register("initialize", [app](const nlohmann::json &params) {
            return app->Initialize(params);
        });
        router.Register("initialized", [app](const nlohmann::json &params) {
            return app->Initialized(params);
        });
        router.Register("shutdown", std::move(onShutdown));
        router.Register("exit", std::move(onExit));
        router.Register("$/setTrace", std::move(onSetTrace));
        router.Register("workspace/didChangeConfiguration", [app](const nlohmann::json &params) {
            return app->DidChangeConfiguration(params);
        });
        // 协议合规：收到但无需处理的通知
        for (const auto *noop : {"$/cancelRequest", "$/logTrace", "$/progress", "window/workDoneProgress/cancel"}) {
            router.Register(noop, [](const nlohmann::json &) {
                return nlohmann::json{};
            });
        }
    }

    // 生命周期/配置类请求的后置动作（响应前执行）
    void AfterRequest(const std::string &method, const nlohmann::json & /*params*/) const {
        if (method == "initialized") {
            if (hooks_.WatchesDynamicRegistration())
                hooks_.RegisterFileWatchers();
            if (hooks_.SupportsWorkspaceConfiguration())
                hooks_.RequestWorkspaceConfiguration();
            if (hooks_.SupportsWorkspaceFolders())
                hooks_.RequestWorkspaceFolders();
        }
        if (method == "workspace/didChangeConfiguration")
            hooks_.RequestRefreshes();
    }

private:
    ServerHooks &hooks_;
};

}  // namespace presentation::handler
