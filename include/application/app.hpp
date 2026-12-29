#pragma once

// 应用模块

#include "domain/entity/document.hpp"
#include "domain/service/language.hpp"
#include "domain/service/lifecycle.hpp"
#include "infra/common/uri.hpp"
#include "infra/formatter/dot_formatter.hpp"
#include "protocol/lsp/basic.hpp"
#include "protocol/lsp/language.hpp"
#include "protocol/lsp/workspace.hpp"

#include <algorithm>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <nlohmann/json.hpp>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

namespace application {
class App : public std::enable_shared_from_this<application::App> {
public:
    App() {
        workspaceThread_ = std::thread([this] {
            IndexWorker();
        });
    }

    ~App() {
        {
            std::lock_guard lk(bgMutex_);
            bgStop_    = true;
            bgPending_ = false;
        }
        bgCv_.notify_all();
        if (workspaceThread_.joinable())
            workspaceThread_.join();
    }

    auto Initialize(const nlohmann::json &params) -> nlohmann::json {
        auto input = lsp::InitializeParams();
        input.Decode(params);
        clientHierarchicalSymbols_            = input.capabilities.hierarchicalDocumentSymbolSupport;
        clientCompletionSnippetSupport_       = input.capabilities.completionSnippetSupport;
        clientCodeActionLiteralSupport_       = input.capabilities.codeActionLiteralSupport;
        clientWorkspaceSymbolResolveLocation_ = input.capabilities.workspaceSymbolResolveLocationSupport;
        clientHoverMarkupKind_                = "markdown";
        for (const auto &fmt : input.capabilities.hoverContentFormats) {
            if (fmt == "markdown" || fmt == "plaintext") {
                clientHoverMarkupKind_ = fmt;
                break;
            }
        }
        WaitForWorkspaceIndexReady();
        {
            std::lock_guard lk(workspaceMutex_);
            workspaceFolders_.clear();
            for (const auto &folder : input.workspaceFolders)
                workspaceFolders_.push_back(folder);
            if (workspaceFolders_.empty() && !input.rootUri.empty()) {
                lsp::WorkspaceFolder folder;
                folder.uri = input.rootUri;
                workspaceFolders_.push_back(std::move(folder));
            } else if (workspaceFolders_.empty() && !input.rootPath.empty()) {
                // 兼容旧客户端：没有 workspaceFolders / rootUri 时退回 rootPath
                std::error_code ec;
                const auto      abs = std::filesystem::absolute(input.rootPath, ec);
                if (!ec) {
                    lsp::WorkspaceFolder folder;
                    folder.uri = infra::common::PathToFileUri(abs.lexically_normal());
                    workspaceFolders_.push_back(std::move(folder));
                }
            }
        }
        // 工作区文件索引进后台线程扫描，避免 initialize / 配置变更阻塞请求线程
        RequestWorkspaceIndexRefresh();
        return lifecycle_->Initialize(input).Encode();
    }

    auto Initialized(const nlohmann::json & /*params*/) -> nlohmann::json {
        return nlohmann::json::object();
    }

    auto DidOpen(const nlohmann::json &params) -> nlohmann::json {
        auto input = lsp::DidOpenTextDocumentParams();
        input.Decode(params);
        auto result = document_->DidOpen(input).Encode();
        EraseDocumentCaches(input.textDocument.uri);
        return result;
    }

    auto DidSave(const nlohmann::json &params) -> nlohmann::json {
        auto input = lsp::DidSaveTextDocumentParams();
        input.Decode(params);
        auto result = document_->DidSave(input).Encode();
        diagnosticCache_.erase(input.textDocument.uri);
        WaitForWorkspaceIndexReady();
        {
            std::lock_guard lk(workspaceMutex_);
            if (IsInWorkspace(input.textDocument.uri)) {
                if (const auto *doc = document_->Get(input.textDocument.uri)) {
                    workspaceFiles_[input.textDocument.uri] = doc->text;
                    if (const auto path = infra::common::FileUriToPath(input.textDocument.uri))
                        UpdateWorkspaceFileMeta(input.textDocument.uri, *path);
                }
            }
        }
        return result;
    }

    auto DidChange(const nlohmann::json &params) -> nlohmann::json {
        auto input = lsp::DidChangeTextDocumentParams();
        input.Decode(params);
        auto result = document_->DidChange(input).Encode();
        // 文档内容变化后旧诊断结果失效，避免 pull diagnostics 凭 previousResultId
        // 命中旧缓存而错误返回 unchanged。
        diagnosticCache_.erase(input.textDocument.uri);
        return result;
    }

    auto DidClose(const nlohmann::json &params) -> nlohmann::json {
        auto input = lsp::DidCloseTextDocumentParams();
        input.Decode(params);
        auto result = document_->DidClose(input).Encode();
        EraseDocumentCaches(input.textDocument.uri);
        WaitForWorkspaceIndexReady();
        {
            std::lock_guard lk(workspaceMutex_);
            if (IsInWorkspace(input.textDocument.uri))
                RefreshDiskFile(input.textDocument.uri);
            else
                EraseWorkspaceFile(input.textDocument.uri);
        }
        return result;
    }

    auto Rename(const nlohmann::json &params) -> nlohmann::json {
        lsp::RenameParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;
        auto name = language_->IdentifierAtPos(static_cast<uint32_t>(input.position.line),
                                               static_cast<uint32_t>(input.position.character),
                                               doc->text);
        if (!name)
            return nullptr;
        lsp::WorkspaceEdit edit;
        for (const auto &wd : CollectWorkspaceDocuments()) {
            auto edits = language_->RenameByName(*name, input.newName, wd.text);
            if (!edits.empty())
                edit.changes[wd.uri] = std::move(edits);
        }
        return edit.Encode();
    }

    // textDocument/prepareRename
    auto PrepareRename(const nlohmann::json &params) -> nlohmann::json {
        lsp::PrepareRenameParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;
        auto result = language_->PrepareRename(static_cast<uint32_t>(input.position.line),
                                               static_cast<uint32_t>(input.position.character),
                                               doc->text);
        if (!result)
            return nullptr;
        // 返回 { range, placeholder }
        return nlohmann::json{{"range", result->first.Encode()}, {"placeholder", result->second}};
    }

    // textDocument/documentSymbol
    auto DocumentSymbol(const nlohmann::json &params) -> nlohmann::json {
        lsp::DocumentSymbolParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();
        auto           syms = language_->DocumentSymbols(doc->text);
        nlohmann::json arr  = nlohmann::json::array();
        if (clientHierarchicalSymbols_) {
            for (auto &sym : syms)
                arr.push_back(sym.Encode());
        } else {
            // 客户端不支持分层 DocumentSymbol 时退回扁平 SymbolInformation[]
            flattenSymbols(syms, input.textDocument.uri, "", arr);
        }
        return arr;
    }

    // textDocument/foldingRange
    auto FoldingRange(const nlohmann::json &params) -> nlohmann::json {
        lsp::FoldingRangeParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();
        auto           ranges = language_->FoldingRanges(doc->text);
        nlohmann::json arr    = nlohmann::json::array();
        for (auto &r : ranges)
            arr.push_back(r.Encode());
        return arr;
    }

