#pragma once

// 用户界面层

#include "application/app.hpp"
#include "infra/common/cancel.hpp"
#include "infra/common/ring_buffer.hpp"
#include "jsonrpc/request.hpp"
#include "jsonrpc/response.hpp"
#include "protocol/lsp/basic.hpp"
#include "protocol/lsp/flag.hpp"

#include <algorithm>
#include <array>
#include <boost/asio.hpp>
#include <boost/asio/awaitable.hpp>
#include <boost/asio/co_spawn.hpp>
#include <boost/asio/detached.hpp>
#include <boost/asio/use_awaitable.hpp>
#include <boost/pool/object_pool.hpp>
#include <condition_variable>
#include <cstdlib>
#include <deque>
#include <format>
#include <functional>
#include <memory>
#include <mutex>
#include <nlohmann/json.hpp>
#include <optional>
#include <print>
#include <span>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace interface {

// LSP 生命周期状态
// Uninitialized ──(initialize)──► Running ──(shutdown)──► ShuttingDown
//                                                              │
//                                                         (exit) ▼
//                                                         std::exit(0)
enum class State { Uninitialized, Running, ShuttingDown };

// ── 平台相关 I/O 类型 ─────────────────────────────────────────────────────────
#ifdef _WIN32
using StdioStream = boost::asio::windows::stream_handle;
#else
using StdioStream = boost::asio::posix::stream_descriptor;
#endif

class Server {
public:
    explicit Server(boost::asio::io_context &ioCtx)
        : io_(ioCtx),
#ifdef _WIN32
          stdin_(ioCtx, ::GetStdHandle(STD_INPUT_HANDLE)), stdout_(ioCtx, ::GetStdHandle(STD_OUTPUT_HANDLE))
#else
          stdin_(ioCtx, ::dup(STDIN_FILENO)), stdout_(ioCtx, ::dup(STDOUT_FILENO))
#endif
    {
        enroll();
        worker_ = std::thread([this] {
            WorkerLoop();
        });
    }

    ~Server() {
        {
            std::lock_guard lk(queueMutex_);
            stopWorker_ = true;
        }
        workerCv_.notify_all();
        if (worker_.joinable())
            worker_.join();
        Close();
    }

    auto Run() -> boost::asio::awaitable<void> {
        try {
            while (true) {
                if (auto message = co_await read(); !message.empty()) {
                    if (TryHandleCancel(message))
                        continue;
                    EnqueueWork(std::move(message));
                }
            }
        } catch (const boost::system::system_error &e) {
            // 客户端断开（EOF）或 io_context 停止时正常退出，其他错误记录
            if (e.code() != boost::asio::error::eof && e.code() != boost::asio::error::operation_aborted
                && e.code() != boost::asio::error::broken_pipe) {
                std::print(stderr, "[dot-ls] unexpected I/O error: {}\n", e.what());
            }
            Close();
        } catch (const std::exception &e) {
            // 防御性兜底：co_spawn(..., boost::asio::detached) 会静默丢弃从协程逃逸的
            // 异常（既不 terminate 也不记录），导致进程无声无息地退出。任何未被
            // dispatch() 内部 try/catch 捕获的异常（例如消息头解析失败）都必须在这里
            // 落地记录，否则客户端只会看到连接被莫名关闭，没有任何诊断信息。
            std::print(stderr, "[dot-ls] unexpected error, server stopping: {}\n", e.what());
            Close();
        } catch (...) {
            std::print(stderr, "[dot-ls] unknown unexpected error, server stopping\n");
            Close();
        }
    }

    // ── 服务端主动弹窗 / 日志（window/showMessage, window/logMessage） ──────────
    // MessageType: 1=Error, 2=Warning, 3=Info, 4=Log
    void ShowMessage(int type, std::string_view msg) {
        sendNotification("window/showMessage", nlohmann::json{{"type", type}, {"message", msg}});
    }

    void LogMessage(int type, std::string_view msg) {
        sendNotification("window/logMessage", nlohmann::json{{"type", type}, {"message", msg}});
    }

    // ── 可选 server → client 请求 / 通知辅助方法 ──────────────────────────────
    void ShowDocument(const nlohmann::json &params, std::function<void(const nlohmann::json &)> onResponse = {}) {
        sendServerRequest("window/showDocument", params, std::move(onResponse));
    }

    void ShowMessageRequest(const nlohmann::json &params, std::function<void(const nlohmann::json &)> onResponse = {}) {
        sendServerRequest("window/showMessageRequest", params, std::move(onResponse));
    }

    void TelemetryEvent(const nlohmann::json &data) {
        sendNotification("telemetry/event", data);
    }

    void Close() {
        if (stdin_.is_open())
            stdin_.close();
        if (stdout_.is_open())
            stdout_.close();
    }

private:
    // ── 生命周期处理器 ───────────────────────────────────────────────────────────

    // shutdown: 标记服务端准备退出，返回 null（等 exit 通知再真正退出）
    auto Shutdown(const nlohmann::json & /*params*/) -> nlohmann::json {
        UnregisterFileWatchers();
        state_ = State::ShuttingDown;
        return nullptr;  // LSP 规范要求 shutdown 结果为 null
    }

    // exit: shutdown 之后收到 exit → 正常退出(0)；未经 shutdown 直接 exit → 异常退出(1)
    auto Exit(const nlohmann::json & /*params*/) -> nlohmann::json {
        Close();
        std::exit(state_ == State::ShuttingDown ? 0 : 1);
    }

    // ── 辅助：构造 JSON-RPC 错误对象 ─────────────────────────────────────────────
    static auto makeError(int code, std::string_view message) -> nlohmann::json {
        return nlohmann::json{{"code", code}, {"message", message}};
    }

