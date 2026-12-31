#pragma once

// 解析器端口：domain 层通过该接口访问 DOT 语法树分析能力

#include "domain/value_object/parser_types.hpp"
#include "protocol/lsp/language.hpp"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace domain::port {

// Tree 为不透明语法树句柄；具体表示由基础设施层实现解释。
class Parser {
public:
    using Tree = std::shared_ptr<void>;

    virtual ~Parser() = default;

    [[nodiscard]] virtual auto Parse(std::string_view source) const -> Tree = 0;

    [[nodiscard]] virtual auto GetIdentifiers(const Tree &tree, std::string_view source) const
        -> std::vector<value_object::IdentifierOccurrence>
        = 0;

    [[nodiscard]] virtual auto
    IdentifierAt(const Tree &tree, std::string_view source, uint32_t line, uint32_t col) const
        -> std::optional<value_object::IdentifierOccurrence>
        = 0;

    [[nodiscard]] virtual auto GetErrors(const Tree &tree, std::string_view source) const
        -> std::vector<lsp::Diagnostic>
        = 0;

    [[nodiscard]] virtual auto SemanticTokens(const Tree &tree, std::string_view source) const -> std::vector<uint32_t>
        = 0;

    [[nodiscard]] virtual auto GetUniqueNodeNames(const Tree &tree, std::string_view source) const
        -> std::vector<std::string>
        = 0;

    [[nodiscard]] virtual auto GetDocumentSymbols(const Tree &tree, std::string_view source) const
        -> std::vector<value_object::SymbolEntry>
        = 0;

    [[nodiscard]] virtual auto GetFoldingRanges(const Tree &tree, std::string_view source) const
        -> std::vector<value_object::FoldingEntry>
        = 0;

    [[nodiscard]] virtual auto GetAncestorChain(const Tree &tree, uint32_t line, uint32_t col) const
        -> std::vector<value_object::AncestorRange>
        = 0;

    [[nodiscard]] virtual auto GetAttributeLinks(const Tree &tree, std::string_view source) const
        -> std::vector<value_object::LinkEntry>
        = 0;

    [[nodiscard]] virtual auto GetColorAttributes(const Tree &tree, std::string_view source) const
        -> std::vector<value_object::ColorEntry>
        = 0;

    [[nodiscard]] virtual auto GetGraphStats(const Tree &tree, std::string_view source) const
        -> value_object::GraphStats
        = 0;

    [[nodiscard]] virtual auto GetEdges(const Tree &tree, std::string_view source) const
        -> std::vector<value_object::EdgeEntry>
        = 0;

    [[nodiscard]] virtual auto DetectCompletionContext(std::string_view source, uint32_t line, uint32_t col) const
        -> value_object::CompletionInfo
        = 0;
};

}  // namespace domain::port