    // textDocument/selectionRange
    auto SelectionRange(const nlohmann::json &params) -> nlohmann::json {
        lsp::SelectionRangeParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();
        auto           ranges = language_->SelectionRanges(input.positions, doc->text);
        nlohmann::json arr    = nlohmann::json::array();
        for (auto &r : ranges)
            arr.push_back(r.Encode());
        return arr;
    }

    auto Hover(const nlohmann::json &params) -> nlohmann::json {
        lsp::HoverParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;
        return language_
            ->Hover(static_cast<uint32_t>(input.position.line),
                    static_cast<uint32_t>(input.position.character),
                    doc->text,
                    clientHoverMarkupKind_)
            .Encode();
    }

    auto Definition(const nlohmann::json &params) -> nlohmann::json {
        lsp::DefinitionParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;
        auto locs = language_->Definition(static_cast<uint32_t>(input.position.line),
                                          static_cast<uint32_t>(input.position.character),
                                          input.textDocument.uri,
                                          doc->text);
        if (locs.empty())
            return nullptr;
        nlohmann::json arr = nlohmann::json::array();
        for (auto &loc : locs)
            arr.push_back(loc.Encode());
        return arr;
    }

    auto TypeDefinition(const nlohmann::json &params) -> nlohmann::json {
        return Definition(params);
    }

    auto Implementation(const nlohmann::json &params) -> nlohmann::json {
        return Definition(params);
    }

    auto Declaration(const nlohmann::json &params) -> nlohmann::json {
        return Definition(params);
    }

    auto DocumentHighlight(const nlohmann::json &params) -> nlohmann::json {
        lsp::DocumentHighlightParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;
        auto           hls = language_->DocumentHighlight(static_cast<uint32_t>(input.position.line),
                                                static_cast<uint32_t>(input.position.character),
                                                doc->text);
        nlohmann::json arr = nlohmann::json::array();
        for (auto &hl : hls)
            arr.push_back(hl.Encode());
        return arr;
    }

    // textDocument/references：返回跨文档的 Location[]
    auto References(const nlohmann::json &params) -> nlohmann::json {
        lsp::ReferenceParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;
        auto name = language_->IdentifierAtPos(static_cast<uint32_t>(input.position.line),
                                               static_cast<uint32_t>(input.position.character),
                                               doc->text);
        if (!name)
            return nlohmann::json::array();
        nlohmann::json arr = nlohmann::json::array();
        for (const auto &wd : CollectWorkspaceDocuments()) {
            // 声明视为请求所在文档内的首次出现；其他文档中的同名出现都算引用。
            const bool includeDeclaration = input.context.includeDeclaration || wd.uri != input.textDocument.uri;
            for (auto &loc : language_->ReferencesByName(*name, wd.uri, wd.text, includeDeclaration))
                arr.push_back(loc.Encode());
        }
        return arr;
    }

    auto SemanticTokensFull(const nlohmann::json &params) -> nlohmann::json {
        lsp::SemanticTokensParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;
        auto tokens                            = language_->SemanticTokensFull(doc->text);
        tokens.resultId                        = std::to_string(++semanticResultCounter_);
        semanticCache_[input.textDocument.uri] = {tokens.resultId, tokens.data};
        return tokens.Encode();
    }

    // ── LSP 3.16: textDocument/semanticTokens/full/delta ──────────────────────────
    auto SemanticTokensDelta(const nlohmann::json &params) -> nlohmann::json {
        lsp::SemanticTokensDeltaParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;
        auto              tokens      = language_->SemanticTokensFull(doc->text);
        const std::string newResultId = std::to_string(++semanticResultCounter_);

        auto it = semanticCache_.find(input.textDocument.uri);
        if (it == semanticCache_.end() || it->second.resultId != input.previousResultId) {
            // 没有匹配的先前结果：退回返回完整 token 集合
            tokens.resultId                        = newResultId;
            semanticCache_[input.textDocument.uri] = {newResultId, tokens.data};
            return tokens.Encode();
        }

        lsp::SemanticTokensDelta delta;
        delta.resultId                         = newResultId;
        delta.edits                            = diffTokenData(it->second.data, tokens.data);
        semanticCache_[input.textDocument.uri] = {newResultId, tokens.data};
        return delta.Encode();
    }

    // 推送诊断通知参数（供 Server 调用）
    auto Diagnose(const nlohmann::json &params) -> nlohmann::json {
        std::string uri;
        if (params.contains("textDocument") && params["textDocument"].contains("uri")) {
            uri = params["textDocument"]["uri"].get<std::string>();
        }
        if (uri.empty())
            return nullptr;
        const auto *doc = document_->Get(uri);
        if (!doc)
            return nullptr;
        auto           diags = language_->Diagnostics(doc->text);
        nlohmann::json arr   = nlohmann::json::array();
        for (auto &d : diags)
            arr.push_back(d.Encode());
        return nlohmann::json{{"uri", uri}, {"version", doc->version}, {"diagnostics", arr}};
    }

    auto Completion(const nlohmann::json &params) -> nlohmann::json {
        auto input = lsp::CompletionParams();
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        // 传入文档文本以支持上下文感知补全
        auto completions = language_->Completion(input, doc ? doc->text : std::string{});
        if (!clientCompletionSnippetSupport_) {
            for (auto &item : completions.items) {
                if (item.insertTextFormat == lsp::InsertTextFormat::Snippet) {
                    item.insertText       = SnippetToPlainText(item.insertText);
                    item.insertTextFormat = lsp::InsertTextFormat::PlainText;
                    if (item.kind == lsp::CompletionItemKind::Snippet)
                        item.kind = lsp::CompletionItemKind::Text;
                }
            }
        }
        return completions.Encode();
    }

    auto Resolve(const nlohmann::json &params) -> nlohmann::json {
        nlohmann::json result = params;
        if (params.contains("label") && params["label"].is_string()) {
            const auto  label = params["label"].template get<std::string>();
            const auto &docs  = domain::service::catalog::HoverDocs();
            if (const auto it = docs.find(label); it != docs.end()) {
                if (!result.contains("documentation") || result["documentation"].is_null()
                    || result["documentation"].empty())
                    result["documentation"] = it->second;
            }
        }
        return result;
    }

    // ── textDocument/inlayHint ────────────────────────────────────────────────
    auto InlayHint(const nlohmann::json &params) -> nlohmann::json {
        lsp::InlayHintParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();
        auto           hints = language_->InlayHints(doc->text, input.range);
        nlohmann::json arr   = nlohmann::json::array();
        for (auto &h : hints)
            arr.push_back(h.Encode());
        return arr;
    }

    // ── LSP 3.17: inlayHint/resolve ────────────────────────────────────────────
    auto InlayHintResolve(const nlohmann::json &params) -> nlohmann::json {
        return params;  // hints are fully resolved at request time
    }

    // ── textDocument/codeLens ─────────────────────────────────────────────────
    auto CodeLens(const nlohmann::json &params) -> nlohmann::json {
        lsp::CodeLensParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();
        auto           lenses = language_->CodeLens(doc->text);
        nlohmann::json arr    = nlohmann::json::array();
        for (auto &lens : lenses) {
            // 将 URI 注入命令参数，供 workspace/executeCommand 使用
            if (!lens.command.command.empty())
                lens.command.arguments = {input.textDocument.uri};
            arr.push_back(lens.Encode());
        }
        return arr;
    }