    // ── 辅助：发送服务端主动请求（可选择性注册响应回调）─────────────────
    void sendServerRequest(const std::string                          &method,
                           const nlohmann::json                       &params,
                           std::function<void(const nlohmann::json &)> onResponse = {}) {
        const int      id = ++serverRequestId_;
        nlohmann::json req;
        req["jsonrpc"] = "2.0";
        req["id"]      = id;
        req["method"]  = method;
        req["params"]  = params;
        if (onResponse)
            pendingServerRequests_[id] = std::move(onResponse);
        const std::string body = req.dump();
        enqueueTx(std::format("{}{}{}{}", lsp::HeaderLen, body.size(), lsp::Delimiter, body));
    }

    // ── 辅助：处理客户端发回的响应消息（服务端主动请求的回包）─────────
    void handleResponse(const nlohmann::json &msg) {
        if (!msg.contains("id") || !msg["id"].is_number_integer())
            return;
        const int id = msg["id"].get<int>();
        if (auto it = pendingServerRequests_.find(id); it != pendingServerRequests_.end()) {
            auto callback = std::move(it->second);
            pendingServerRequests_.erase(it);
            try {
                callback(msg);
            } catch (const std::exception &e) {
                std::print(stderr, "[dot-ls] response handler error: {}\n", e.what());
            }
        }
    }

    // ── 辅助：通知客户端刷新指定文档的内容（LSP 3.18，server → client）───
    void RequestTextDocumentContentRefresh(const std::string &uri) {
        sendServerRequest("workspace/textDocumentContent/refresh", nlohmann::json{{"uri", uri}});
    }

    // 文件系统事件后，对受影响的文档请求刷新服务端提供的文档内容
    void NotifyTextDocumentContentRefreshForFileEvent(const std::string &method, const nlohmann::json &params) {
        if (!clientTextDocumentContentSupport_ || !params.is_object())
            return;
        const auto refreshUri = [&](const nlohmann::json &value) {
            if (value.is_string())
                RequestTextDocumentContentRefresh(value.get<std::string>());
        };
        if (method == "workspace/didChangeWatchedFiles" && params.contains("changes") && params["changes"].is_array()) {
            for (const auto &change : params["changes"]) {
                if (change.is_object() && change.contains("uri"))
                    refreshUri(change["uri"]);
            }
        } else if ((method == "workspace/didCreateFiles" || method == "workspace/didDeleteFiles"
                    || method == "workspace/didRenameFiles")
                   && params.contains("files") && params["files"].is_array()) {
            for (const auto &file : params["files"]) {
                if (!file.is_object())
                    continue;
                if (file.contains("uri"))
                    refreshUri(file["uri"]);
                if (file.contains("newUri"))
                    refreshUri(file["newUri"]);
            }
        }
    }

    // ── 辅助：动态注册文件监听器（LSP 3.16 dynamic registration）────────────
    void RegisterFileWatchers() {
        nlohmann::json watchers = nlohmann::json::array();
        watchers.push_back(nlohmann::json{{"globPattern", "**/*.dot"}, {"kind", 7}});
        nlohmann::json registration;
        registration["id"]              = "dot-ls-watch-dot-files";
        registration["method"]          = "workspace/didChangeWatchedFiles";
        registration["registerOptions"] = nlohmann::json{{"watchers", watchers}};
        nlohmann::json params;
        params["registrations"] = nlohmann::json::array({registration});
        sendServerRequest("client/registerCapability", params);
        fileWatcherRegistered_ = true;
    }

    // ── 辅助：反注册文件监听器（shutdown 时发送）───────────────────────────
    void UnregisterFileWatchers() {
        if (!fileWatcherRegistered_)
            return;
        nlohmann::json unregistration;
        unregistration["id"]     = "dot-ls-watch-dot-files";
        unregistration["method"] = "workspace/didChangeWatchedFiles";
        nlohmann::json params;
        params["unregisterations"] = nlohmann::json::array({unregistration});
        sendServerRequest("client/unregisterCapability", params);
        fileWatcherRegistered_ = false;
    }

    // ── 辅助：请求客户端刷新各类派生数据（LSP 3.16/3.17 workspace/*/refresh）──
    void RequestDiagnosticRefresh() {
        if (clientDiagnosticRefresh_)
            sendServerRequest("workspace/diagnostic/refresh", nlohmann::json::object());
    }

    void RequestFoldingRangeRefresh() {
        if (clientFoldingRangeRefresh_)
            sendServerRequest("workspace/foldingRange/refresh", nlohmann::json::object());
    }

    void RequestRefreshes() {
        RequestDiagnosticRefresh();
        if (clientSemanticTokensRefresh_)
            sendServerRequest("workspace/semanticTokens/refresh", nlohmann::json::object());
        if (clientInlayHintRefresh_)
            sendServerRequest("workspace/inlayHint/refresh", nlohmann::json::object());
        if (clientCodeLensRefresh_)
            sendServerRequest("workspace/codeLens/refresh", nlohmann::json::object());
        if (clientInlineValueRefresh_)
            sendServerRequest("workspace/inlineValue/refresh", nlohmann::json::object());
        RequestFoldingRangeRefresh();
    }

    // ── 辅助：请求客户端工作区配置（LSP 3.16 workspace/configuration）─────────
    void RequestWorkspaceConfiguration() {
        nlohmann::json item;
        item["section"] = "dot-ls";
        nlohmann::json params;
        params["items"] = nlohmann::json::array({item});
        sendServerRequest("workspace/configuration", params, [this](const nlohmann::json &msg) {
            if (!msg.contains("result") || !msg["result"].is_array() || msg["result"].empty())
                return;
            app_->ApplySettings(msg["result"][0]);
        });
    }

    // ── 辅助：向客户端请求当前工作区文件夹（LSP 3.16 workspace/workspaceFolders）──
    void RequestWorkspaceFolders() {
        sendServerRequest("workspace/workspaceFolders", nlohmann::json::object(), [this](const nlohmann::json &msg) {
            if (msg.contains("result") && msg["result"].is_array())
                app_->SetWorkspaceFolders(msg["result"]);
        });
    }

