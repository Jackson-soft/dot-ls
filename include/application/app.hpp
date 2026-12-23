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

#include <cstddef>
#include <fstream>
#include <iterator>
#include <memory>
#include <nlohmann/json.hpp>
#include <unordered_map>

namespace application {
class App : public std::enable_shared_from_this<application::App> {
public:
    App()  = default;
    ~App() = default;

    auto Initialize(const nlohmann::json &params) -> nlohmann::json {
        auto input = lsp::InitializeParams();
        input.Decode(params);
        return lifecycle_->Initialize(input).Encode();
    }

    auto Initialized(const nlohmann::json & /*params*/) -> nlohmann::json {
        return nlohmann::json::object();
    }

    auto DidOpen(const nlohmann::json &params) -> nlohmann::json {
        auto input = lsp::DidOpenTextDocumentParams();
        input.Decode(params);
        return document_->DidOpen(input).Encode();
    }

    auto DidSave(const nlohmann::json &params) -> nlohmann::json {
        auto input = lsp::DidSaveTextDocumentParams();
        input.Decode(params);
        return document_->DidSave(input).Encode();
    }

    auto DidChange(const nlohmann::json &params) -> nlohmann::json {
        auto input = lsp::DidChangeTextDocumentParams();
        input.Decode(params);
        return document_->DidChange(input).Encode();
    }