    // ── codeLens/resolve ──────────────────────────────────────────────────────
    auto CodeLensResolve(const nlohmann::json &params) -> nlohmann::json {
        return params;  // already resolved at request time
    }

    // ── textDocument/documentLink ─────────────────────────────────────────────
    auto DocumentLink(const nlohmann::json &params) -> nlohmann::json {
        lsp::DocumentLinkParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();
        auto           links = language_->DocumentLinks(input.textDocument.uri, doc->text);
        nlohmann::json arr   = nlohmann::json::array();
        for (auto &l : links)
            arr.push_back(l.Encode());
        return arr;
    }

    // ── documentLink/resolve ──────────────────────────────────────────────────
    auto DocumentLinkResolve(const nlohmann::json &params) -> nlohmann::json {
        return params;  // target already embedded
    }

    // ── textDocument/onTypeFormatting ─────────────────────────────────────────
    auto OnTypeFormatting(const nlohmann::json &params) -> nlohmann::json {
        lsp::DocumentOnTypeFormattingParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();
        auto           opts  = ToFormattingOptions(input.options);
        auto           edits = language_->OnTypeFormatting(doc->text,
                                                 static_cast<uint32_t>(input.position.line),
                                                 static_cast<uint32_t>(input.position.character),
                                                 input.ch,
                                                 opts);
        nlohmann::json arr   = nlohmann::json::array();
        for (auto &e : edits)
            arr.push_back(e.Encode());
        return arr;
    }

    // ── workspace/executeCommand ──────────────────────────────────────────────
    // 返回 workspace/applyEdit 参数（含 "edit" 字段），null 表示无需编辑
    auto ExecuteCommand(const nlohmann::json &params) -> nlohmann::json {
        lsp::ExecuteCommandParams input;
        input.Decode(params);
        // 通用编辑应用命令：arguments[0] 为 WorkspaceEdit，交给 server 以 workspace/applyEdit 发送
        if (input.command == "dot-ls.applyEdit") {
            if (!input.arguments.empty() && input.arguments[0].is_object())
                return nlohmann::json{{"edit", input.arguments[0]}};
            return nullptr;
        }
        std::string uri;
        if (!input.arguments.empty() && input.arguments[0].is_string())
            uri = input.arguments[0].template get<std::string>();
        const auto *doc = uri.empty() ? nullptr : document_->Get(uri);
        if (!doc)
            return nullptr;
        return language_->ExecuteCommand(input.command, uri, doc->text, defaultFormatting_);
    }

