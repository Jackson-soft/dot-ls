#pragma once

// 服务器为 handler 提供的协议层能力（能力查询、消息发送、后置刷新动作）

#include <functional>
#include <nlohmann/json.hpp>
#include <string>

namespace presentation::handler {

class ServerHooks {
public:
    virtual ~ServerHooks() = default;

    // ── 客户端能力 ───────────────────────────────────────────────────────────
    [[nodiscard]] virtual bool WatchesDynamicRegistration() const     = 0;
    [[nodiscard]] virtual bool SupportsWorkspaceConfiguration() const = 0;
    [[nodiscard]] virtual bool SupportsWorkspaceFolders() const       = 0;
    [[nodiscard]] virtual bool SupportsPullDiagnostics() const        = 0;
    [[nodiscard]] virtual bool SupportsTextDocumentContent() const    = 0;
    [[nodiscard]] virtual bool SupportsApplyEdit() const              = 0;
    [[nodiscard]] virtual bool SupportsWorkDoneProgressCreate() const = 0;
    [[nodiscard]] virtual auto NextProgressToken() -> std::string     = 0;

    // ── 消息发送 ─────────────────────────────────────────────────────────────
    virtual void sendNotification(const std::string &method, const nlohmann::json &params) = 0;
    virtual void sendServerRequest(const std::string                          &method,
                                   const nlohmann::json                       &params,
                                   std::function<void(const nlohmann::json &)> onResponse = {})
        = 0;
    virtual void sendProgress(const nlohmann::json &token, const nlohmann::json &value) = 0;

    // ── 协议后置动作 ─────────────────────────────────────────────────────────
    virtual void RegisterFileWatchers()                                    = 0;
    virtual void RequestWorkspaceConfiguration()                           = 0;
    virtual void RequestWorkspaceFolders()                                 = 0;
    virtual void RequestRefreshes()                                        = 0;
    virtual void RequestDiagnosticRefresh()                                = 0;
    virtual void RequestFoldingRangeRefresh()                              = 0;
    virtual void RequestTextDocumentContentRefresh(const std::string &uri) = 0;
    virtual void NotifyTextDocumentContentRefreshForFileEvent(const std::string &method, const nlohmann::json &params)
        = 0;
};

}  // namespace presentation::handler
