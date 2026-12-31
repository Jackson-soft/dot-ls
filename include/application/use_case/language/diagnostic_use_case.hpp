#pragma once

// 诊断与 Code Action 用例

#include "application/use_case/context.hpp"

namespace application::use_case::language {

class DiagnosticUseCase {
public:
    explicit DiagnosticUseCase(Context &ctx) : ctx_(ctx) {}

    auto Diagnose(const nlohmann::json &params) -> nlohmann::json {
        std::string uri;
        if (params.contains("textDocument") && params["textDocument"].contains("uri")) {
            uri = params["textDocument"]["uri"].get<std::string>();
        }
        if (uri.empty())
            return nullptr;
        const auto *doc = ctx_.document_->Get(uri);
        if (!doc)
            return nullptr;
        auto           diags = ctx_.language_->Diagnostics(doc->text);
        nlohmann::json arr   = nlohmann::json::array();
        for (auto &d : diags)
            arr.push_back(d.Encode());
        return nlohmann::json{{"uri", uri}, {"version", doc->version}, {"diagnostics", arr}};
    }

    auto Diagnostic(const nlohmann::json &params) -> nlohmann::json {
        lsp::DocumentDiagnosticParams input;
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;

        auto it = ctx_.diagnosticCache_.find(input.textDocument.uri);
        if (it != ctx_.diagnosticCache_.end() && !input.previousResultId.empty()
            && it->second.resultId == input.previousResultId) {
            return nlohmann::json{{"kind", "unchanged"}, {"resultId", it->second.resultId}};
        }

        nlohmann::json items = nlohmann::json::array();
        for (auto &d : ctx_.language_->Diagnostics(doc->text))
            items.push_back(d.Encode());
        const std::string resultId               = std::to_string(++ctx_.diagnosticResultCounter_);
        ctx_.diagnosticCache_[input.textDocument.uri] = {resultId, items};
        return nlohmann::json{{"kind", "full"}, {"resultId", resultId}, {"items", items}};
    }

    auto WorkspaceDiagnostic(const nlohmann::json &params) -> nlohmann::json {
        lsp::WorkspaceDiagnosticParams input;
        input.Decode(params);
        std::unordered_map<std::string, std::string> previous;
        for (const auto &p : input.previousResultIds)
            previous[p.uri] = p.value;

        nlohmann::json items = nlohmann::json::array();
        for (const auto &wd : ctx_.CollectWorkspaceDocuments()) {
            const nlohmann::json version = wd.open ? nlohmann::json(wd.version) : nlohmann::json(nullptr);
            auto                 it      = ctx_.diagnosticCache_.find(wd.uri);
            if (it != ctx_.diagnosticCache_.end() && previous.contains(wd.uri) && previous[wd.uri] == it->second.resultId) {
                items.push_back(nlohmann::json{{"uri", wd.uri},
                                               {"version", version},
                                               {"kind", "unchanged"},
                                               {"resultId", it->second.resultId}});
                continue;
            }
            nlohmann::json diags = nlohmann::json::array();
            for (auto &d : ctx_.language_->Diagnostics(wd.text))
                diags.push_back(d.Encode());
            const std::string resultId = std::to_string(++ctx_.diagnosticResultCounter_);
            ctx_.diagnosticCache_[wd.uri]   = {resultId, diags};
            items.push_back(nlohmann::json{{"uri", wd.uri},
                                           {"version", version},
                                           {"kind", "full"},
                                           {"resultId", resultId},
                                           {"items", diags}});
        }
        return nlohmann::json{{"items", items}};
    }

    auto CodeAction(const nlohmann::json &params) -> nlohmann::json {
        lsp::CodeActionParams input;
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();
        auto actions = ctx_.language_->CodeActions(input.textDocument.uri,
                                              doc->text,
                                              input.range,
                                              input.context.only,
                                              ctx_.defaultFormatting_);
        if (ctx_.clientCodeActionLiteralSupport_ || !actions.is_array())
            return actions;
        // 旧客户端不支持 CodeAction literal：降级为可通过 executeCommand 执行的 Command[]
        nlohmann::json commands = nlohmann::json::array();
        for (auto &action : actions) {
            if (!action.is_object())
                continue;
            nlohmann::json cmd;
            cmd["title"]   = action.value("title", std::string{});
            cmd["command"] = "dot-ls.applyEdit";
            if (action.contains("edit"))
                cmd["arguments"] = nlohmann::json::array({action["edit"]});
            commands.push_back(std::move(cmd));
        }
        return commands;
    }

    auto CodeActionResolve(const nlohmann::json &params) -> nlohmann::json {
        return params;  // 动作在生成时已完整填充
    }

private:
    Context &ctx_;
};

}  // namespace application::use_case::language