    // ── textDocument/codeAction ──────────────────────────────────────
    auto CodeAction(const nlohmann::json &params) -> nlohmann::json {
        lsp::CodeActionParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();
        auto actions = language_->CodeActions(input.textDocument.uri,
                                              doc->text,
                                              input.range,
                                              input.context.only,
                                              defaultFormatting_);
        if (clientCodeActionLiteralSupport_ || !actions.is_array())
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

    // ── LSP 3.16: codeAction/resolve ──────────────────────────────────────
    auto CodeActionResolve(const nlohmann::json &params) -> nlohmann::json {
        return params;  // 动作在生成时已完整填充
    }

    // ── textDocument/semanticTokens/range ────────────────────────────────────
    auto SemanticTokensRange(const nlohmann::json &params) -> nlohmann::json {
        lsp::SemanticTokensRangeParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;
        return language_->SemanticTokensRange(doc->text, input.range).Encode();
    }

    // ── workspace/symbol ─────────────────────────────────────────────────────
    auto WorkspaceSymbol(const nlohmann::json &params) -> nlohmann::json {
        lsp::WorkspaceSymbolParams input;
        input.Decode(params);
        nlohmann::json arr = nlohmann::json::array();
        for (const auto &wd : CollectWorkspaceDocuments()) {
            auto syms = language_->DocumentSymbols(wd.text);
            flattenSymbols(syms, wd.uri, input.query, arr, {}, clientWorkspaceSymbolResolveLocation_);
        }
        return arr;
    }

    // ── textDocument/formatting ───────────────────────────────────────────────
    auto Formatting(const nlohmann::json &params) -> nlohmann::json {
        lsp::DocumentFormattingParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();

        auto           opts  = ToFormattingOptions(input.options);
        auto           edits = language_->Formatting(doc->text, opts);
        nlohmann::json arr   = nlohmann::json::array();
        for (auto &edit : edits)
            arr.push_back(edit.Encode());
        return arr;
    }

    // ── textDocument/rangeFormatting ──────────────────────────────────────────
    auto RangeFormatting(const nlohmann::json &params) -> nlohmann::json {
        lsp::DocumentRangeFormattingParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();

        auto           opts  = ToFormattingOptions(input.options);
        auto           edits = language_->RangeFormatting(doc->text, input.range, opts);
        nlohmann::json arr   = nlohmann::json::array();
        for (auto &edit : edits)
            arr.push_back(edit.Encode());
        return arr;
    }

    // ── textDocument/signatureHelp ────────────────────────────────────────────
    auto SignatureHelp(const nlohmann::json &params) -> nlohmann::json {
        lsp::SignatureHelpParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;
        return language_
            ->SignatureHelp(static_cast<uint32_t>(input.position.line),
                            static_cast<uint32_t>(input.position.character),
                            doc->text)
            .Encode();
    }

    // ── textDocument/linkedEditingRange ───────────────────────────────────────
    auto LinkedEditingRange(const nlohmann::json &params) -> nlohmann::json {
        lsp::LinkedEditingRangeParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;
        return language_
            ->LinkedEditingRange(static_cast<uint32_t>(input.position.line),
                                 static_cast<uint32_t>(input.position.character),
                                 doc->text)
            .Encode();
    }

    // ── textDocument/documentColor ────────────────────────────────────────────
    auto DocumentColor(const nlohmann::json &params) -> nlohmann::json {
        lsp::DocumentColorParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();
        auto           colors = language_->DocumentColors(doc->text);
        nlohmann::json arr    = nlohmann::json::array();
        for (auto &c : colors)
            arr.push_back(c.Encode());
        return arr;
    }

    // ── textDocument/colorPresentation ────────────────────────────────────────
    auto ColorPresentation(const nlohmann::json &params) -> nlohmann::json {
        lsp::ColorPresentationParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();
        auto           presentations = language_->ColorPresentations(doc->text, input.color, input.range);
        nlohmann::json arr           = nlohmann::json::array();
        for (auto &p : presentations)
            arr.push_back(p.Encode());
        return arr;
    }

    // ── LSP 3.18: textDocument/inlineCompletion ────────────────────────────────
    auto InlineCompletion(const nlohmann::json &params) -> nlohmann::json {
        lsp::InlineCompletionParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;
        auto items = language_->InlineCompletion(input, doc->text);
        if (items.empty())
            return nullptr;
        nlohmann::json arr = nlohmann::json::array();
        for (auto &item : items)
            arr.push_back(item.Encode());
        return arr;
    }

    // ── LSP 3.18: textDocument/rangesFormatting ────────────────────────────────
    auto RangesFormatting(const nlohmann::json &params) -> nlohmann::json {
        lsp::DocumentRangesFormattingParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();
        auto           opts  = ToFormattingOptions(input.options);
        auto           edits = language_->RangesFormatting(doc->text, input.ranges, opts);
        nlohmann::json arr   = nlohmann::json::array();
        for (auto &edit : edits)
            arr.push_back(edit.Encode());
        return arr;
    }

    // ── LSP 3.18: workspace/textDocumentContent ────────────────────────────────
    auto TextDocumentContent(const nlohmann::json &params) -> nlohmann::json {
        lsp::TextDocumentContentParams input;
        input.Decode(params);
        if (input.uri.empty())
            return nullptr;
        // 仅支持配置声明的 schemes: file / untitled
        const auto colon = input.uri.find(':');
        if (colon == std::string::npos)
            return nullptr;
        const auto scheme = input.uri.substr(0, colon);
        if (scheme != "file" && scheme != "untitled")
            return nullptr;
        if (const auto *doc = document_->Get(input.uri)) {
            lsp::TextDocumentContentResult result;
            result.text = doc->text;
            return result.Encode();
        }
        // 未打开的文档：对 file:// URI 尝试从磁盘读取（untitled 未打开时无内容）
        if (scheme == "file") {
            if (auto path = infra::common::FileUriToPath(input.uri)) {
                std::ifstream in(*path, std::ios::binary);
                if (in) {
                    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                    lsp::TextDocumentContentResult result;
                    result.text = std::move(text);
                    return result.Encode();
                }
            }
        }
        return nullptr;
    }

    // ── LSP 3.17: textDocument/inlineValue ─────────────────────────────
    auto InlineValue(const nlohmann::json &params) -> nlohmann::json {
        lsp::InlineValueParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();
        auto           values = language_->InlineValues(doc->text, input.range);
        nlohmann::json arr    = nlohmann::json::array();
        for (auto &v : values)
            arr.push_back(v.Encode());
        return arr;
    }

    // ── LSP 3.16: textDocument/moniker ──────────────────────────────
    auto Moniker(const nlohmann::json &params) -> nlohmann::json {
        lsp::MonikerParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;
        auto monikers = language_->Monikers(static_cast<uint32_t>(input.position.line),
                                            static_cast<uint32_t>(input.position.character),
                                            doc->text);
        if (monikers.empty())
            return nullptr;
        nlohmann::json arr = nlohmann::json::array();
        for (auto &m : monikers)
            arr.push_back(m.Encode());
        return arr;
    }

    // ── LSP 3.16: textDocument/prepareCallHierarchy ─────────────────────────
    auto PrepareCallHierarchy(const nlohmann::json &params) -> nlohmann::json {
        lsp::CallHierarchyPrepareParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;
        auto items = language_->PrepareCallHierarchy(static_cast<uint32_t>(input.position.line),
                                                     static_cast<uint32_t>(input.position.character),
                                                     input.textDocument.uri,
                                                     doc->text);
        if (items.empty())
            return nullptr;
        nlohmann::json arr = nlohmann::json::array();
        for (auto &item : items)
            arr.push_back(item.Encode());
        return arr;
    }

    auto CallHierarchyIncomingCalls(const nlohmann::json &params) -> nlohmann::json {
        lsp::CallHierarchyIncomingCallsParams input;
        input.Decode(params);
        // 跨工作区所有文档（含磁盘索引）聚合调用方
        nlohmann::json result = nlohmann::json::array();
        for (const auto &wd : CollectWorkspaceDocuments()) {
            auto incoming = language_->CallHierarchyIncoming(input.item, wd.uri, wd.text);
            if (!incoming.is_array())
                continue;
            for (auto &entry : incoming)
                result.push_back(std::move(entry));
        }
        return result;
    }

    auto CallHierarchyOutgoingCalls(const nlohmann::json &params) -> nlohmann::json {
        lsp::CallHierarchyOutgoingCallsParams input;
        input.Decode(params);
        // 跨工作区所有文档（含磁盘索引）聚合被调用方
        nlohmann::json result = nlohmann::json::array();
        for (const auto &wd : CollectWorkspaceDocuments()) {
            auto outgoing = language_->CallHierarchyOutgoing(input.item, wd.uri, wd.text);
            if (!outgoing.is_array())
                continue;
            for (auto &entry : outgoing) {
                // LSP: fromRanges 必须相对于调用方 item 所在文档；跨文档聚合时
                // 使用原 item 的 selectionRange，保证坐标与 item.uri 一致。
                if (wd.uri != input.item.uri && entry.is_object() && entry.contains("fromRanges"))
                    entry["fromRanges"] = nlohmann::json::array({input.item.selectionRange.Encode()});
                result.push_back(std::move(entry));
            }
        }
        return result;
    }

    // ── LSP 3.17: textDocument/prepareTypeHierarchy ─────────────────────────
    auto PrepareTypeHierarchy(const nlohmann::json &params) -> nlohmann::json {
        lsp::TypeHierarchyPrepareParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;
        auto items = language_->PrepareTypeHierarchy(static_cast<uint32_t>(input.position.line),
                                                     static_cast<uint32_t>(input.position.character),
                                                     input.textDocument.uri,
                                                     doc->text);
        if (items.empty())
            return nullptr;
        nlohmann::json arr = nlohmann::json::array();
        for (auto &item : items)
            arr.push_back(item.Encode());
        return arr;
    }

    auto TypeHierarchySupertypes(const nlohmann::json &params) -> nlohmann::json {
        lsp::TypeHierarchySupertypesParams input;
        input.Decode(params);
        auto text = FindDocumentText(input.item.uri);
        if (!text)
            return nlohmann::json::array();
        auto           items = language_->TypeHierarchySupertypes(input.item, input.item.uri, *text);
        nlohmann::json arr   = nlohmann::json::array();
        for (auto &item : items)
            arr.push_back(item.Encode());
        return arr;
    }

    auto TypeHierarchySubtypes(const nlohmann::json &params) -> nlohmann::json {
        lsp::TypeHierarchySubtypesParams input;
        input.Decode(params);
        auto text = FindDocumentText(input.item.uri);
        if (!text)
            return nlohmann::json::array();
        auto           items = language_->TypeHierarchySubtypes(input.item, input.item.uri, *text);
        nlohmann::json arr   = nlohmann::json::array();
        for (auto &item : items)
            arr.push_back(item.Encode());
        return arr;
    }

    // ── LSP 3.17: workspaceSymbol/resolve ─────────────────────────────
    auto WorkspaceSymbolResolve(const nlohmann::json &params) -> nlohmann::json {
        nlohmann::json result = params;
        // 若客户端只拿到部分位置（仅有 uri），且 data 中带有 range，则补充完整 location
        if (result.contains("location") && result["location"].is_object() && !result["location"].contains("range")
            && result.contains("data") && result["data"].is_object() && result["data"].contains("range")) {
            result["location"]["range"] = result["data"]["range"];
        }
        return result;
    }

    // ── LSP 3.17: textDocument/diagnostic ─────────────────────────────
    auto Diagnostic(const nlohmann::json &params) -> nlohmann::json {
        lsp::DocumentDiagnosticParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;

        auto it = diagnosticCache_.find(input.textDocument.uri);
        if (it != diagnosticCache_.end() && !input.previousResultId.empty()
            && it->second.resultId == input.previousResultId) {
            return nlohmann::json{{"kind", "unchanged"}, {"resultId", it->second.resultId}};
        }

        nlohmann::json items = nlohmann::json::array();
        for (auto &d : language_->Diagnostics(doc->text))
            items.push_back(d.Encode());
        const std::string resultId               = std::to_string(++diagnosticResultCounter_);
        diagnosticCache_[input.textDocument.uri] = {resultId, items};
        return nlohmann::json{{"kind", "full"}, {"resultId", resultId}, {"items", items}};
    }

    // ── LSP 3.17: workspace/diagnostic ──────────────────────────────
    auto WorkspaceDiagnostic(const nlohmann::json &params) -> nlohmann::json {
        lsp::WorkspaceDiagnosticParams input;
        input.Decode(params);
        std::unordered_map<std::string, std::string> previous;
        for (const auto &p : input.previousResultIds)
            previous[p.uri] = p.value;

        nlohmann::json items = nlohmann::json::array();
        for (const auto &wd : CollectWorkspaceDocuments()) {
            const nlohmann::json version = wd.open ? nlohmann::json(wd.version) : nlohmann::json(nullptr);
            auto                 it      = diagnosticCache_.find(wd.uri);
            if (it != diagnosticCache_.end() && previous.contains(wd.uri) && previous[wd.uri] == it->second.resultId) {
                items.push_back(nlohmann::json{{"uri", wd.uri},
                                               {"version", version},
                                               {"kind", "unchanged"},
                                               {"resultId", it->second.resultId}});
                continue;
            }
            nlohmann::json diags = nlohmann::json::array();
            for (auto &d : language_->Diagnostics(wd.text))
                diags.push_back(d.Encode());
            const std::string resultId = std::to_string(++diagnosticResultCounter_);
            diagnosticCache_[wd.uri]   = {resultId, diags};
            items.push_back(nlohmann::json{{"uri", wd.uri},
                                           {"version", version},
                                           {"kind", "full"},
                                           {"resultId", resultId},
                                           {"items", diags}});
        }
        return nlohmann::json{{"items", items}};
    }

    // ── LSP 3.16: workspace/didRenameFiles ──────────────────────────────
    auto DidRenameFiles(const nlohmann::json &params) -> nlohmann::json {
        lsp::RenameFilesParams input;
        input.Decode(params);
        WaitForWorkspaceIndexReady();
        std::lock_guard lk(workspaceMutex_);
        for (const auto &f : input.files) {
            document_->RenameUri(f.oldUri, f.newUri);
            RenameDocumentCaches(f.oldUri, f.newUri);
            if (auto it = workspaceFiles_.find(f.oldUri); it != workspaceFiles_.end()) {
                auto text = std::move(it->second);
                workspaceFiles_.erase(it);
                workspaceFiles_[f.newUri] = std::move(text);
                if (auto mit = workspaceFileMeta_.find(f.oldUri); mit != workspaceFileMeta_.end()) {
                    workspaceFileMeta_[f.newUri] = mit->second;
                    workspaceFileMeta_.erase(mit);
                } else if (const auto path = infra::common::FileUriToPath(f.newUri)) {
                    UpdateWorkspaceFileMeta(f.newUri, *path);
                }
            } else if (IsInWorkspace(f.newUri)) {
                RefreshDiskFile(f.newUri);
            }
        }
        return nlohmann::json::object();
    }

    // ── LSP 3.16: workspace/didDeleteFiles ──────────────────────────────
    auto DidDeleteFiles(const nlohmann::json &params) -> nlohmann::json {
        lsp::DeleteFilesParams input;
        input.Decode(params);
        WaitForWorkspaceIndexReady();
        std::lock_guard lk(workspaceMutex_);
        for (const auto &f : input.files) {
            document_->Erase(f.uri);
            EraseWorkspaceFile(f.uri);
            EraseDocumentCaches(f.uri);
        }
        return nlohmann::json::object();
    }

    // ── LSP 3.16: workspace/didCreateFiles ──────────────────────────────
    auto DidCreateFiles(const nlohmann::json &params) -> nlohmann::json {
        lsp::CreateFilesParams input;
        input.Decode(params);
        WaitForWorkspaceIndexReady();
        std::lock_guard lk(workspaceMutex_);
        for (const auto &f : input.files) {
            EraseDocumentCaches(f.uri);
            if (IsInWorkspace(f.uri))
                RefreshDiskFile(f.uri);
        }
        return nlohmann::json::object();
    }

    // ── LSP 3.16: workspace/willCreateFiles / willDeleteFiles ──────────
    auto WillCreateFiles(const nlohmann::json &params) -> nlohmann::json {
        lsp::CreateFilesParams input;
        input.Decode(params);
        return nullptr;  // 当前无需在文件创建前修改其他文档
    }

    auto WillDeleteFiles(const nlohmann::json &params) -> nlohmann::json {
        lsp::DeleteFilesParams input;
        input.Decode(params);
        std::set<std::string> deletedPaths;
        std::set<std::string> deletedDirs;
        for (const auto &f : input.files) {
            if (auto path = infra::common::FileUriToPath(f.uri)) {
                const auto      norm = path->lexically_normal();
                std::error_code ec;
                if (std::filesystem::is_directory(norm, ec) && !ec)
                    deletedDirs.insert(norm.generic_string());
                else
                    deletedPaths.insert(norm.generic_string());
            }
        }
        if (deletedPaths.empty() && deletedDirs.empty())
            return nullptr;
        lsp::WorkspaceEdit edit;
        for (const auto &wd : CollectWorkspaceDocuments()) {
            auto edits = language_->RemoveFileLinks(wd.uri, deletedPaths, wd.text, deletedDirs);
            if (!edits.empty())
                edit.changes[wd.uri] = std::move(edits);
        }
        if (edit.changes.empty())
            return nullptr;
        return edit.Encode();
    }

    // ── LSP 3.17: workspace/didChangeWatchedFiles ───────────────────────
    auto DidChangeWatchedFiles(const nlohmann::json &params) -> nlohmann::json {
        lsp::DidChangeWatchedFilesParams input;
        input.Decode(params);
        WaitForWorkspaceIndexReady();
        std::lock_guard lk(workspaceMutex_);
        for (const auto &change : input.changes) {
            EraseDocumentCaches(change.uri);
            if (change.type == static_cast<int>(lsp::FileChangeType::Deleted)) {
                EraseWorkspaceFile(change.uri);
                continue;
            }
            if (IsInWorkspace(change.uri))
                RefreshDiskFile(change.uri);
        }
        return nlohmann::json::object();
    }

    // ── LSP 3.16: workspace/didChangeWorkspaceFolders ───────────────────
    auto DidChangeWorkspaceFolders(const nlohmann::json &params) -> nlohmann::json {
        lsp::DidChangeWorkspaceFoldersParams input;
        input.Decode(params);
        WaitForWorkspaceIndexReady();
        std::lock_guard lk(workspaceMutex_);
        for (const auto &removed : input.event.removed) {
            workspaceFolders_.erase(std::remove_if(workspaceFolders_.begin(),
                                                   workspaceFolders_.end(),
                                                   [&](const lsp::WorkspaceFolder &f) {
                                                       return f.uri == removed.uri;
                                                   }),
                                    workspaceFolders_.end());
            // 只清除被移除文件夹下的缓存文件，保留其他文件夹已扫描的内容
            if (const auto root = infra::common::FileUriToPath(removed.uri)) {
                for (auto it = workspaceFiles_.begin(); it != workspaceFiles_.end();) {
                    const auto path = infra::common::FileUriToPath(it->first);
                    if (path && IsPathUnderRoot(*path, *root)) {
                        workspaceFileMeta_.erase(it->first);
                        it = workspaceFiles_.erase(it);
                    } else
                        ++it;
                }
            }
        }
        for (const auto &added : input.event.added) {
            const bool exists
                = std::any_of(workspaceFolders_.begin(), workspaceFolders_.end(), [&](const lsp::WorkspaceFolder &f) {
                      return f.uri == added.uri;
                  });
            if (!exists) {
                workspaceFolders_.push_back(added);
                // 只扫描新增的文件夹，避免重读其他未变化目录
                ScanWorkspaceFolder(added);
            }
        }
        diagnosticCache_.clear();
        return nlohmann::json::object();
    }

    // ── LSP 3.16: workspace/workspaceFolders 响应 ───────────────────────
    auto SetWorkspaceFolders(const nlohmann::json &folders) -> nlohmann::json {
        if (!folders.is_array())
            return nlohmann::json::object();
        WaitForWorkspaceIndexReady();
        {
            std::lock_guard lk(workspaceMutex_);
            workspaceFolders_.clear();
            for (const auto &item : folders) {
                if (!item.is_object() || !item.contains("uri") || !item["uri"].is_string())
                    continue;
                lsp::WorkspaceFolder folder;
                folder.uri = item["uri"].template get<std::string>();
                if (item.contains("name") && item["name"].is_string())
                    folder.name = item["name"].template get<std::string>();
                workspaceFolders_.push_back(std::move(folder));
            }
            diagnosticCache_.clear();
        }
        RequestWorkspaceIndexRefresh();
        return nlohmann::json::object();
    }

    // ── LSP 3.16: textDocument/willSave（通知）──────────────────────────────
    auto WillSave(const nlohmann::json &params) -> nlohmann::json {
        lsp::WillSaveTextDocumentParams input;
        input.Decode(params);
        return nlohmann::json::object();
    }

    // ── LSP 3.16: textDocument/willSaveWaitUntil（保存前格式化）────────────────
    auto WillSaveWaitUntil(const nlohmann::json &params) -> nlohmann::json {
        lsp::WillSaveTextDocumentParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();
        auto           edits = language_->Formatting(doc->text, defaultFormatting_);
        nlohmann::json arr   = nlohmann::json::array();
        for (auto &e : edits)
            arr.push_back(e.Encode());
        return arr;
    }

    // ── LSP 3.16: workspace/willRenameFiles ──────────────────────────────
    auto WillRenameFiles(const nlohmann::json &params) -> nlohmann::json {
        lsp::RenameFilesParams input;
        input.Decode(params);
        lsp::WorkspaceEdit edit;
        for (const auto &f : input.files) {
            for (const auto &wd : CollectWorkspaceDocuments()) {
                auto edits = language_->RenameFileLinks(wd.uri, f.oldUri, f.newUri, wd.text);
                if (!edits.empty()) {
                    auto &dst = edit.changes[wd.uri];
                    dst.insert(dst.end(), std::make_move_iterator(edits.begin()), std::make_move_iterator(edits.end()));
                }
            }
        }
        if (edit.changes.empty())
            return nullptr;
        return edit.Encode();
    }

    // ── LSP 3.16: workspace/configuration / didChangeConfiguration ────────────
    auto ApplySettings(const nlohmann::json &settings) -> nlohmann::json {
        if (!settings.is_object())
            return nlohmann::json{};
        const nlohmann::json *fmt = &settings;
        if (settings.contains("formatting") && settings["formatting"].is_object())
            fmt = &settings["formatting"];
        if (fmt->contains("tabSize") && (*fmt)["tabSize"].is_number_integer())
            defaultFormatting_.tabSize = (*fmt)["tabSize"].template get<uint32_t>();
        if (fmt->contains("insertSpaces") && (*fmt)["insertSpaces"].is_boolean())
            defaultFormatting_.insertSpaces = (*fmt)["insertSpaces"].template get<bool>();
        if (fmt->contains("trimTrailingWhitespace") && (*fmt)["trimTrailingWhitespace"].is_boolean())
            defaultFormatting_.trimTrailingWhitespace = (*fmt)["trimTrailingWhitespace"].template get<bool>();
        if (fmt->contains("insertFinalNewline") && (*fmt)["insertFinalNewline"].is_boolean())
            defaultFormatting_.insertFinalNewline = (*fmt)["insertFinalNewline"].template get<bool>();
        if (fmt->contains("trimFinalNewlines") && (*fmt)["trimFinalNewlines"].is_boolean())
            defaultFormatting_.trimFinalNewlines = (*fmt)["trimFinalNewlines"].template get<bool>();
        return nlohmann::json{};
    }

    auto DidChangeConfiguration(const nlohmann::json &params) -> nlohmann::json {
        if (params.contains("settings") && params["settings"].is_object()) {
            const auto &settings = params["settings"];
            if (settings.contains("dot-ls") && settings["dot-ls"].is_object())
                ApplySettings(settings["dot-ls"]);
            else
                ApplySettings(settings);
        }
        return nlohmann::json{};
    }

private:
    std::unique_ptr<domain::service::Lifecycle> lifecycle_{std::make_unique<domain::service::Lifecycle>()};
    std::unique_ptr<domain::service::Language>  language_{std::make_unique<domain::service::Language>()};
    std::unique_ptr<domain::entity::Document>   document_{std::make_unique<domain::entity::Document>()};
    infra::formatter::FormattingOptions         defaultFormatting_;
    bool                                        clientHierarchicalSymbols_{true};
    bool                                        clientCompletionSnippetSupport_{true};
    bool                                        clientCodeActionLiteralSupport_{true};
    bool                                        clientWorkspaceSymbolResolveLocation_{false};
    std::string                                 clientHoverMarkupKind_{"markdown"};

    // 将 LSP snippet 语法降级为纯文本（供不支持 snippet 的客户端使用）：
    // ${1:default} -> default（递归处理 default 内的占位符），$0 / ${2} / $1 -> 移除。
    static auto SnippetToPlainText(std::string_view s) -> std::string {
        std::string out;
        out.reserve(s.size());
        const auto isDigit = [](char c) {
            return c >= '0' && c <= '9';
        };
        for (std::size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '$') {
                if (i + 1 < s.size() && s[i + 1] == '{') {
                    const auto close = s.find('}', i + 2);
                    if (close != std::string_view::npos) {
                        const auto colon = s.find(':', i + 2);
                        if (colon != std::string_view::npos && colon < close)
                            out += SnippetToPlainText(s.substr(colon + 1, close - colon - 1));
                        i = close;
                        continue;
                    }
                } else if (i + 1 < s.size() && isDigit(s[i + 1])) {
                    ++i;
                    while (i + 1 < s.size() && isDigit(s[i + 1]))
                        ++i;
                    continue;
                }
            }
            out.push_back(s[i]);
        }
        return out;
    }

