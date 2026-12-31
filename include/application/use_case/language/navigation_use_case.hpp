#pragma once

// 导航、符号与重命名用例

#include "application/use_case/context.hpp"

namespace application::use_case::language {

class NavigationUseCase {
public:
    explicit NavigationUseCase(Context &ctx) : ctx_(ctx) {}

    auto Rename(const nlohmann::json &params) -> nlohmann::json {
        lsp::RenameParams input;
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;
        auto name = ctx_.language_->IdentifierAtPos(static_cast<uint32_t>(input.position.line),
                                               static_cast<uint32_t>(input.position.character),
                                               doc->text);
        if (!name)
            return nullptr;
        lsp::WorkspaceEdit edit;
        for (const auto &wd : ctx_.CollectWorkspaceDocuments()) {
            auto edits = ctx_.language_->RenameByName(*name, input.newName, wd.text);
            if (!edits.empty())
                edit.changes[wd.uri] = std::move(edits);
        }
        return edit.Encode();
    }

    auto PrepareRename(const nlohmann::json &params) -> nlohmann::json {
        lsp::PrepareRenameParams input;
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;
        auto result = ctx_.language_->PrepareRename(static_cast<uint32_t>(input.position.line),
                                               static_cast<uint32_t>(input.position.character),
                                               doc->text);
        if (!result)
            return nullptr;
        // 返回 { range, placeholder }
        return nlohmann::json{{"range", result->first.Encode()}, {"placeholder", result->second}};
    }

    auto DocumentSymbol(const nlohmann::json &params) -> nlohmann::json {
        lsp::DocumentSymbolParams input;
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();
        auto           syms = ctx_.language_->DocumentSymbols(doc->text);
        nlohmann::json arr  = nlohmann::json::array();
        if (ctx_.clientHierarchicalSymbols_) {
            for (auto &sym : syms)
                arr.push_back(sym.Encode());
        } else {
            // 客户端不支持分层 DocumentSymbol 时退回扁平 SymbolInformation[]
            ctx_.flattenSymbols(syms, input.textDocument.uri, "", arr);
        }
        return arr;
    }

    auto FoldingRange(const nlohmann::json &params) -> nlohmann::json {
        lsp::FoldingRangeParams input;
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();
        auto           ranges = ctx_.language_->FoldingRanges(doc->text);
        nlohmann::json arr    = nlohmann::json::array();
        for (auto &r : ranges)
            arr.push_back(r.Encode());
        return arr;
    }

    auto SelectionRange(const nlohmann::json &params) -> nlohmann::json {
        lsp::SelectionRangeParams input;
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();
        auto           ranges = ctx_.language_->SelectionRanges(input.positions, doc->text);
        nlohmann::json arr    = nlohmann::json::array();
        for (auto &r : ranges)
            arr.push_back(r.Encode());
        return arr;
    }

    auto Hover(const nlohmann::json &params) -> nlohmann::json {
        lsp::HoverParams input;
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;
        return ctx_.language_
            ->Hover(static_cast<uint32_t>(input.position.line),
                    static_cast<uint32_t>(input.position.character),
                    doc->text,
                    ctx_.clientHoverMarkupKind_)
            .Encode();
    }

    auto Definition(const nlohmann::json &params) -> nlohmann::json {
        lsp::DefinitionParams input;
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;
        auto locs = ctx_.language_->Definition(static_cast<uint32_t>(input.position.line),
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
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;
        auto           hls = ctx_.language_->DocumentHighlight(static_cast<uint32_t>(input.position.line),
                                                static_cast<uint32_t>(input.position.character),
                                                doc->text);
        nlohmann::json arr = nlohmann::json::array();
        for (auto &hl : hls)
            arr.push_back(hl.Encode());
        return arr;
    }

    auto References(const nlohmann::json &params) -> nlohmann::json {
        lsp::ReferenceParams input;
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;
        auto name = ctx_.language_->IdentifierAtPos(static_cast<uint32_t>(input.position.line),
                                               static_cast<uint32_t>(input.position.character),
                                               doc->text);
        if (!name)
            return nlohmann::json::array();
        nlohmann::json arr = nlohmann::json::array();
        for (const auto &wd : ctx_.CollectWorkspaceDocuments()) {
            // 声明视为请求所在文档内的首次出现；其他文档中的同名出现都算引用。
            const bool includeDeclaration = input.context.includeDeclaration || wd.uri != input.textDocument.uri;
            for (auto &loc : ctx_.language_->ReferencesByName(*name, wd.uri, wd.text, includeDeclaration))
                arr.push_back(loc.Encode());
        }
        return arr;
    }

    auto LinkedEditingRange(const nlohmann::json &params) -> nlohmann::json {
        lsp::LinkedEditingRangeParams input;
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;
        return ctx_.language_
            ->LinkedEditingRange(static_cast<uint32_t>(input.position.line),
                                 static_cast<uint32_t>(input.position.character),
                                 doc->text)
            .Encode();
    }

    auto Moniker(const nlohmann::json &params) -> nlohmann::json {
        lsp::MonikerParams input;
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;
        auto monikers = ctx_.language_->Monikers(static_cast<uint32_t>(input.position.line),
                                            static_cast<uint32_t>(input.position.character),
                                            doc->text);
        if (monikers.empty())
            return nullptr;
        nlohmann::json arr = nlohmann::json::array();
        for (auto &m : monikers)
            arr.push_back(m.Encode());
        return arr;
    }

    auto PrepareCallHierarchy(const nlohmann::json &params) -> nlohmann::json {
        lsp::CallHierarchyPrepareParams input;
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;
        auto items = ctx_.language_->PrepareCallHierarchy(static_cast<uint32_t>(input.position.line),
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
        for (const auto &wd : ctx_.CollectWorkspaceDocuments()) {
            auto incoming = ctx_.language_->CallHierarchyIncoming(input.item, wd.uri, wd.text);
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
        for (const auto &wd : ctx_.CollectWorkspaceDocuments()) {
            auto outgoing = ctx_.language_->CallHierarchyOutgoing(input.item, wd.uri, wd.text);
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

    auto PrepareTypeHierarchy(const nlohmann::json &params) -> nlohmann::json {
        lsp::TypeHierarchyPrepareParams input;
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;
        auto items = ctx_.language_->PrepareTypeHierarchy(static_cast<uint32_t>(input.position.line),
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
        auto text = ctx_.FindDocumentText(input.item.uri);
        if (!text)
            return nlohmann::json::array();
        auto           items = ctx_.language_->TypeHierarchySupertypes(input.item, input.item.uri, *text);
        nlohmann::json arr   = nlohmann::json::array();
        for (auto &item : items)
            arr.push_back(item.Encode());
        return arr;
    }

    auto TypeHierarchySubtypes(const nlohmann::json &params) -> nlohmann::json {
        lsp::TypeHierarchySubtypesParams input;
        input.Decode(params);
        auto text = ctx_.FindDocumentText(input.item.uri);
        if (!text)
            return nlohmann::json::array();
        auto           items = ctx_.language_->TypeHierarchySubtypes(input.item, input.item.uri, *text);
        nlohmann::json arr   = nlohmann::json::array();
        for (auto &item : items)
            arr.push_back(item.Encode());
        return arr;
    }

private:
    Context &ctx_;
};

}  // namespace application::use_case::language