    // ── 辅助：发送 $/logTrace（当客户端通过 $/setTrace 启用 trace 时）──────────
    void SendTrace(std::string_view message, std::string_view verbose = {}) {
        nlohmann::json params;
        params["message"] = std::string(message);
        if (!verbose.empty())
            params["verbose"] = std::string(verbose);
        sendNotification("$/logTrace", params);
    }

    // ── 辅助：发送服务端主动通知 ────────────────────────────────────────────────────────
    // ── 辅助：发送服务端主动通知 ────────────────────────────────────────
    void sendNotification(const std::string &method, const nlohmann::json &params) {
        nlohmann::json notif;
        notif["jsonrpc"]       = "2.0";
        notif["method"]        = method;
        notif["params"]        = params;
        const std::string body = notif.dump();
        enqueueTx(std::format("{}{}{}{}", lsp::HeaderLen, body.size(), lsp::Delimiter, body));
    }

    // ── 辅助：发送 $/progress 工作进度通知 ─────────────────────────────
    void sendProgress(const nlohmann::json &token, const nlohmann::json &value) {
        nlohmann::json params;
        params["token"] = token;
        params["value"] = value;
        sendNotification("$/progress", params);
    }

    // ── 辅助：将结果按块以 $/progress 部分结果形式发送 ─────────────────────
    void sendPartialResultChunks(const nlohmann::json &token, const nlohmann::json &array) {
        constexpr std::size_t kChunkSize = 100;
        for (std::size_t i = 0; i < array.size(); i += kChunkSize) {
            nlohmann::json    chunk = nlohmann::json::array();
            const std::size_t end   = std::min(i + kChunkSize, array.size());
            for (std::size_t j = i; j < end; ++j)
                chunk.push_back(array[j]);
            sendProgress(token, chunk);
        }
    }

    // ── 将格式化响应追加到发送队列 ──────────────────────────────────────────────
    void sendResponse(uranus::jsonrpc::Response *output) {
        const auto body = output->String();
        enqueueTx(std::format("{}{}{}{}", lsp::HeaderLen, body.size(), lsp::Delimiter, body));
    }

    // ── 辅助：发送错误响应 ────────────────────────────────────────────────────────
    void sendError(const uranus::jsonrpc::Id &id, int code, std::string_view message) {
        auto *const output = response_.construct();
        output->SetId(id);
        output->SetError(makeError(code, message));
        sendResponse(output);
        response_.destroy(output);
    }

    // ── 辅助：线程安全地入队待发送消息，并在 IO 线程上触发刷出 ──────────────
    void enqueueTx(std::string msg) {
        bool needPost = false;
        {
            std::lock_guard lk(txMutex_);
            txQueue_.push_back(std::move(msg));
            if (!flushing_) {
                flushing_ = true;
                needPost  = true;
            }
        }
        if (needPost) {
            boost::asio::post(io_.get_executor(), [this] {
                boost::asio::co_spawn(io_, FlushLoop(), boost::asio::detached);
            });
        }
    }

    // ── 将 txQueue_ 中的消息依次刷入 stdout（仅在 IO 线程上运行）─────────────
    auto FlushLoop() -> boost::asio::awaitable<void> {
        try {
            for (;;) {
                std::string msg;
                {
                    std::lock_guard lk(txMutex_);
                    if (txQueue_.empty()) {
                        flushing_ = false;
                        co_return;
                    }
                    msg = std::move(txQueue_.front());
                    txQueue_.pop_front();
                }
                co_await boost::asio::async_write(stdout_, boost::asio::buffer(msg), boost::asio::use_awaitable);
            }
        } catch (const boost::system::system_error &e) {
            {
                std::lock_guard lk(txMutex_);
                flushing_ = false;
            }
            if (e.code() != boost::asio::error::eof && e.code() != boost::asio::error::operation_aborted
                && e.code() != boost::asio::error::broken_pipe) {
                std::print(stderr, "[dot-ls] write error: {}\n", e.what());
            }
            Close();
        }
    }