    static auto ToFormattingOptions(const lsp::FormattingOptions &in) -> infra::formatter::FormattingOptions {
        return {
            .tabSize                = in.tabSize,
            .insertSpaces           = in.insertSpaces,
            .trimTrailingWhitespace = in.trimTrailingWhitespace,
            .insertFinalNewline     = in.insertFinalNewline,
            .trimFinalNewlines      = in.trimFinalNewlines,
        };
    }

    struct SemanticCacheEntry {
        std::string           resultId;
        std::vector<uint32_t> data;
    };

    struct DiagnosticCacheEntry {
        std::string    resultId;
        nlohmann::json items;
    };

    std::unordered_map<std::string, SemanticCacheEntry>   semanticCache_;
    std::unordered_map<std::string, DiagnosticCacheEntry> diagnosticCache_;
    int                                                   semanticResultCounter_{0};
    int                                                   diagnosticResultCounter_{0};

    void EraseDocumentCaches(const std::string &uri) {
        diagnosticCache_.erase(uri);
        semanticCache_.erase(uri);
    }

    void RenameDocumentCaches(const std::string &oldUri, const std::string &newUri) {
        if (oldUri == newUri)
            return;
        if (auto it = diagnosticCache_.find(oldUri); it != diagnosticCache_.end()) {
            diagnosticCache_[newUri] = std::move(it->second);
            diagnosticCache_.erase(oldUri);
        }
        if (auto it = semanticCache_.find(oldUri); it != semanticCache_.end()) {
            semanticCache_[newUri] = std::move(it->second);
            semanticCache_.erase(oldUri);
        }
    }

