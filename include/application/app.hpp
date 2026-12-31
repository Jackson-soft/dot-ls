#pragma once

// 应用模块：对外暴露 LSP 请求入口，具体处理委托给 application/use_case 下的用例。

#include "application/use_case/context.hpp"
#include "application/use_case/document/document_use_case.hpp"
#include "application/use_case/language/completion_use_case.hpp"
#include "application/use_case/language/diagnostic_use_case.hpp"
#include "application/use_case/language/formatting_use_case.hpp"
#include "application/use_case/language/navigation_use_case.hpp"
#include "application/use_case/language/semantic_use_case.hpp"
#include "application/use_case/lifecycle/initialize_use_case.hpp"
#include "application/use_case/workspace/workspace_use_case.hpp"

#include <memory>
#include <nlohmann/json.hpp>

namespace application {

class App : public std::enable_shared_from_this<application::App> {
public:
    explicit App(use_case::Context ctx) : ctx_(std::move(ctx)) {}

    App(const App &)            = delete;
    App &operator=(const App &) = delete;
    App(App &&)                 = delete;
    App &operator=(App &&)      = delete;

    ~App() = default;

    auto Initialize(const nlohmann::json &params) -> nlohmann::json {
        return initializeUseCase_.Initialize(params);
    }

    auto Initialized(const nlohmann::json & /*params*/) -> nlohmann::json {
        return nlohmann::json::object();
    }

    auto Capabilities() const -> const lsp::ClientCapabilities & {
        return ctx_.clientCapabilities_;
    }

    auto DidOpen(const nlohmann::json &params) -> nlohmann::json {
        return documentUseCase_.DidOpen(params);
    }

    auto DidSave(const nlohmann::json &params) -> nlohmann::json {
        return documentUseCase_.DidSave(params);
    }

    auto DidChange(const nlohmann::json &params) -> nlohmann::json {
        return documentUseCase_.DidChange(params);
    }

    auto DidClose(const nlohmann::json &params) -> nlohmann::json {
        return documentUseCase_.DidClose(params);
    }

    auto Rename(const nlohmann::json &params) -> nlohmann::json {
        return navigationUseCase_.Rename(params);
    }

    auto PrepareRename(const nlohmann::json &params) -> nlohmann::json {
        return navigationUseCase_.PrepareRename(params);
    }

    auto DocumentSymbol(const nlohmann::json &params) -> nlohmann::json {
        return navigationUseCase_.DocumentSymbol(params);
    }

    auto FoldingRange(const nlohmann::json &params) -> nlohmann::json {
        return navigationUseCase_.FoldingRange(params);
    }

    auto SelectionRange(const nlohmann::json &params) -> nlohmann::json {
        return navigationUseCase_.SelectionRange(params);
    }

    auto Hover(const nlohmann::json &params) -> nlohmann::json {
        return navigationUseCase_.Hover(params);
    }

    auto Definition(const nlohmann::json &params) -> nlohmann::json {
        return navigationUseCase_.Definition(params);
    }

    auto TypeDefinition(const nlohmann::json &params) -> nlohmann::json {
        return navigationUseCase_.TypeDefinition(params);
    }

    auto Implementation(const nlohmann::json &params) -> nlohmann::json {
        return navigationUseCase_.Implementation(params);
    }

    auto Declaration(const nlohmann::json &params) -> nlohmann::json {
        return navigationUseCase_.Declaration(params);
    }

    auto DocumentHighlight(const nlohmann::json &params) -> nlohmann::json {
        return navigationUseCase_.DocumentHighlight(params);
    }

    auto References(const nlohmann::json &params) -> nlohmann::json {
        return navigationUseCase_.References(params);
    }

    auto SemanticTokensFull(const nlohmann::json &params) -> nlohmann::json {
        return semanticUseCase_.SemanticTokensFull(params);
    }

    auto SemanticTokensDelta(const nlohmann::json &params) -> nlohmann::json {
        return semanticUseCase_.SemanticTokensDelta(params);
    }