    // ── 注册处理接口 ──────────────────────────────────────────────────────────────
    void enroll() {
        handler_.emplace("initialize", [app = app_](const nlohmann::json &params) {
            return app->Initialize(params);
        });
        handler_.emplace("initialized", [app = app_](const nlohmann::json &params) {
            return app->Initialized(params);
        });
        handler_.emplace("textDocument/didOpen", [app = app_](const nlohmann::json &params) {
            return app->DidOpen(params);
        });
        handler_.emplace("textDocument/didSave", [app = app_](const nlohmann::json &params) {
            return app->DidSave(params);
        });
        handler_.emplace("textDocument/didChange", [app = app_](const nlohmann::json &params) {
            return app->DidChange(params);
        });
        handler_.emplace("textDocument/didClose", [app = app_](const nlohmann::json &params) {
            return app->DidClose(params);
        });
        handler_.emplace("textDocument/completion", [app = app_](const nlohmann::json &params) {
            return app->Completion(params);
        });
        handler_.emplace("completionItem/resolve", [app = app_](const nlohmann::json &params) {
            return app->Resolve(params);
        });
        handler_.emplace("shutdown", [this](const nlohmann::json &params) {
            return Shutdown(params);
        });
        handler_.emplace("exit", [this](const nlohmann::json &params) {
            return Exit(params);
        });
        // ── 新功能 handler ────────────────────────────────────────────────────────────────────
        handler_.emplace("textDocument/hover", [app = app_](const nlohmann::json &params) {
            return app->Hover(params);
        });
        handler_.emplace("textDocument/definition", [app = app_](const nlohmann::json &params) {
            return app->Definition(params);
        });
        handler_.emplace("textDocument/declaration", [app = app_](const nlohmann::json &params) {
            return app->Declaration(params);
        });
        handler_.emplace("textDocument/typeDefinition", [app = app_](const nlohmann::json &params) {
            return app->TypeDefinition(params);
        });
        handler_.emplace("textDocument/implementation", [app = app_](const nlohmann::json &params) {
            return app->Implementation(params);
        });
        handler_.emplace("textDocument/references", [app = app_](const nlohmann::json &params) {
            return app->References(params);
        });
        handler_.emplace("textDocument/documentHighlight", [app = app_](const nlohmann::json &params) {
            return app->DocumentHighlight(params);
        });
        handler_.emplace("textDocument/semanticTokens/full", [app = app_](const nlohmann::json &params) {
            return app->SemanticTokensFull(params);
        });
        handler_.emplace("textDocument/semanticTokens/range", [app = app_](const nlohmann::json &params) {
            return app->SemanticTokensRange(params);
        });
        handler_.emplace("textDocument/codeAction", [app = app_](const nlohmann::json &params) {
            return app->CodeAction(params);
        });
        handler_.emplace("textDocument/formatting", [app = app_](const nlohmann::json &params) {
            return app->Formatting(params);
        });
        handler_.emplace("textDocument/rangeFormatting", [app = app_](const nlohmann::json &params) {
            return app->RangeFormatting(params);
        });
        handler_.emplace("textDocument/onTypeFormatting", [app = app_](const nlohmann::json &params) {
            return app->OnTypeFormatting(params);
        });
        handler_.emplace("textDocument/documentSymbol", [app = app_](const nlohmann::json &params) {
            return app->DocumentSymbol(params);
        });
        handler_.emplace("textDocument/rename", [app = app_](const nlohmann::json &params) {
            return app->Rename(params);
        });
        handler_.emplace("textDocument/prepareRename", [app = app_](const nlohmann::json &params) {
            return app->PrepareRename(params);
        });
        handler_.emplace("textDocument/foldingRange", [app = app_](const nlohmann::json &params) {
            return app->FoldingRange(params);
        });
        handler_.emplace("textDocument/selectionRange", [app = app_](const nlohmann::json &params) {
            return app->SelectionRange(params);
        });
        handler_.emplace("textDocument/inlayHint", [app = app_](const nlohmann::json &params) {
            return app->InlayHint(params);
        });
        handler_.emplace("inlayHint/resolve", [app = app_](const nlohmann::json &params) {
            return app->InlayHintResolve(params);
        });
        handler_.emplace("textDocument/codeLens", [app = app_](const nlohmann::json &params) {
            return app->CodeLens(params);
        });
        handler_.emplace("codeLens/resolve", [app = app_](const nlohmann::json &params) {
            return app->CodeLensResolve(params);
        });
        handler_.emplace("textDocument/documentLink", [app = app_](const nlohmann::json &params) {
            return app->DocumentLink(params);
        });
        handler_.emplace("documentLink/resolve", [app = app_](const nlohmann::json &params) {
            return app->DocumentLinkResolve(params);
        });
        handler_.emplace("workspace/symbol", [app = app_](const nlohmann::json &params) {
            return app->WorkspaceSymbol(params);
        });
        handler_.emplace("workspace/executeCommand", [app = app_](const nlohmann::json &params) {
            return app->ExecuteCommand(params);
        });
        handler_.emplace("textDocument/signatureHelp", [app = app_](const nlohmann::json &params) {
            return app->SignatureHelp(params);
        });
        handler_.emplace("textDocument/linkedEditingRange", [app = app_](const nlohmann::json &params) {
            return app->LinkedEditingRange(params);
        });
        handler_.emplace("textDocument/documentColor", [app = app_](const nlohmann::json &params) {
            return app->DocumentColor(params);
        });
        handler_.emplace("textDocument/colorPresentation", [app = app_](const nlohmann::json &params) {
            return app->ColorPresentation(params);
        });
        // ── LSP 3.18 handlers ─────────────────────────────────────────────
        handler_.emplace("textDocument/inlineCompletion", [app = app_](const nlohmann::json &params) {
            return app->InlineCompletion(params);
        });
        handler_.emplace("textDocument/rangesFormatting", [app = app_](const nlohmann::json &params) {
            return app->RangesFormatting(params);
        });
        handler_.emplace("workspace/textDocumentContent", [app = app_](const nlohmann::json &params) {
            return app->TextDocumentContent(params);
        });
        // ── LSP 3.16/3.17 handlers ───────────────────────────────────────────
        handler_.emplace("textDocument/semanticTokens/full/delta", [app = app_](const nlohmann::json &params) {
            return app->SemanticTokensDelta(params);
        });
        handler_.emplace("textDocument/inlineValue", [app = app_](const nlohmann::json &params) {
            return app->InlineValue(params);
        });
        handler_.emplace("textDocument/moniker", [app = app_](const nlohmann::json &params) {
            return app->Moniker(params);
        });
        handler_.emplace("textDocument/prepareCallHierarchy", [app = app_](const nlohmann::json &params) {
            return app->PrepareCallHierarchy(params);
        });
        handler_.emplace("callHierarchy/incomingCalls", [app = app_](const nlohmann::json &params) {
            return app->CallHierarchyIncomingCalls(params);
        });
        handler_.emplace("callHierarchy/outgoingCalls", [app = app_](const nlohmann::json &params) {
            return app->CallHierarchyOutgoingCalls(params);
        });
        handler_.emplace("textDocument/prepareTypeHierarchy", [app = app_](const nlohmann::json &params) {
            return app->PrepareTypeHierarchy(params);
        });
        handler_.emplace("typeHierarchy/supertypes", [app = app_](const nlohmann::json &params) {
            return app->TypeHierarchySupertypes(params);
        });
        handler_.emplace("typeHierarchy/subtypes", [app = app_](const nlohmann::json &params) {
            return app->TypeHierarchySubtypes(params);
        });
        handler_.emplace("workspaceSymbol/resolve", [app = app_](const nlohmann::json &params) {
            return app->WorkspaceSymbolResolve(params);
        });
        handler_.emplace("codeAction/resolve", [app = app_](const nlohmann::json &params) {
            return app->CodeActionResolve(params);
        });
        handler_.emplace("textDocument/diagnostic", [app = app_](const nlohmann::json &params) {
            return app->Diagnostic(params);
        });
        handler_.emplace("workspace/diagnostic", [app = app_](const nlohmann::json &params) {
            return app->WorkspaceDiagnostic(params);
        });
        handler_.emplace("textDocument/willSave", [app = app_](const nlohmann::json &params) {
            return app->WillSave(params);
        });
        handler_.emplace("textDocument/willSaveWaitUntil", [app = app_](const nlohmann::json &params) {
            return app->WillSaveWaitUntil(params);
        });
        handler_.emplace("workspace/willCreateFiles", [app = app_](const nlohmann::json &params) {
            return app->WillCreateFiles(params);
        });
        handler_.emplace("workspace/willRenameFiles", [app = app_](const nlohmann::json &params) {
            return app->WillRenameFiles(params);
        });
        handler_.emplace("workspace/willDeleteFiles", [app = app_](const nlohmann::json &params) {
            return app->WillDeleteFiles(params);
        });
        handler_.emplace("workspace/didRenameFiles", [app = app_](const nlohmann::json &params) {
            return app->DidRenameFiles(params);
        });
        handler_.emplace("workspace/didDeleteFiles", [app = app_](const nlohmann::json &params) {
            return app->DidDeleteFiles(params);
        });
        handler_.emplace("workspace/didCreateFiles", [app = app_](const nlohmann::json &params) {
            return app->DidCreateFiles(params);
        });
        handler_.emplace("workspace/didChangeWatchedFiles", [app = app_](const nlohmann::json &params) {
            return app->DidChangeWatchedFiles(params);
        });
        handler_.emplace("workspace/didChangeWorkspaceFolders", [app = app_](const nlohmann::json &params) {
            return app->DidChangeWorkspaceFolders(params);
        });
        handler_.emplace("$/setTrace", [this](const nlohmann::json &params) {
            if (params.contains("value") && params["value"].is_string())
                traceLevel_ = params["value"].template get<std::string>();
            return nlohmann::json{};
        });
        handler_.emplace("workspace/didChangeConfiguration", [app = app_](const nlohmann::json &params) {
            return app->DidChangeConfiguration(params);
        });
        // ── 协议合规：收到但无需处理的通知 ──────────────────────────────────
        for (const auto *noop : {"$/cancelRequest", "$/logTrace", "$/progress", "window/workDoneProgress/cancel"}) {
            handler_.emplace(noop, [](const nlohmann::json &) {
                return nlohmann::json{};
            });
        }
    }