    // ── 工作区文件夹与磁盘 .dot 文件索引 ──────────────────────────────────────
    struct WorkspaceDocument {
        std::string  uri;
        std::string  text;
        bool         open{false};
        std::int64_t version{0};
    };

    std::vector<lsp::WorkspaceFolder>            workspaceFolders_;
    std::unordered_map<std::string, std::string> workspaceFiles_;

    struct WorkspaceFileMeta {
        std::filesystem::file_time_type writeTime{};
        std::uintmax_t                  size{0};
    };

    std::unordered_map<std::string, WorkspaceFileMeta> workspaceFileMeta_;

    mutable std::mutex              workspaceMutex_;
    mutable std::mutex              bgMutex_;
    mutable std::condition_variable bgCv_;
    mutable std::condition_variable bgDoneCv_;
    bool                            bgStop_{false};
    bool                            bgPending_{false};
    bool                            bgRunning_{false};
    std::uint64_t                   bgRequestedGeneration_{0};
    std::uint64_t                   bgCompletedGeneration_{0};
    std::thread                     workspaceThread_;

    void RequestWorkspaceIndexRefresh() {
        {
            std::lock_guard lk(bgMutex_);
            ++bgRequestedGeneration_;
            bgPending_ = true;
        }
        bgCv_.notify_one();
    }

