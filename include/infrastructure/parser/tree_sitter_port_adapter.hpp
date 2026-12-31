#pragma once

// domain::port::Parser 的 Tree-sitter 适配器实现

#include "domain/port/parser.hpp"
#include "infrastructure/parser/tree_sitter_adapter.hpp"

namespace infrastructure::parser {

class TreeSitterAdapter final : public domain::port::Parser {
public:
    [[nodiscard]] auto Parse(std::string_view source) const -> Tree override {
        auto tree = ts_.Parse(source);
        if (!tree)
            return {};
        return Tree(tree.release(), [](void *p) {
            ts_tree_delete(static_cast<TSTree *>(p));
        });
    }

    [[nodiscard]] auto GetIdentifiers(const Tree &tree, std::string_view source) const
        -> std::vector<domain::value_object::IdentifierOccurrence> override {
        return ts_.GetIdentifiers(Raw(tree), source);
    }

    [[nodiscard]] auto IdentifierAt(const Tree &tree, std::string_view source, uint32_t line, uint32_t col) const
        -> std::optional<domain::value_object::IdentifierOccurrence> override {
        return ts_.IdentifierAt(Raw(tree), source, line, col);
    }

    [[nodiscard]] auto GetErrors(const Tree &tree, std::string_view source) const
        -> std::vector<lsp::Diagnostic> override {
        return ts_.GetErrors(Raw(tree), source);
    }

    [[nodiscard]] auto SemanticTokens(const Tree &tree, std::string_view source) const
        -> std::vector<uint32_t> override {
        return ts_.SemanticTokens(Raw(tree), source);
    }

    [[nodiscard]] auto GetUniqueNodeNames(const Tree &tree, std::string_view source) const
        -> std::vector<std::string> override {
        return ts_.GetUniqueNodeNames(Raw(tree), source);
    }

    [[nodiscard]] auto GetDocumentSymbols(const Tree &tree, std::string_view source) const
        -> std::vector<domain::value_object::SymbolEntry> override {
        return ts_.GetDocumentSymbols(Raw(tree), source);
    }

    [[nodiscard]] auto GetFoldingRanges(const Tree &tree, std::string_view source) const
        -> std::vector<domain::value_object::FoldingEntry> override {
        return ts_.GetFoldingRanges(Raw(tree), source);
    }

    [[nodiscard]] auto GetAncestorChain(const Tree &tree, uint32_t line, uint32_t col) const
        -> std::vector<domain::value_object::AncestorRange> override {
        return ts_.GetAncestorChain(Raw(tree), line, col);
    }

    [[nodiscard]] auto GetAttributeLinks(const Tree &tree, std::string_view source) const
        -> std::vector<domain::value_object::LinkEntry> override {
        return ts_.GetAttributeLinks(Raw(tree), source);
    }

    [[nodiscard]] auto GetColorAttributes(const Tree &tree, std::string_view source) const
        -> std::vector<domain::value_object::ColorEntry> override {
        return ts_.GetColorAttributes(Raw(tree), source);
    }

    [[nodiscard]] auto GetGraphStats(const Tree &tree, std::string_view source) const
        -> domain::value_object::GraphStats override {
        return ts_.GetGraphStats(Raw(tree), source);
    }

    [[nodiscard]] auto GetEdges(const Tree &tree, std::string_view source) const
        -> std::vector<domain::value_object::EdgeEntry> override {
        return ts_.GetEdges(Raw(tree), source);
    }

    [[nodiscard]] auto DetectCompletionContext(std::string_view source, uint32_t line, uint32_t col) const
        -> domain::value_object::CompletionInfo override {
        return TreeSitter::DetectCompletionContext(source, line, col);
    }

private:
    [[nodiscard]] static auto Raw(const Tree &tree) -> const TSTree * {
        return static_cast<const TSTree *>(tree.get());
    }

    TreeSitter ts_;
};

}  // namespace infrastructure::parser