    auto Diagnose(const nlohmann::json &params) -> nlohmann::json {
        return diagnosticUseCase_.Diagnose(params);
    }

    auto Completion(const nlohmann::json &params) -> nlohmann::json {
        return completionUseCase_.Completion(params);
    }

    auto Resolve(const nlohmann::json &params) -> nlohmann::json {
        return completionUseCase_.Resolve(params);
    }

    auto InlayHint(const nlohmann::json &params) -> nlohmann::json {
        return semanticUseCase_.InlayHint(params);
    }

    auto InlayHintResolve(const nlohmann::json &params) -> nlohmann::json {
        return semanticUseCase_.InlayHintResolve(params);
    }

    auto CodeLens(const nlohmann::json &params) -> nlohmann::json {
        return semanticUseCase_.CodeLens(params);
    }

    auto CodeLensResolve(const nlohmann::json &params) -> nlohmann::json {
        return semanticUseCase_.CodeLensResolve(params);
    }

    auto DocumentLink(const nlohmann::json &params) -> nlohmann::json {
        return semanticUseCase_.DocumentLink(params);
    }

    auto DocumentLinkResolve(const nlohmann::json &params) -> nlohmann::json {
        return semanticUseCase_.DocumentLinkResolve(params);
    }

    auto OnTypeFormatting(const nlohmann::json &params) -> nlohmann::json {
        return formattingUseCase_.OnTypeFormatting(params);
    }

    auto ExecuteCommand(const nlohmann::json &params) -> nlohmann::json {
        return formattingUseCase_.ExecuteCommand(params);
    }

    auto CodeAction(const nlohmann::json &params) -> nlohmann::json {
        return diagnosticUseCase_.CodeAction(params);
    }

    auto CodeActionResolve(const nlohmann::json &params) -> nlohmann::json {
        return diagnosticUseCase_.CodeActionResolve(params);
    }

    auto SemanticTokensRange(const nlohmann::json &params) -> nlohmann::json {
        return semanticUseCase_.SemanticTokensRange(params);
    }

    auto WorkspaceSymbol(const nlohmann::json &params) -> nlohmann::json {
        return workspaceUseCase_.WorkspaceSymbol(params);
    }

    auto Formatting(const nlohmann::json &params) -> nlohmann::json {
        return formattingUseCase_.Formatting(params);
    }

    auto RangeFormatting(const nlohmann::json &params) -> nlohmann::json {
        return formattingUseCase_.RangeFormatting(params);
    }

    auto SignatureHelp(const nlohmann::json &params) -> nlohmann::json {
        return completionUseCase_.SignatureHelp(params);
    }

    auto LinkedEditingRange(const nlohmann::json &params) -> nlohmann::json {
        return navigationUseCase_.LinkedEditingRange(params);
    }

    auto DocumentColor(const nlohmann::json &params) -> nlohmann::json {
        return semanticUseCase_.DocumentColor(params);
    }

    auto ColorPresentation(const nlohmann::json &params) -> nlohmann::json {
        return semanticUseCase_.ColorPresentation(params);
    }

    auto InlineCompletion(const nlohmann::json &params) -> nlohmann::json {
        return completionUseCase_.InlineCompletion(params);
    }

    auto RangesFormatting(const nlohmann::json &params) -> nlohmann::json {
        return formattingUseCase_.RangesFormatting(params);
    }

    auto TextDocumentContent(const nlohmann::json &params) -> nlohmann::json {
        return documentUseCase_.TextDocumentContent(params);
    }

    auto InlineValue(const nlohmann::json &params) -> nlohmann::json {
        return semanticUseCase_.InlineValue(params);
    }

    auto Moniker(const nlohmann::json &params) -> nlohmann::json {
        return navigationUseCase_.Moniker(params);
    }

    auto PrepareCallHierarchy(const nlohmann::json &params) -> nlohmann::json {
        return navigationUseCase_.PrepareCallHierarchy(params);
    }

    auto CallHierarchyIncomingCalls(const nlohmann::json &params) -> nlohmann::json {
        return navigationUseCase_.CallHierarchyIncomingCalls(params);
    }