    // ── 读取一条完整的 LSP 消息体 ─────────────────────────────────────────────────
    auto read() -> boost::asio::awaitable<std::string> {
        while (true) {
            // 反复尝试从缓冲区解析：上一次 async_read_some 可能已经一次性读入了多条
            // 流水线消息（客户端连续发送 didOpen/didChange 等被合并进同一次系统调用
            // 读取的情况很常见），或者刚跳过一段畸形头部后，缓冲区里可能立刻就暴露出
            // 下一条完整消息。tryParseMessage() 每次至多消费一段坏数据或一条消息，
            // 因此只要它让缓冲区变小（取得了进展），就必须继续重试，而不能想当然地
            // 转去阻塞读取新字节——那样会让已经缓冲好的消息永远等不到处理时机
            // （客户端往往要等服务端先响应，才会发送下一条消息，从而造成永久卡死）。
            for (;;) {
                const auto sizeBefore = rxBuf_.size();
                if (auto msg = tryParseMessage()) {
                    co_return std::move(*msg);
                }
                if (rxBuf_.size() == sizeBefore) {
                    break;  // 没有取得任何进展：确实需要更多字节才能继续
                }
            }

            // 缓冲区中没有完整消息，才真正阻塞读取更多字节
            std::array<char, 4096> tmp{};
            const std::size_t n = co_await stdin_.async_read_some(boost::asio::buffer(tmp), boost::asio::use_awaitable);
            const auto        written = rxBuf_.push(std::span<const char>(tmp.data(), n));
            if (written < n) {
                std::print(stderr, "[dot-ls] warn: rx buffer full, {} byte(s) dropped\n", n - written);
            }
        }
    }

    // ── 从接收环形缓冲区解析一条完整消息（无副作用地探测，成功后消费） ────────────────
    auto tryParseMessage() -> std::optional<std::string> {
        // 查找头部结束标记 "\r\n\r\n"
        constexpr std::array<char, 4> kDelim   = {'\r', '\n', '\r', '\n'};
        const std::size_t             delimPos = rxBuf_.find(std::span<const char>(kDelim.data(), kDelim.size()));
        if (delimPos == infra::common::RingBuffer<char>::npos)
            return std::nullopt;

        // 提取并解析头部
        std::string header(delimPos, '\0');
        rxBuf_.copy_out(delimPos, header.data());

        const auto prefixPos = header.find(lsp::HeaderLen);
        if (prefixPos == std::string::npos) {
            rxBuf_.consume(delimPos + kDelim.size());  // 跳过格式错误的头部
            return std::nullopt;
        }

        // std::stoul 在值非数字 / 超出范围时会抛出 std::invalid_argument /
        // std::out_of_range。此处若不捕获，异常会从 read() 一路逃逸到
        // co_spawn(..., boost::asio::detached) 的协程边界——detached 会静默丢弃
        // 该异常，既不 terminate 也不记录任何日志，导致整个 server 进程无声退出。
        // 因此必须像格式错误的头部一样，将其当作坏消息跳过并继续读取。
        std::size_t bodyLen = 0;
        try {
            bodyLen = std::stoul(header.substr(prefixPos + lsp::HeaderLen.size()));
        } catch (const std::exception &e) {
            std::print(stderr, "[dot-ls] warn: invalid Content-Length header, skipping: {}\n", e.what());
            rxBuf_.consume(delimPos + kDelim.size());  // 跳过格式错误的头部
            return std::nullopt;
        }

        // body 尚未完全到达，继续读
        if (rxBuf_.size() < delimPos + kDelim.size() + bodyLen)
            return std::nullopt;

        // 消费头部 + 分隔符，提取 body
        rxBuf_.consume(delimPos + kDelim.size());
        std::string body(bodyLen, '\0');
        for (std::size_t i = 0; i < bodyLen; ++i)
            rxBuf_.pop(body[i]);
        return body;
    }

