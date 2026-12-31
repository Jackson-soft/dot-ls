#pragma once

// 语言特性类方法注册（补全、导航、诊断、格式化、语义等）

#include "application/app.hpp"
#include "presentation/handler/server_hooks.hpp"
#include "presentation/router/message_router.hpp"

#include <memory>
#include <nlohmann/json.hpp>
#include <string>

namespace presentation::handler {

class LanguageHandler {
public:
    LanguageHandler(MessageRouter &router, std::shared_ptr<application::App> app, ServerHooks &hooks) : hooks_(hooks) {
        router.Register("textDocument/completion", [app](const nlohmann::json &params) {
            return app->Completion(params);
        });
        router.Register("completionItem/resolve", [app](const nlohmann::json &params) {
            return app->Resolve(params);
        });
        router.Register("textDocument/hover", [app](const nlohmann::json &params) {
            return app->Hover(params);
        });
        router.Register("textDocument/definition", [app](const nlohmann::json &params) {
            return app->Definition(params);
        });
        router.Register("textDocument/declaration", [app](const nlohmann::json &params) {
            return app->Declaration(params);
        });
        router.Register("textDocument/typeDefinition", [app](const nlohmann::json &params) {
            return app->TypeDefinition(params);
        });
        router.Register("textDocument/implementation", [app](const nlohmann::json &params) {
            return app->Implementation(params);
        });
        router.Register("textDocument/references", [app](const nlohmann::json &params) {
            return app->References(params);
        });
        router.Register("textDocument/documentHighlight", [app](const nlohmann::json &params) {
            return app->DocumentHighlight(params);
        });
        router.Register("textDocument/semanticTokens/full", [app](const nlohmann::json &params) {
            return app->SemanticTokensFull(params);
        });
        router.Register("textDocument/semanticTokens/range", [app](const nlohmann::json &params) {
            return app->SemanticTokensRange(params);
        });
        router.Register("textDocument/semanticTokens/full/delta", [app](const nlohmann::json &params) {
            return app->SemanticTokensDelta(params);
        });
        router.Register("textDocument/codeAction", [app](const nlohmann::json &params) {
            return app->CodeAction(params);
        });
        router.Register("codeAction/resolve", [app](const nlohmann::json &params) {
            return app->CodeActionResolve(params);
        });
        router.Register("textDocument/formatting", [app](const nlohmann::json &params) {
            return app->Formatting(params);
        });
        router.Register("textDocument/rangeFormatting", [app](const nlohmann::json &params) {
            return app->RangeFormatting(params);
        });
        router.Register("textDocument/onTypeFormatting", [app](const nlohmann::json &params) {
            return app->OnTypeFormatting(params);
        });
        router.Register("textDocument/rangesFormatting", [app](const nlohmann::json &params) {
            return app->RangesFormatting(params);
        });
        router.Register("textDocument/documentSymbol", [app](const nlohmann::json &params) {
            return app->DocumentSymbol(params);
        });
        router.Register("textDocument/rename", [app](const nlohmann::json &params) {
            return app->Rename(params);
        });
        router.Register("textDocument/prepareRename", [app](const nlohmann::json &params) {
            return app->PrepareRename(params);
        });
        router.Register("textDocument/foldingRange", [app](const nlohmann::json &params) {
            return app->FoldingRange(params);
        });
        router.Register("textDocument/selectionRange", [app](const nlohmann::json &params) {
            return app->SelectionRange(params);
        });
        router.Register("textDocument/inlayHint", [app](const nlohmann::json &params) {
            return app->InlayHint(params);
        });
        router.Register("inlayHint/resolve", [app](const nlohmann::json &params) {
            return app->InlayHintResolve(params);
        });
        router.Register("textDocument/codeLens", [app](const nlohmann::json &params) {
            return app->CodeLens(params);
        });
        router.Register("codeLens/resolve", [app](const nlohmann::json &params) {
            return app->CodeLensResolve(params);
        });
        router.Register("textDocument/documentLink", [app](const nlohmann::json &params) {
            return app->DocumentLink(params);
        });
        router.Register("documentLink/resolve", [app](const nlohmann::json &params) {
            return app->DocumentLinkResolve(params);
        });
        router.Register("workspace/symbol", [app](const nlohmann::json &params) {
            return app->WorkspaceSymbol(params);
        });
        router.Register("workspaceSymbol/resolve", [app](const nlohmann::json &params) {
            return app->WorkspaceSymbolResolve(params);
        });
        router.Register("workspace/executeCommand", [app](const nlohmann::json &params) {
            return app->ExecuteCommand(params);
        });
        router.Register("textDocument/signatureHelp", [app](const nlohmann::json &params) {
            return app->SignatureHelp(params);
        });
        router.Register("textDocument/linkedEditingRange", [app](const nlohmann::json &params) {
            return app->LinkedEditingRange(params);
        });
        router.Register("textDocument/documentColor", [app](const nlohmann::json &params) {
            return app->DocumentColor(params);
        });
        router.Register("textDocument/colorPresentation", [app](const nlohmann::json &params) {
            return app->ColorPresentation(params);
        });
        router.Register("textDocument/inlineCompletion", [app](const nlohmann::json &params) {
            return app->InlineCompletion(params);
        });
        router.Register("textDocument/inlineValue", [app](const nlohmann::json &params) {
            return app->InlineValue(params);
        });
        router.Register("textDocument/moniker", [app](const nlohmann::json &params) {
            return app->Moniker(params);
        });
        router.Register("textDocument/prepareCallHierarchy", [app](const nlohmann::json &params) {
            return app->PrepareCallHierarchy(params);
        });
        router.Register("callHierarchy/incomingCalls", [app](const nlohmann::json &params) {
            return app->CallHierarchyIncomingCalls(params);
        });
        router.Register("callHierarchy/outgoingCalls", [app](const nlohmann::json &params) {
            return app->CallHierarchyOutgoingCalls(params);
        });
        router.Register("textDocument/prepareTypeHierarchy", [app](const nlohmann::json &params) {
            return app->PrepareTypeHierarchy(params);
        });
        router.Register("typeHierarchy/supertypes", [app](const nlohmann::json &params) {
            return app->TypeHierarchySupertypes(params);
        });
        router.Register("typeHierarchy/subtypes", [app](const nlohmann::json &params) {
            return app->TypeHierarchySubtypes(params);
        });
        router.Register("textDocument/diagnostic", [app](const nlohmann::json &params) {
            return app->Diagnostic(params);
        });
        router.Register("workspace/diagnostic", [app](const nlohmann::json &params) {
            return app->WorkspaceDiagnostic(params);
        });
    }

    // workspace/executeCommand 若返回编辑操作，改为发 workspace/applyEdit 服务端请求
    void PostProcessResult(const std::string &method, nlohmann::json &result) const {
        if (method == "workspace/executeCommand" && !result.is_null() && result.contains("edit")) {
            if (hooks_.SupportsApplyEdit())
                hooks_.sendServerRequest("workspace/applyEdit", result, {});
            result = nullptr;  // LSP 规范：executeCommand 本身返回 null
        }
    }

private:
    ServerHooks &hooks_;
};

}  // namespace presentation::handler