    auto CallHierarchyOutgoingCalls(const nlohmann::json &params) -> nlohmann::json {
        return navigationUseCase_.CallHierarchyOutgoingCalls(params);
    }

    auto PrepareTypeHierarchy(const nlohmann::json &params) -> nlohmann::json {
        return navigationUseCase_.PrepareTypeHierarchy(params);
    }

    auto TypeHierarchySupertypes(const nlohmann::json &params) -> nlohmann::json {
        return navigationUseCase_.TypeHierarchySupertypes(params);
    }

    auto TypeHierarchySubtypes(const nlohmann::json &params) -> nlohmann::json {
        return navigationUseCase_.TypeHierarchySubtypes(params);
    }

    auto WorkspaceSymbolResolve(const nlohmann::json &params) -> nlohmann::json {
        return workspaceUseCase_.WorkspaceSymbolResolve(params);
    }

    auto Diagnostic(const nlohmann::json &params) -> nlohmann::json {
        return diagnosticUseCase_.Diagnostic(params);
    }

    auto WorkspaceDiagnostic(const nlohmann::json &params) -> nlohmann::json {
        return diagnosticUseCase_.WorkspaceDiagnostic(params);
    }

    auto DidRenameFiles(const nlohmann::json &params) -> nlohmann::json {
        return workspaceUseCase_.DidRenameFiles(params);
    }

    auto DidDeleteFiles(const nlohmann::json &params) -> nlohmann::json {
        return workspaceUseCase_.DidDeleteFiles(params);
    }

    auto DidCreateFiles(const nlohmann::json &params) -> nlohmann::json {
        return workspaceUseCase_.DidCreateFiles(params);
    }

    auto WillCreateFiles(const nlohmann::json &params) -> nlohmann::json {
        return workspaceUseCase_.WillCreateFiles(params);
    }

    auto WillDeleteFiles(const nlohmann::json &params) -> nlohmann::json {
        return workspaceUseCase_.WillDeleteFiles(params);
    }

    auto DidChangeWatchedFiles(const nlohmann::json &params) -> nlohmann::json {
        return workspaceUseCase_.DidChangeWatchedFiles(params);
    }

    auto DidChangeWorkspaceFolders(const nlohmann::json &params) -> nlohmann::json {
        return workspaceUseCase_.DidChangeWorkspaceFolders(params);
    }

    auto SetWorkspaceFolders(const nlohmann::json &params) -> nlohmann::json {
        return workspaceUseCase_.SetWorkspaceFolders(params);
    }

    auto WillSave(const nlohmann::json &params) -> nlohmann::json {
        return documentUseCase_.WillSave(params);
    }

    auto WillSaveWaitUntil(const nlohmann::json &params) -> nlohmann::json {
        return documentUseCase_.WillSaveWaitUntil(params);
    }

    auto WillRenameFiles(const nlohmann::json &params) -> nlohmann::json {
        return workspaceUseCase_.WillRenameFiles(params);
    }

    auto ApplySettings(const nlohmann::json &params) -> nlohmann::json {
        return workspaceUseCase_.ApplySettings(params);
    }

    auto DidChangeConfiguration(const nlohmann::json &params) -> nlohmann::json {
        return workspaceUseCase_.DidChangeConfiguration(params);
    }

private:
    use_case::Context                      ctx_;
    use_case::lifecycle::InitializeUseCase initializeUseCase_{ctx_};
    use_case::document::DocumentUseCase    documentUseCase_{ctx_};
    use_case::workspace::WorkspaceUseCase  workspaceUseCase_{ctx_};
    use_case::language::CompletionUseCase  completionUseCase_{ctx_};
    use_case::language::NavigationUseCase  navigationUseCase_{ctx_};
    use_case::language::FormattingUseCase  formattingUseCase_{ctx_};
    use_case::language::SemanticUseCase    semanticUseCase_{ctx_};
    use_case::language::DiagnosticUseCase  diagnosticUseCase_{ctx_};
};

}  // namespace application