    void WaitForWorkspaceIndexReady() const {
        std::unique_lock lk(bgMutex_);
        bgDoneCv_.wait(lk, [&] {
            return !bgPending_ && !bgRunning_ && bgCompletedGeneration_ >= bgRequestedGeneration_;
        });
    }

    void IndexWorker() {
        for (;;) {
            std::uint64_t target = 0;
            {
                std::unique_lock lk(bgMutex_);
                bgCv_.wait(lk, [&] {
                    return bgStop_ || bgPending_;
                });
                if (bgStop_ && !bgPending_)
                    return;
                bgPending_ = false;
                bgRunning_ = true;
                target     = bgRequestedGeneration_;
            }
            {
                std::lock_guard lk(workspaceMutex_);
                try {
                    RefreshWorkspaceIndex();
                } catch (...) {
                    // 后台索引失败不应终止进程；下一次事件可重新触发扫描
                }
            }
            {
                std::lock_guard lk(bgMutex_);
                bgRunning_ = false;
                if (target > bgCompletedGeneration_)
                    bgCompletedGeneration_ = target;
            }
            bgDoneCv_.notify_all();
            {
                std::lock_guard lk(bgMutex_);
                if (bgStop_)
                    return;
            }
        }
    }

    void EraseWorkspaceFile(const std::string &uri) {
        workspaceFiles_.erase(uri);
        workspaceFileMeta_.erase(uri);
    }

    void UpdateWorkspaceFileMeta(const std::string &uri, const std::filesystem::path &path) {
        std::error_code ec;
        const auto      writeTime = std::filesystem::last_write_time(path, ec);
        if (ec) {
            workspaceFileMeta_.erase(uri);
            return;
        }
        const auto size = std::filesystem::file_size(path, ec);
        if (ec) {
            workspaceFileMeta_.erase(uri);
            return;
        }
        workspaceFileMeta_[uri] = WorkspaceFileMeta{writeTime, size};
    }

    auto IsWorkspaceFileUnchanged(const std::string &uri, const std::filesystem::path &path) const -> bool {
        if (!workspaceFiles_.contains(uri))
            return false;
        const auto metaIt = workspaceFileMeta_.find(uri);
        if (metaIt == workspaceFileMeta_.end())
            return false;
        std::error_code ec;
        const auto      writeTime = std::filesystem::last_write_time(path, ec);
        if (ec || metaIt->second.writeTime != writeTime)
            return false;
        const auto size = std::filesystem::file_size(path, ec);
        return !ec && metaIt->second.size == size;
    }

    static auto IsDotFile(const std::filesystem::path &path) -> bool {
        const auto ext = path.extension().string();
        return ext == ".dot" || ext == ".gv";
    }

    static auto IsPathUnderRoot(const std::filesystem::path &path, const std::filesystem::path &root) -> bool {
        const auto str     = path.lexically_normal().generic_string();
        auto       rootStr = root.lexically_normal().generic_string();
        while (rootStr.size() > 1 && rootStr.back() == '/')
            rootStr.pop_back();
        if (rootStr.empty())
            return false;
        if (str == rootStr)
            return true;
        return str.size() > rootStr.size() && str.compare(0, rootStr.size(), rootStr) == 0
            && (rootStr.back() == '/' || str[rootStr.size()] == '/');
    }

    auto IsInWorkspace(const std::string &uri) const -> bool {
        const auto path = infra::common::FileUriToPath(uri);
        if (!path)
            return false;
        for (const auto &folder : workspaceFolders_) {
            const auto root = infra::common::FileUriToPath(folder.uri);
            if (root && IsPathUnderRoot(*path, *root))
                return true;
        }
        return false;
    }

    static auto ReadFileText(const std::filesystem::path &path) -> std::optional<std::string> {
        std::ifstream in(path, std::ios::binary);
        if (!in)
            return std::nullopt;
        return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    }