    // ── 工作线程：顺序处理请求，IO 线程只负责读取和取消通知 ──────────────
    void EnqueueWork(std::string body) {
        {
            std::lock_guard lk(queueMutex_);
            workQueue_.push_back(std::move(body));
        }
        workerCv_.notify_one();
    }

    void WorkerLoop() {
        for (;;) {
            std::string body;
            {
                std::unique_lock lk(queueMutex_);
                workerCv_.wait(lk, [this] {
                    return stopWorker_ || !workQueue_.empty();
                });
                if (stopWorker_ && workQueue_.empty())
                    return;
                body = std::move(workQueue_.front());
                workQueue_.pop_front();
            }
            dispatch(body);
        }
    }

    static auto IdKeyFromJson(const nlohmann::json &id) -> std::string {
        if (id.is_number_integer())
            return "i:" + std::to_string(id.template get<long long>());
        if (id.is_string())
            return "s:" + id.template get<std::string>();
        return {};
    }

    static auto IdKeyFromId(const uranus::jsonrpc::Id &id) -> std::string {
        if (std::holds_alternative<int>(id))
            return "i:" + std::to_string(std::get<int>(id));
        if (std::holds_alternative<std::string>(id))
            return "s:" + std::get<std::string>(id);
        return {};
    }

    // 在 IO 线程上快速识别并处理 $/cancelRequest 通知
    bool TryHandleCancel(const std::string &body) {
        if (body.find("$/cancelRequest") == std::string::npos)
            return false;
        nlohmann::json msg;
        try {
            msg = nlohmann::json::parse(body);
        } catch (const std::exception &) {
            return false;
        }
        if (!msg.is_object() || !msg.contains("method") || !msg["method"].is_string()
            || msg["method"].template get<std::string>() != "$/cancelRequest")
            return false;
        if (msg.contains("params") && msg["params"].is_object() && msg["params"].contains("id"))
            infra::common::CancelRequest(IdKeyFromJson(msg["params"]["id"]));
        return true;
    }

    // RAII：请求处理结束时清理取消状态
    struct CancellationGuard {
        bool active{false};
        CancellationGuard() = default;

        ~CancellationGuard() {
            if (active)
                infra::common::EndRequest();
        }
    };

    // ── 分发并处理一条消息（同步；响应写入 txBuf_，由 flushTx() 统一刷出） ──────────
    // RAII 守卫：确保 Request 对象无论正常返回、提前 return 还是异常抛出，都会被归还对象池，
    // 避免早期实现中"抛异常路径下 request_.destroy 被跳过"导致的 object_pool 泄漏。
    struct RequestGuard {
        boost::object_pool<uranus::jsonrpc::Request> &pool;
        uranus::jsonrpc::Request                     *req;

        ~RequestGuard() {
            pool.destroy(req);
        }
    };

