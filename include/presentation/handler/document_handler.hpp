#pragma once

// 文档同步与工作区文件事件方法注册

#include "application/app.hpp"
#include "presentation/handler/server_hooks.hpp"
#include "presentation/router/message_router.hpp"

#include <memory>
#include <nlohmann/json.hpp>
#include <string>
#include <utility>

namespace presentation::handler {

class DocumentHandler {
public:
    DocumentHandler(MessageRouter &router, std::shared_ptr<application::App> app, ServerHooks &hooks)
        : app_(app), hooks_(hooks) {
        router.Register("textDocument/didOpen", [app](const nlohmann::json &params) {
            return app->DidOpen(params);
        });
        router.Register("textDocument/didSave", [app](const nlohmann::json &params) {
            return app->DidSave(params);
        });
        router.Register("textDocument/didChange", [app](const nlohmann::json &params) {
            return app->DidChange(params);
        });
        router.Register("textDocument/didClose", [app](const nlohmann::json &params) {
            return app->DidClose(params);
        });
        router.Register("textDocument/willSave", [app](const nlohmann::json &params) {
            return app->WillSave(params);
        });
        router.Register("textDocument/willSaveWaitUntil", [app](const nlohmann::json &params) {
            return app->WillSaveWaitUntil(params);
        });
        router.Register("workspace/textDocumentContent", [app](const nlohmann::json &params) {
            return app->TextDocumentContent(params);
        });
        router.Register("workspace/willCreateFiles", [app](const nlohmann::json &params) {
            return app->WillCreateFiles(params);
        });
        router.Register("workspace/willRenameFiles", [app](const nlohmann::json &params) {
            return app->WillRenameFiles(params);
        });
        router.Register("workspace/willDeleteFiles", [app](const nlohmann::json &params) {
            return app->WillDeleteFiles(params);
        });
        router.Register("workspace/didRenameFiles", [app](const nlohmann::json &params) {
            return app->DidRenameFiles(params);
        });
        router.Register("workspace/didDeleteFiles", [app](const nlohmann::json &params) {
            return app->DidDeleteFiles(params);
        });
        router.Register("workspace/didCreateFiles", [app](const nlohmann::json &params) {
            return app->DidCreateFiles(params);
        });
        router.Register("workspace/didChangeWatchedFiles", [app](const nlohmann::json &params) {
            return app->DidChangeWatchedFiles(params);
        });
        router.Register("workspace/didChangeWorkspaceFolders", [app](const nlohmann::json &params) {
            return app->DidChangeWorkspaceFolders(params);
        });
    }

    // 文档/工作区文件事件的后置动作（响应前执行）
    void AfterRequest(const std::string &method, const nlohmann::json & /*params*/) const {
        if (method == "workspace/didChangeWatchedFiles" || method == "workspace/didChangeWorkspaceFolders"
            || method == "workspace/didCreateFiles" || method == "workspace/didDeleteFiles"
            || method == "workspace/didRenameFiles")
            hooks_.RequestDiagnosticRefresh();
    }

    // 文档变更后的诊断推送、内容刷新、折叠范围刷新（响应后执行）
    void AfterResponse(const std::string &method, const nlohmann::json &params) const {
        if (!hooks_.SupportsPullDiagnostics()
            && (method == "textDocument/didOpen" || method == "textDocument/didChange"
                || method == "textDocument/didSave")) {
            const auto diagParams = app_->Diagnose(params);
            if (!diagParams.is_null())
                hooks_.sendNotification("textDocument/publishDiagnostics", diagParams);
        }

        // LSP 3.18: 文档保存后通知客户端刷新服务端提供的文档内容
        if (method == "textDocument/didSave" && hooks_.SupportsTextDocumentContent()) {
            if (params.contains("textDocument") && params["textDocument"].contains("uri")
                && params["textDocument"]["uri"].is_string())
                hooks_.RequestTextDocumentContentRefresh(params["textDocument"]["uri"].template get<std::string>());
        }

        // LSP 3.18: 文件系统事件后通知客户端刷新受影响文档的内容 / folding ranges
        if (method == "workspace/didChangeWatchedFiles" || method == "workspace/didCreateFiles"
            || method == "workspace/didDeleteFiles" || method == "workspace/didRenameFiles") {
            hooks_.NotifyTextDocumentContentRefreshForFileEvent(method, params);
            hooks_.RequestFoldingRangeRefresh();
        }
        if (method == "workspace/didChangeWorkspaceFolders")
            hooks_.RequestFoldingRangeRefresh();

        // 文档关闭后清除该文档的诊断信息（pull diagnostics 客户端自行拉取，无需推送）
        if (!hooks_.SupportsPullDiagnostics() && method == "textDocument/didClose") {
            if (params.contains("textDocument") && params["textDocument"].contains("uri")) {
                hooks_.sendNotification(
                    "textDocument/publishDiagnostics",
                    nlohmann::json{{"uri", params["textDocument"]["uri"]}, {"diagnostics", nlohmann::json::array()}});
            }
        }
    }

private:
    std::shared_ptr<application::App> app_;
    ServerHooks                      &hooks_;
};

}  // namespace presentation::handler
