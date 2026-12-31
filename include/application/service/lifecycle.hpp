#pragma once

#include "application/service/position_encoding_state.hpp"
#include "application/service/server_info.hpp"
#include "domain/value_object/parser_types.hpp"
#include "protocol/lsp/lifecycle.hpp"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>

// 生命周期相关服务
namespace application::service {
class Lifecycle {
public:
    explicit Lifecycle(std::shared_ptr<PositionEncodingState> positionEncoding
                       = std::make_shared<PositionEncodingState>())
        : positionEncoding_(std::move(positionEncoding)) {}

    ~Lifecycle() = default;

    auto Initialize(const lsp::InitializeParams &param) -> lsp::InitializeResult {
        lsp::InitializeResult result;
        result.serverInfo.name    = std::string(ServerName);
        result.serverInfo.version = std::string(ServerVersion);

        // LSP 3.17: 位置编码协商（从客户端提供的 positionEncodings 中选一个）
        std::string chosen = "utf-16";
        const auto &encs   = param.capabilities.positionEncodings;
        if (!encs.empty()) {
            const auto has = [&](const char *e) {
                return std::find(encs.begin(), encs.end(), e) != encs.end();
            };
            if (has("utf-16"))
                chosen = "utf-16";
            else if (has("utf-8"))
                chosen = "utf-8";
            else if (has("utf-32"))
                chosen = "utf-32";
        }
        result.capabilities.positionEncoding = chosen;
        if (chosen == "utf-8")
            positionEncoding_->Set(domain::value_object::PositionEncoding::Utf8);
        else if (chosen == "utf-32")
            positionEncoding_->Set(domain::value_object::PositionEncoding::Utf32);
        else
            positionEncoding_->Set(domain::value_object::PositionEncoding::Utf16);

        // 启用文档同步（Incremental 模式，减少大文件下每次编辑的传输/处理开销；save 时附带文本）
        result.capabilities.textDocumentSync.openClose         = true;
        result.capabilities.textDocumentSync.change            = lsp::TextDocumentSyncKind::Incremental;
        result.capabilities.textDocumentSync.save              = true;
        result.capabilities.textDocumentSync.saveIncludeText   = true;
        result.capabilities.textDocumentSync.willSave          = true;
        result.capabilities.textDocumentSync.willSaveWaitUntil = true;

        // 启用代码补全
        result.capabilities.completionProvider.resolveProvider     = true;
        result.capabilities.completionProvider.labelDetailsSupport = true;
        result.capabilities.completionProvider.triggerCharacters   = {".", "[", "="};

        // 启用 Hover
        result.capabilities.hoverProvider = true;

        // 启用 Definition / Declaration / TypeDefinition / Implementation
        result.capabilities.definitionProvider     = true;
        result.capabilities.declarationProvider    = true;
        result.capabilities.typeDefinitionProvider = true;
        result.capabilities.implementationProvider = true;

        // 启用 Document Highlight
        result.capabilities.documentHighlightProvider = true;

        // 启用 References
        result.capabilities.referencesProvider = true;

        // 启用格式化
        result.capabilities.documentFormattingProvider      = true;
        result.capabilities.documentRangeFormattingProvider = true;
        // LSP 3.18: 支持一次格式化多个区间（textDocument/rangesFormatting）
        result.capabilities.documentRangeFormattingRangesSupport    = true;
        result.capabilities.documentRangeFormattingWorkDoneProgress = true;

        // 启用文档符号
        result.capabilities.documentSymbolProvider = true;

        // 启用重命名
        result.capabilities.renameProvider        = true;
        result.capabilities.renamePrepareProvider = true;

        // 启用折叠范围
        result.capabilities.foldingRangeProvider = true;

        // 启用选区扩展
        result.capabilities.selectionRangeProvider = true;

        // 启用 Semantic Tokens（full + range + delta）
        result.capabilities.semanticTokensProvider.legend.tokenTypes = domain::value_object::TokenTypeNames();
        result.capabilities.semanticTokensProvider.full              = true;
        result.capabilities.semanticTokensProvider.fullDelta         = true;
        result.capabilities.semanticTokensProvider.range             = true;

        // 启用 Code Action
        result.capabilities.codeActionProvider        = true;
        result.capabilities.codeActionKinds           = {"quickfix", "source"};
        result.capabilities.codeActionResolveProvider = true;

        // 启用 Workspace Symbol
        result.capabilities.workspaceSymbolProvider = true;

        // 启用 Code Lens
        result.capabilities.codeLensProvider        = true;
        result.capabilities.codeLensResolveProvider = true;

        // 启用 Document Link
        result.capabilities.documentLinkProvider        = true;
        result.capabilities.documentLinkResolveProvider = true;

        // 启用 Inlay Hint
        result.capabilities.inlayHintProvider        = true;
        result.capabilities.inlayHintResolveProvider = true;

        // 启用输入时格式化（输入 } 或换行时）
        result.capabilities.documentOnTypeFormattingProvider.firstTriggerCharacter = "}";
        result.capabilities.documentOnTypeFormattingProvider.moreTriggerCharacter  = {"\n"};

        // 启用服务端命令执行
        result.capabilities.executeCommandProvider.commands = {
            "dot-ls.formatDocument",
            "dot-ls.validate",
            "dot-ls.applyEdit",
        };

        // 启用 Signature Help（属性值上下文：= 触发，[ 重触发）
        result.capabilities.signatureHelpProvider.triggerCharacters   = {"="};
        result.capabilities.signatureHelpProvider.retriggerCharacters = {"[", ","};

        // 启用联动编辑（同名标识符同步修改）
        result.capabilities.linkedEditingRangeProvider = true;

        // 启用 Document Color（color/fillcolor/bgcolor/fontcolor 等取值的颜色选择器）
        result.capabilities.colorProvider = true;

        // LSP 3.18: Inline Completion（行内/ghost text 补全）
        result.capabilities.inlineCompletionProvider         = true;
        result.capabilities.inlineCompletionWorkDoneProgress = true;

        // LSP 3.18: Workspace Text Document Content（服务端为客户端提供文档内容）
        result.capabilities.textDocumentContent.schemes = {"file", "untitled"};

        // LSP 3.16/3.17: Call/Type Hierarchy、Inline Value、Moniker
        result.capabilities.callHierarchyProvider = true;
        result.capabilities.typeHierarchyProvider = true;
        result.capabilities.inlineValueProvider   = true;
        result.capabilities.monikerProvider       = true;

        // LSP 3.17: Pull Diagnostics
        result.capabilities.diagnosticProvider.identifier            = "dot-ls";
        result.capabilities.diagnosticProvider.interFileDependencies = false;
        result.capabilities.diagnosticProvider.workspaceDiagnostics  = true;
        result.capabilities.diagnosticProvider.workDoneProgress      = true;

        // Workspace folders / file operations
        result.capabilities.workspace.workspaceFolders.supported           = true;
        result.capabilities.workspace.workspaceFolders.changeNotifications = true;
        {
            lsp::FileOperationFilter filter;
            filter.scheme                                                   = "file";
            filter.pattern.glob                                             = "**/*.dot";
            filter.pattern.matches                                          = "file";
            result.capabilities.workspace.fileOperations.willCreate.filters = {filter};
            result.capabilities.workspace.fileOperations.didCreate.filters  = {filter};
            result.capabilities.workspace.fileOperations.willRename.filters = {filter};
            result.capabilities.workspace.fileOperations.didRename.filters  = {filter};
            result.capabilities.workspace.fileOperations.willDelete.filters = {filter};
            result.capabilities.workspace.fileOperations.didDelete.filters  = {filter};
        }

        return result;
    }

private:
    std::shared_ptr<PositionEncodingState> positionEncoding_;
};
}  // namespace application::service