    void dispatch(const std::string &body) {
        // 先判断是否为服务端主动请求的响应（无 method，带 id 且包含 result/error）。
        // 此类消息不是 JSON-RPC 请求，不能走 Request::Parse（会因缺少 method 而报错）。
        nlohmann::json raw;
        try {
            raw = nlohmann::json::parse(body);
        } catch (const std::exception &) {
            const uranus::jsonrpc::Id nullId{nullptr};
            sendError(nullId, -32700, "Parse error");
            return;
        }
        if (raw.is_object() && !raw.contains("method") && raw.contains("id")
            && (raw.contains("result") || raw.contains("error"))) {
            handleResponse(raw);
            return;
        }

        auto *const  request = request_.construct();
        RequestGuard guard{request_, request};

        if (!request->Parse(body)) {
            // 解析失败：-32700 ParseError
            // 无法确定 id，按规范返回 null id
            const uranus::jsonrpc::Id nullId{nullptr};
            sendError(nullId, -32700, "Parse error");
            return;
        }

        const auto &method         = request->Method();
        const auto &id             = request->GetId();
        const bool  isNotification = request->IsNotification();

        CancellationGuard cancelGuard;
        if (!isNotification) {
            infra::common::BeginRequest(IdKeyFromId(id));
            cancelGuard.active = true;
        }

        if (traceLevel_ != "off") {
            if (traceLevel_ == "verbose")
                SendTrace(std::string("Received ") + method, body);
            else
                SendTrace(std::string("Received ") + method);
        }

        // ── 生命周期守卫 ──────────────────────────────────────────────────────────

        // 服务端未初始化时只允许 initialize / exit
        if (state_ == State::Uninitialized && method != "initialize" && method != "exit") {
            if (!isNotification) {
                sendError(id, -32002, "Server not initialized");
            }
            return;
        }

        // Running 状态下不允许再次 initialize
        if (state_ == State::Running && method == "initialize") {
            if (!isNotification) {
                sendError(id, -32600, "Invalid request: server already initialized");
            }
            return;
        }

        // shutdown 之后只允许 exit
        if (state_ == State::ShuttingDown && method != "exit") {
            if (!isNotification) {
                sendError(id, -32600, "Invalid request: server is shutting down");
            }
            return;
        }

        // ── 查找并调用处理器 ──────────────────────────────────────────────────────
        // handler 内部会解析/反序列化客户端传入的任意 JSON（字段缺失、类型不符等），
        // 一旦抛出异常需要转换为 JSON-RPC 错误响应，而不是让异常穿透协程导致整个进程崩溃。
        try {
            if (const auto it = handler_.find(method); it != handler_.end()) {
                // 工作进度（$/progress）：
                //  - 若客户端为请求提供了 workDoneToken，直接使用该 token；
                //  - 否则若客户端支持 window.workDoneProgress，主动创建 token。
                bool           withProgress = false;
                nlohmann::json progressToken;
                if (method == "textDocument/diagnostic" || method == "workspace/diagnostic"
                    || method == "textDocument/rangesFormatting" || method == "textDocument/inlineCompletion") {
                    if (request->Params().contains("workDoneToken")) {
                        progressToken = request->Params()["workDoneToken"];
                        withProgress  = true;
                    } else if (clientWorkDoneProgressCreate_) {
                        progressToken = "dot-ls-progress-" + std::to_string(++progressTokenCounter_);
                        sendServerRequest("window/workDoneProgress/create", nlohmann::json{{"token", progressToken}});
                        withProgress = true;
                    }
                }
                if (withProgress) {
                    sendProgress(
                        progressToken,
                        nlohmann::json{{"kind", "begin"}, {"title", "dot-ls: " + method}, {"cancellable", false}});
                }
                auto result = it->second(request->Params());
                if (withProgress)
                    sendProgress(progressToken, nlohmann::json{{"kind", "end"}});
                if (method == "initialized") {
                    if (clientWatchesDynamicRegistration_)
                        RegisterFileWatchers();
                    if (clientConfigurationSupport_)
                        RequestWorkspaceConfiguration();
                    if (clientWorkspaceFoldersSupport_)
                        RequestWorkspaceFolders();
                }
                if (method == "workspace/didChangeConfiguration")
                    RequestRefreshes();
                if (method == "workspace/didChangeWatchedFiles" || method == "workspace/didChangeWorkspaceFolders"
                    || method == "workspace/didCreateFiles" || method == "workspace/didDeleteFiles"
                    || method == "workspace/didRenameFiles")
                    RequestDiagnosticRefresh();

                // initialize 成功后推进状态，并记录客户端是否支持 textDocumentContent
                if (method == "initialize") {
                    const auto &p = request->Params();
                    if (p.contains("capabilities") && p["capabilities"].is_object()) {
                        const auto &caps = p["capabilities"];
                        if (caps.contains("workspace") && caps["workspace"].is_object()
                            && caps["workspace"].contains("textDocumentContent")) {
                            const auto &tdc = caps["workspace"]["textDocumentContent"];
                            if (tdc.is_object() || (tdc.is_boolean() && tdc.get<bool>()))
                                clientTextDocumentContentSupport_ = true;
                        }
                        if (caps.contains("workspace") && caps["workspace"].is_object()
                            && caps["workspace"].contains("didChangeWatchedFiles")
                            && caps["workspace"]["didChangeWatchedFiles"].is_object()
                            && caps["workspace"]["didChangeWatchedFiles"].contains("dynamicRegistration")
                            && caps["workspace"]["didChangeWatchedFiles"]["dynamicRegistration"].is_boolean()) {
                            clientWatchesDynamicRegistration_
                                = caps["workspace"]["didChangeWatchedFiles"]["dynamicRegistration"]
                                      .template get<bool>();
                        }
                        if (caps.contains("workspace") && caps["workspace"].is_object()
                            && caps["workspace"].contains("configuration")
                            && caps["workspace"]["configuration"].is_boolean()) {
                            clientConfigurationSupport_ = caps["workspace"]["configuration"].template get<bool>();
                        }
                        if (caps.contains("workspace") && caps["workspace"].is_object()) {
                            const auto &ws = caps["workspace"];
                            if (ws.contains("workspaceFolders") && ws["workspaceFolders"].is_boolean()) {
                                clientWorkspaceFoldersSupport_ = ws["workspaceFolders"].template get<bool>();
                            }
                            if (ws.contains("applyEdit") && ws["applyEdit"].is_boolean()) {
                                clientApplyEditSupport_ = ws["applyEdit"].template get<bool>();
                            }
                            const auto flag = [&](const char *key) -> bool {
                                return ws.contains(key) && ws[key].is_object() && ws[key].contains("refreshSupport")
                                    && ws[key]["refreshSupport"].is_boolean()
                                    && ws[key]["refreshSupport"].template get<bool>();
                            };
                            clientDiagnosticRefresh_     = flag("diagnostics");
                            clientSemanticTokensRefresh_ = flag("semanticTokens");
                            clientInlayHintRefresh_      = flag("inlayHint");
                            clientCodeLensRefresh_       = flag("codeLens");
                            clientInlineValueRefresh_    = flag("inlineValue");
                            clientFoldingRangeRefresh_   = flag("foldingRange");
                        }
                        if (caps.contains("window") && caps["window"].is_object()
                            && caps["window"].contains("workDoneProgress")
                            && caps["window"]["workDoneProgress"].is_boolean()) {
                            clientWorkDoneProgressCreate_ = caps["window"]["workDoneProgress"].template get<bool>();
                        }
                        if (caps.contains("textDocument") && caps["textDocument"].is_object()) {
                            const auto &td = caps["textDocument"];
                            if (td.contains("diagnostic") && td["diagnostic"].is_object())
                                clientPullDiagnosticsSupport_ = true;
                        }
                    }
                    state_ = State::Running;
                }

                // workspace/executeCommand: 若返回编辑操作则发送 workspace/applyEdit 请求
                // （仅在客户端声明支持 workspace.applyEdit 时发送）
                if (method == "workspace/executeCommand" && !result.is_null() && result.contains("edit")) {
                    if (clientApplyEditSupport_)
                        sendServerRequest("workspace/applyEdit", result);
                    result = nullptr;  // LSP 规范：executeCommand 本身返回 null
                }

                // 若客户端提供 partialResultToken，则将可流式的结果通过 $/progress 分块发送，
                // 最终响应返回空集合（客户端按规范合并部分结果）。
                if (!isNotification) {
                    const nlohmann::json partialParams = request->Params();
                    if (partialParams.is_object() && partialParams.contains("partialResultToken")) {
                        const nlohmann::json token = partialParams["partialResultToken"];
                        if (method == "workspace/symbol" || method == "textDocument/references"
                            || method == "textDocument/documentSymbol") {
                            if (result.is_array()) {
                                sendPartialResultChunks(token, result);
                                result = nlohmann::json::array();
                            }
                        } else if (method == "workspace/diagnostic" && result.is_object() && result.contains("items")
                                   && result["items"].is_array()) {
                            sendPartialResultChunks(token, result["items"]);
                            result["items"] = nlohmann::json::array();
                        }
                    }
                }

                // 仅对有 id 的请求（非通知）发送响应；若处理期间被取消则返回 RequestCancelled
                if (!isNotification) {
                    if (infra::common::IsCanceled()) {
                        sendError(id, -32800, "Request cancelled");
                    } else {
                        auto *const output = response_.construct();
                        output->SetId(id);
                        output->SetResult(result);
                        sendResponse(output);
                        response_.destroy(output);
                    }
                }
            } else if (!isNotification) {
                // 未知方法：-32601 MethodNotFound
                sendError(id, -32601, "Method not found: " + method);
            }

            // 文档变更后推送诊断；若客户端支持 pull diagnostics，则不再重复推送。
            if (!clientPullDiagnosticsSupport_
                && (method == "textDocument/didOpen" || method == "textDocument/didChange"
                    || method == "textDocument/didSave")) {
                const auto diagParams = app_->Diagnose(request->Params());
                if (!diagParams.is_null()) {
                    sendNotification("textDocument/publishDiagnostics", diagParams);
                }
            }

            // LSP 3.18: 文档保存后通知客户端刷新服务端提供的文档内容
            if (method == "textDocument/didSave" && clientTextDocumentContentSupport_) {
                const auto &p = request->Params();
                if (p.contains("textDocument") && p["textDocument"].contains("uri")
                    && p["textDocument"]["uri"].is_string()) {
                    RequestTextDocumentContentRefresh(p["textDocument"]["uri"].template get<std::string>());
                }
            }

            // LSP 3.18: 文件系统事件后通知客户端刷新受影响文档的内容 / folding ranges
            if (method == "workspace/didChangeWatchedFiles" || method == "workspace/didCreateFiles"
                || method == "workspace/didDeleteFiles" || method == "workspace/didRenameFiles") {
                NotifyTextDocumentContentRefreshForFileEvent(method, request->Params());
                RequestFoldingRangeRefresh();
            }
            if (method == "workspace/didChangeWorkspaceFolders")
                RequestFoldingRangeRefresh();

            // 文档关闭后清除该文档的诊断信息（pull diagnostics 客户端自行拉取，无需推送）
            if (!clientPullDiagnosticsSupport_ && method == "textDocument/didClose") {
                const auto &p = request->Params();
                if (p.contains("textDocument") && p["textDocument"].contains("uri")) {
                    sendNotification(
                        "textDocument/publishDiagnostics",
                        nlohmann::json{{"uri", p["textDocument"]["uri"]}, {"diagnostics", nlohmann::json::array()}});
                }
            }
        } catch (const std::exception &e) {
            std::print(stderr, "[dot-ls] handler exception for method '{}': {}\n", method, e.what());
            if (!isNotification) {
                sendError(id, -32603, std::string("Internal error: ") + e.what());
            }
        } catch (...) {
            std::print(stderr, "[dot-ls] unknown exception for method '{}'\n", method);
            if (!isNotification) {
                sendError(id, -32603, "Internal error");
            }
        }
    }

