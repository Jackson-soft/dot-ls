#pragma once

// 调用层级与类型层级

#include "domain/service/language_support.hpp"

namespace domain::service {

class HierarchyFeatures : public virtual LanguageSupport {
protected:
    HierarchyFeatures() = default;

public:
    auto PrepareCallHierarchy(uint32_t line, uint32_t col, const std::string &uri, const std::string &text)
        -> std::vector<lsp::CallHierarchyItem> {
        auto           tree    = parseCached(text);
        const uint32_t byteCol = toByteCol(text, line, col);
        const auto     atPos   = parser_->IdentifierAt(tree, text, line, byteCol);
        if (!atPos)
            return {};
        lsp::CallHierarchyItem item;
        item.name   = atPos->name;
        item.kind   = lsp::SymbolKind::Variable;
        item.detail = "DOT identifier";
        item.uri    = uri;
        item.range
            = toLspRange(text, atPos->startLine, atPos->startChar, atPos->startLine, atPos->startChar + atPos->length);
        item.selectionRange = item.range;
        return {std::move(item)};
    }

    auto PrepareTypeHierarchy(uint32_t line, uint32_t col, const std::string &uri, const std::string &text)
        -> std::vector<lsp::TypeHierarchyItem> {
        auto           tree    = parseCached(text);
        const uint32_t byteCol = toByteCol(text, line, col);
        const auto     atPos   = parser_->IdentifierAt(tree, text, line, byteCol);
        if (!atPos)
            return {};
        lsp::TypeHierarchyItem item;
        item.name   = atPos->name;
        item.kind   = lsp::SymbolKind::Class;
        item.detail = "DOT identifier";
        item.uri    = uri;
        item.range
            = toLspRange(text, atPos->startLine, atPos->startChar, atPos->startLine, atPos->startChar + atPos->length);
        item.selectionRange = item.range;
        return {std::move(item)};
    }

    auto CallHierarchyIncoming(const lsp::CallHierarchyItem &item, const std::string &uri, const std::string &text)
        -> nlohmann::json {
        nlohmann::json arr   = nlohmann::json::array();
        auto           edges = parser_->GetEdges(parseCached(text), text);
        for (const auto &e : edges) {
            if (e.toName != item.name)
                continue;
            lsp::CallHierarchyItem from;
            from.name           = e.fromName;
            from.kind           = lsp::SymbolKind::Variable;
            from.uri            = uri;
            from.range          = toLspRange(text, e.fromLine, e.fromChar, e.fromEndLine, e.fromEndChar);
            from.selectionRange = from.range;
            nlohmann::json call;
            call["from"]       = from.Encode();
            call["fromRanges"] = nlohmann::json::array(
                {toLspRange(text, e.fromLine, e.fromChar, e.fromEndLine, e.fromEndChar).Encode()});
            arr.push_back(std::move(call));
        }
        return arr;
    }

    auto CallHierarchyOutgoing(const lsp::CallHierarchyItem &item, const std::string &uri, const std::string &text)
        -> nlohmann::json {
        nlohmann::json arr   = nlohmann::json::array();
        auto           edges = parser_->GetEdges(parseCached(text), text);
        for (const auto &e : edges) {
            if (e.fromName != item.name)
                continue;
            lsp::CallHierarchyItem to;
            to.name           = e.toName;
            to.kind           = lsp::SymbolKind::Variable;
            to.uri            = uri;
            to.range          = toLspRange(text, e.toLine, e.toChar, e.toEndLine, e.toEndChar);
            to.selectionRange = to.range;
            nlohmann::json call;
            call["to"]         = to.Encode();
            call["fromRanges"] = nlohmann::json::array(
                {toLspRange(text, e.fromLine, e.fromChar, e.fromEndLine, e.fromEndChar).Encode()});
            arr.push_back(std::move(call));
        }
        return arr;
    }

    auto TypeHierarchySupertypes(const lsp::TypeHierarchyItem &item, const std::string &uri, const std::string &text)
        -> std::vector<lsp::TypeHierarchyItem> {
        auto        entries = parser_->GetDocumentSymbols(parseCached(text), text);
        const auto *target = findSymbolEntry(entries, item.name, static_cast<uint32_t>(item.selectionRange.start.line));
        std::vector<lsp::TypeHierarchyItem> result;
        if (!target)
            return result;
        const auto *parent = findSymbolParent(entries, target);
        if (parent && parent->kind == 3)  // subgraph
            result.push_back(toTypeHierarchyItem(*parent, uri, text));
        return result;
    }

    auto TypeHierarchySubtypes(const lsp::TypeHierarchyItem &item, const std::string &uri, const std::string &text)
        -> std::vector<lsp::TypeHierarchyItem> {
        auto        entries = parser_->GetDocumentSymbols(parseCached(text), text);
        const auto *target = findSymbolEntry(entries, item.name, static_cast<uint32_t>(item.selectionRange.start.line));
        std::vector<lsp::TypeHierarchyItem> result;
        if (!target)
            return result;
        for (const auto &child : target->children) {
            if (child.kind == 3)  // subgraph
                result.push_back(toTypeHierarchyItem(child, uri, text));
        }
        return result;
    }
};

}  // namespace domain::service
