#pragma once

// 请求进度（$/progress）与部分结果流式发送

#include "presentation/handler/server_hooks.hpp"

#include <algorithm>
#include <cstddef>
#include <nlohmann/json.hpp>
#include <string>

namespace presentation::handler {

class ProgressHandler {
public:
    struct Token {
        bool           active{false};
        nlohmann::json value;
    };

    explicit ProgressHandler(ServerHooks &hooks) : hooks_(hooks) {}

    // 按需为请求开启 workDoneToken 进度（workDoneToken / window/workDoneProgress/create）
    [[nodiscard]] auto Begin(const std::string &method, const nlohmann::json &params) -> Token {
        Token progress;
        if (method == "textDocument/diagnostic" || method == "workspace/diagnostic"
            || method == "textDocument/rangesFormatting" || method == "textDocument/inlineCompletion") {
            if (params.is_object() && params.contains("workDoneToken")) {
                progress.value  = params["workDoneToken"];
                progress.active = true;
            } else if (hooks_.SupportsWorkDoneProgressCreate()) {
                progress.value = "dot-ls-progress-" + hooks_.NextProgressToken();
                hooks_.sendServerRequest("window/workDoneProgress/create",
                                         nlohmann::json{{"token", progress.value}},
                                         {});
                progress.active = true;
            }
        }
        if (progress.active) {
            hooks_.sendProgress(
                progress.value,
                nlohmann::json{{"kind", "begin"}, {"title", "dot-ls: " + method}, {"cancellable", false}});
        }
        return progress;
    }

    void End(const Token &progress) const {
        if (progress.active)
            hooks_.sendProgress(progress.value, nlohmann::json{{"kind", "end"}});
    }

    // 若请求提供 partialResultToken，则把可流式结果按 $/progress 分块发送，最终结果置空集合
    void StreamPartialResults(const std::string &method, const nlohmann::json &params, nlohmann::json &result) const {
        if (!params.is_object() || !params.contains("partialResultToken"))
            return;
        const nlohmann::json token = params["partialResultToken"];
        if (method == "workspace/symbol" || method == "textDocument/references"
            || method == "textDocument/documentSymbol") {
            if (result.is_array()) {
                SendPartialResultChunks(token, result);
                result = nlohmann::json::array();
            }
        } else if (method == "workspace/diagnostic" && result.is_object() && result.contains("items")
                   && result["items"].is_array()) {
            SendPartialResultChunks(token, result["items"]);
            result["items"] = nlohmann::json::array();
        }
    }

private:
    void SendPartialResultChunks(const nlohmann::json &token, const nlohmann::json &array) const {
        constexpr std::size_t kChunkSize = 100;
        for (std::size_t i = 0; i < array.size(); i += kChunkSize) {
            nlohmann::json    chunk = nlohmann::json::array();
            const std::size_t end   = std::min(i + kChunkSize, array.size());
            for (std::size_t j = i; j < end; ++j)
                chunk.push_back(array[j]);
            hooks_.sendProgress(token, chunk);
        }
    }

    ServerHooks &hooks_;
};

}  // namespace presentation::handler