    // ── 成员 ──────────────────────────────────────────────────────────────────────
    boost::asio::io_context          &io_;              // 用于从工作线程投递刷出任务
    StdioStream                       stdin_;           // 标准输入
    StdioStream                       stdout_;          // 标准输出
    infra::common::RingBuffer<char>   rxBuf_{1 << 20};  // 1 MB 接收环形缓冲区
    std::deque<std::string>           txQueue_{};       // 发送消息队列（无容量上限）
    std::mutex                        txMutex_;         // 保护 txQueue_ / flushing_
    bool                              flushing_{false};
    std::thread                       worker_;  // 请求处理工作线程
    std::mutex                        queueMutex_;
    std::condition_variable           workerCv_;
    std::deque<std::string>           workQueue_;
    bool                              stopWorker_{false};
    std::shared_ptr<application::App> app_{std::make_shared<application::App>()};
    std::unordered_map<std::string, std::function<nlohmann::json(const nlohmann::json &)>> handler_{};
    boost::object_pool<uranus::jsonrpc::Request>                                           request_{};
    boost::object_pool<uranus::jsonrpc::Response>                                          response_{};
    State                                                                                  state_{State::Uninitialized};
    int serverRequestId_{0};  // 服务端主动发起请求的 ID 计数器
    std::unordered_map<int, std::function<void(const nlohmann::json &)>> pendingServerRequests_{};
    bool                                                                 clientTextDocumentContentSupport_{false};
    bool                                                                 clientWatchesDynamicRegistration_{false};
    bool                                                                 clientConfigurationSupport_{false};
    bool                                                                 clientWorkspaceFoldersSupport_{false};
    bool                                                                 clientPullDiagnosticsSupport_{false};
    bool                                                                 clientApplyEditSupport_{false};
    bool                                                                 fileWatcherRegistered_{false};
    bool                                                                 clientDiagnosticRefresh_{false};
    bool                                                                 clientSemanticTokensRefresh_{false};
    bool                                                                 clientInlayHintRefresh_{false};
    bool                                                                 clientCodeLensRefresh_{false};
    bool                                                                 clientInlineValueRefresh_{false};
    bool                                                                 clientFoldingRangeRefresh_{false};
    bool                                                                 clientWorkDoneProgressCreate_{false};
    int                                                                  progressTokenCounter_{0};
    std::string                                                          traceLevel_{"off"};
};
}  // namespace interface