    auto DidClose(const nlohmann::json &params) -> nlohmann::json {
        auto input = lsp::DidCloseTextDocumentParams();
        input.Decode(params);
        return document_->DidClose(input).Encode();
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
        for (const auto &[uri, entry] : document_->GetAllEntries()) {
            auto edits = language_->RenameByName(*name, input.newName, entry.text);
            if (!edits.empty())
                edit.changes[uri] = std::move(edits);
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
        for (auto &sym : syms)
            arr.push_back(sym.Encode());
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
                    doc->text)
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
        for (const auto &[uri, entry] : document_->GetAllEntries()) {
            for (auto &loc : language_->ReferencesByName(*name, uri, entry.text))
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
        return nlohmann::json{{"uri", uri}, {"diagnostics", arr}};
    }

    auto Completion(const nlohmann::json &params) -> nlohmann::json {
        auto input = lsp::CompletionParams();
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        // 传入文档文本以支持上下文感知补全
        return language_->Completion(input, doc ? doc->text : std::string{}).Encode();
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
        auto           links = language_->DocumentLinks(doc->text);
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
        infra::formatter::FormattingOptions opts{
            .tabSize      = input.options.tabSize,
            .insertSpaces = input.options.insertSpaces,
        };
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
        std::string uri;
        if (!input.arguments.empty() && input.arguments[0].is_string())
            uri = input.arguments[0].template get<std::string>();
        const auto *doc = uri.empty() ? nullptr : document_->Get(uri);
        if (!doc)
            return nullptr;
        return language_->ExecuteCommand(input.command, uri, doc->text);
    }

    // ── textDocument/codeAction ──────────────────────────────────────
    auto CodeAction(const nlohmann::json &params) -> nlohmann::json {
        lsp::CodeActionParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();
        return language_->CodeActions(input.textDocument.uri, doc->text, input.range);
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
        for (const auto &[uri, entry] : document_->GetAllEntries()) {
            auto syms = language_->DocumentSymbols(entry.text);
            flattenSymbols(syms, uri, input.query, arr);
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

        infra::formatter::FormattingOptions opts{
            .tabSize      = input.options.tabSize,
            .insertSpaces = input.options.insertSpaces,
        };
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

        infra::formatter::FormattingOptions opts{
            .tabSize      = input.options.tabSize,
            .insertSpaces = input.options.insertSpaces,
        };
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
        infra::formatter::FormattingOptions opts{
            .tabSize      = input.options.tabSize,
            .insertSpaces = input.options.insertSpaces,
        };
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
        if (const auto *doc = document_->Get(input.uri)) {
            lsp::TextDocumentContentResult result;
            result.text = doc->text;
            return result.Encode();
        }
        // 未打开的文档：对 file:// URI 尝试从磁盘读取
        if (auto path = infra::common::FileUriToPath(input.uri)) {
            std::ifstream in(*path, std::ios::binary);
            if (in) {
                std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                lsp::TextDocumentContentResult result;
                result.text = std::move(text);
                return result.Encode();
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
        const auto *doc = document_->Get(input.item.uri);
        if (!doc)
            return nlohmann::json::array();
        return language_->CallHierarchyIncoming(input.item, input.item.uri, doc->text);
    }

    auto CallHierarchyOutgoingCalls(const nlohmann::json &params) -> nlohmann::json {
        lsp::CallHierarchyOutgoingCallsParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.item.uri);
        if (!doc)
            return nlohmann::json::array();
        return language_->CallHierarchyOutgoing(input.item, input.item.uri, doc->text);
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
        const auto *doc = document_->Get(input.item.uri);
        if (!doc)
            return nlohmann::json::array();
        auto           items = language_->TypeHierarchySupertypes(input.item, input.item.uri, doc->text);
        nlohmann::json arr   = nlohmann::json::array();
        for (auto &item : items)
            arr.push_back(item.Encode());
        return arr;
    }

    auto TypeHierarchySubtypes(const nlohmann::json &params) -> nlohmann::json {
        lsp::TypeHierarchySubtypesParams input;
        input.Decode(params);
        const auto *doc = document_->Get(input.item.uri);
        if (!doc)
            return nlohmann::json::array();
        auto           items = language_->TypeHierarchySubtypes(input.item, input.item.uri, doc->text);
        nlohmann::json arr   = nlohmann::json::array();
        for (auto &item : items)
            arr.push_back(item.Encode());
        return arr;
    }

    // ── LSP 3.17: workspaceSymbol/resolve ─────────────────────────────
    auto WorkspaceSymbolResolve(const nlohmann::json &params) -> nlohmann::json {
        return params;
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
        for (const auto &[uri, entry] : document_->GetAllEntries()) {
            auto it = diagnosticCache_.find(uri);
            if (it != diagnosticCache_.end() && previous.contains(uri) && previous[uri] == it->second.resultId) {
                items.push_back(nlohmann::json{{"uri", uri},
                                               {"version", entry.version},
                                               {"kind", "unchanged"},
                                               {"resultId", it->second.resultId}});
                continue;
            }
            nlohmann::json diags = nlohmann::json::array();
            for (auto &d : language_->Diagnostics(entry.text))
                diags.push_back(d.Encode());
            const std::string resultId = std::to_string(++diagnosticResultCounter_);
            diagnosticCache_[uri]      = {resultId, diags};
            items.push_back(nlohmann::json{{"uri", uri},
                                           {"version", entry.version},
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
        for (const auto &f : input.files)
            document_->RenameUri(f.oldUri, f.newUri);
        return nlohmann::json::object();
    }

    // ── LSP 3.16: workspace/didDeleteFiles ──────────────────────────────
    auto DidDeleteFiles(const nlohmann::json &params) -> nlohmann::json {
        lsp::DeleteFilesParams input;
        input.Decode(params);
        for (const auto &f : input.files)
            document_->Erase(f.uri);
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
            for (const auto &[uri, entry] : document_->GetAllEntries()) {
                auto edits = language_->RenameFileLinks(uri, f.oldUri, f.newUri, entry.text);
                if (!edits.empty()) {
                    auto &dst = edit.changes[uri];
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

    // 递归将 DocumentSymbol 层次展平为 SymbolInformation（供 workspace/symbol 使用）
    static void flattenSymbols(const std::vector<lsp::DocumentSymbol> &syms,
                               const std::string                      &uri,
                               const std::string                      &query,
                               nlohmann::json                         &out) {
        for (auto sym : syms) {  // 按值拷贝以调用非 const Encode()
            bool match = query.empty() || sym.name.find(query) != std::string::npos;
            if (match) {
                nlohmann::json info;
                info["name"]     = sym.name;
                info["kind"]     = static_cast<int>(sym.kind);
                info["location"] = nlohmann::json{{"uri", uri}, {"range", sym.range.Encode()}};
                out.push_back(std::move(info));
            }
            flattenSymbols(sym.children, uri, query, out);
        }
    }
};
}  // namespace application