    void ScanWorkspaceFolder(const lsp::WorkspaceFolder &folder) {
        const auto root = infra::common::FileUriToPath(folder.uri);
        if (!root)
            return;
        std::error_code ec;
        if (!std::filesystem::is_directory(*root, ec) || ec)
            return;
        std::filesystem::recursive_directory_iterator it(*root,
                                                         std::filesystem::directory_options::skip_permission_denied,
                                                         ec);
        std::filesystem::recursive_directory_iterator end;
        if (ec)
            return;
        std::set<std::string> seen;
        for (; it != end; it.increment(ec)) {
            if (ec) {
                ec.clear();
                continue;
            }
            std::error_code fileEc;
            if (!it->is_regular_file(fileEc) || fileEc)
                continue;
            if (!IsDotFile(it->path()))
                continue;
            const auto path = it->path().lexically_normal();
            const auto uri  = infra::common::PathToFileUri(path);
            seen.insert(uri);
            if (IsWorkspaceFileUnchanged(uri, path))
                continue;
            auto text = ReadFileText(path);
            if (!text) {
                EraseWorkspaceFile(uri);
                continue;
            }
            workspaceFiles_[uri] = std::move(*text);
            UpdateWorkspaceFileMeta(uri, path);
        }
        // 清理该文件夹下已不存在的缓存文件
        for (auto it = workspaceFiles_.begin(); it != workspaceFiles_.end();) {
            const auto path = infra::common::FileUriToPath(it->first);
            if (path && IsPathUnderRoot(*path, *root) && !seen.contains(it->first)) {
                workspaceFileMeta_.erase(it->first);
                it = workspaceFiles_.erase(it);
            } else {
                ++it;
            }
        }
    }

    void RefreshWorkspaceIndex() {
        // 移除不再属于任何工作区文件夹的缓存（文件夹集合可能已变化）
        for (auto it = workspaceFiles_.begin(); it != workspaceFiles_.end();) {
            bool keep = false;
            if (const auto path = infra::common::FileUriToPath(it->first)) {
                for (const auto &folder : workspaceFolders_) {
                    if (const auto root = infra::common::FileUriToPath(folder.uri);
                        root && IsPathUnderRoot(*path, *root)) {
                        keep = true;
                        break;
                    }
                }
            }
            if (!keep) {
                workspaceFileMeta_.erase(it->first);
                it = workspaceFiles_.erase(it);
            } else {
                ++it;
            }
        }
        for (const auto &folder : workspaceFolders_)
            ScanWorkspaceFolder(folder);
    }

    void RefreshDiskFile(const std::string &uri) {
        const auto path = infra::common::FileUriToPath(uri);
        if (!path) {
            EraseWorkspaceFile(uri);
            return;
        }
        std::error_code ec;
        if (!std::filesystem::is_regular_file(*path, ec) || ec || !IsDotFile(*path)) {
            EraseWorkspaceFile(uri);
            return;
        }
        auto text = ReadFileText(*path);
        if (!text) {
            EraseWorkspaceFile(uri);
            return;
        }
        workspaceFiles_[uri] = std::move(*text);
        UpdateWorkspaceFileMeta(uri, *path);
    }

    auto FindDocumentText(const std::string &uri) const -> std::optional<std::string> {
        WaitForWorkspaceIndexReady();
        std::lock_guard lk(workspaceMutex_);
        if (const auto *doc = document_->Get(uri))
            return doc->text;
        if (const auto it = workspaceFiles_.find(uri); it != workspaceFiles_.end())
            return it->second;
        return std::nullopt;
    }

    auto CollectWorkspaceDocuments() const -> std::vector<WorkspaceDocument> {
        WaitForWorkspaceIndexReady();
        std::lock_guard                          lk(workspaceMutex_);
        std::map<std::string, WorkspaceDocument> docs;
        for (const auto &[uri, text] : workspaceFiles_)
            docs[uri] = WorkspaceDocument{uri, text, false, 0};
        for (const auto &[uri, entry] : document_->GetAllEntries())
            docs[uri] = WorkspaceDocument{uri, entry.text, true, entry.version};
        std::vector<WorkspaceDocument> result;
        result.reserve(docs.size());
        for (auto &[uri, doc] : docs)
            result.push_back(std::move(doc));
        return result;
    }

    static std::vector<lsp::SemanticTokensEdit> diffTokenData(const std::vector<uint32_t> &oldData,
                                                              const std::vector<uint32_t> &newData) {
        std::vector<lsp::SemanticTokensEdit> edits;
        std::size_t                          prefix = 0;
        while (prefix < oldData.size() && prefix < newData.size() && oldData[prefix] == newData[prefix])
            ++prefix;
        std::size_t suffix = 0;
        while (suffix < oldData.size() - prefix && suffix < newData.size() - prefix
               && oldData[oldData.size() - 1 - suffix] == newData[newData.size() - 1 - suffix])
            ++suffix;
        // 对齐到 token（5 个整数）边界，避免拆分 token
        prefix -= prefix % 5;
        suffix -= suffix % 5;
        if (prefix == oldData.size() && prefix == newData.size())
            return edits;  // 完全相同
        lsp::SemanticTokensEdit edit;
        edit.start       = static_cast<uint32_t>(prefix);
        edit.deleteCount = static_cast<uint32_t>(oldData.size() - prefix - suffix);
        if (newData.size() - prefix - suffix > 0) {
            using Diff = std::vector<uint32_t>::difference_type;
            edit.data  = std::vector<uint32_t>(newData.begin() + static_cast<Diff>(prefix),
                                              newData.end() - static_cast<Diff>(suffix));
        }
        edits.push_back(std::move(edit));
        return edits;
    }

    // 递归将 DocumentSymbol 层次展平为 SymbolInformation（供 workspace/symbol 与
    // 不支持 hierarchicalDocumentSymbolSupport 的客户端使用）
    // lazyLocation=true 时仅返回 location.uri，并在 data.range 中保存完整范围，
    // 由 workspaceSymbol/resolve 按需补全（对应 workspace.symbol.resolveSupport）。
    static void flattenSymbols(const std::vector<lsp::DocumentSymbol> &syms,
                               const std::string                      &uri,
                               const std::string                      &query,
                               nlohmann::json                         &out,
                               const std::string                      &container    = {},
                               bool                                    lazyLocation = false) {
        for (auto sym : syms) {  // 按值拷贝以调用非 const Encode()
            bool match = query.empty() || sym.name.find(query) != std::string::npos;
            if (match) {
                nlohmann::json info;
                info["name"] = sym.name;
                info["kind"] = static_cast<int>(sym.kind);
                if (lazyLocation) {
                    info["location"] = nlohmann::json{{"uri", uri}};
                    info["data"]     = nlohmann::json{{"range", sym.range.Encode()}};
                } else {
                    info["location"] = nlohmann::json{{"uri", uri}, {"range", sym.range.Encode()}};
                }
                if (!container.empty())
                    info["containerName"] = container;
                out.push_back(std::move(info));
            }
            flattenSymbols(sym.children, uri, query, out, sym.name, lazyLocation);
        }
    }
};
}  // namespace application
