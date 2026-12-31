#pragma once

// 导航、hover、引用、重命名

#include "domain/service/language_support.hpp"

namespace domain::service {

class NavigationFeatures : public virtual LanguageSupport {
protected:
    NavigationFeatures() = default;

public:
    auto Monikers(uint32_t line, uint32_t col, const std::string &text) -> std::vector<lsp::Moniker> {
        auto           tree    = parseCached(text);
        const uint32_t byteCol = toByteCol(text, line, col);
        const auto     atPos   = parser_->IdentifierAt(tree, text, line, byteCol);
        if (!atPos)
            return {};
        lsp::Moniker moniker;
        moniker.scheme     = "dot-ls";
        moniker.identifier = atPos->name;
        moniker.unique     = "document";
        moniker.kind       = "local";
        return {std::move(moniker)};
    }

    auto Hover(uint32_t line, uint32_t col, const std::string &text, std::string_view markupKind = "markdown")
        -> lsp::Hover {
        const uint32_t    byteCol = toByteCol(text, line, col);
        const std::string word    = wordAt(text, line, byteCol);
        if (word.empty())
            return {};
        const auto &docs = catalog::HoverDocs();
        const auto  it   = docs.find(word);
        if (it == docs.end())
            return {};
        lsp::Hover result;
        const bool plaintext  = markupKind == "plaintext";
        result.contents.kind  = plaintext ? "plaintext" : "markdown";
        result.contents.value = plaintext ? MarkdownToPlainText(it->second) : it->second;
        return result;
    }

    auto LinkedEditingRange(uint32_t line, uint32_t col, const std::string &text) -> lsp::LinkedEditingRanges {
        auto           tree    = parseCached(text);
        const uint32_t byteCol = toByteCol(text, line, col);
        auto           atPos   = parser_->IdentifierAt(tree, text, line, byteCol);
        if (!atPos)
            return {};
        lsp::LinkedEditingRanges result;
        for (const auto &id : parser_->GetIdentifiers(tree, text)) {
            if (id.name != atPos->name)
                continue;
            result.ranges.push_back(
                toLspRange(text, id.startLine, id.startChar, id.startLine, id.startChar + id.length));
        }
        return result;
    }

    auto Definition(uint32_t line, uint32_t col, const std::string &uri, const std::string &text)
        -> std::vector<lsp::Location> {
        auto           tree    = parseCached(text);
        const uint32_t byteCol = toByteCol(text, line, col);
        auto           atPos   = parser_->IdentifierAt(tree, text, line, byteCol);
        if (!atPos)
            return {};
        for (const auto &id : parser_->GetIdentifiers(tree, text)) {
            if (id.name != atPos->name)
                continue;
            lsp::Location loc;
            loc.uri   = uri;
            loc.range = toLspRange(text, id.startLine, id.startChar, id.startLine, id.startChar + id.length);
            return {std::move(loc)};
        }
        return {};
    }

    auto DocumentHighlight(uint32_t line, uint32_t col, const std::string &text)
        -> std::vector<lsp::DocumentHighlight> {
        auto           tree    = parseCached(text);
        const uint32_t byteCol = toByteCol(text, line, col);
        auto           atPos   = parser_->IdentifierAt(tree, text, line, byteCol);
        if (!atPos)
            return {};
        std::vector<lsp::DocumentHighlight> result;
        for (const auto &id : parser_->GetIdentifiers(tree, text)) {
            if (id.name != atPos->name)
                continue;
            lsp::DocumentHighlight hl;
            hl.kind  = lsp::DocumentHighlightKind::Text;
            hl.range = toLspRange(text, id.startLine, id.startChar, id.startLine, id.startChar + id.length);
            result.push_back(std::move(hl));
        }
        return result;
    }

    auto References(uint32_t line, uint32_t col, const std::string &uri, const std::string &text)
        -> std::vector<lsp::Location> {
        auto           tree    = parseCached(text);
        const uint32_t byteCol = toByteCol(text, line, col);
        auto           atPos   = parser_->IdentifierAt(tree, text, line, byteCol);
        if (!atPos)
            return {};
        std::vector<lsp::Location> result;
        for (const auto &id : parser_->GetIdentifiers(tree, text)) {
            if (id.name != atPos->name)
                continue;
            lsp::Location loc;
            loc.uri   = uri;
            loc.range = toLspRange(text, id.startLine, id.startChar, id.startLine, id.startChar + id.length);
            result.push_back(std::move(loc));
        }
        return result;
    }

    auto IdentifierAtPos(uint32_t line, uint32_t col, const std::string &text) -> std::optional<std::string> {
        auto           tree    = parseCached(text);
        const uint32_t byteCol = toByteCol(text, line, col);
        const auto     atPos   = parser_->IdentifierAt(tree, text, line, byteCol);
        if (!atPos)
            return std::nullopt;
        return atPos->name;
    }

    auto ReferencesByName(const std::string &name,
                          const std::string &uri,
                          const std::string &text,
                          bool               includeDeclaration = true) -> std::vector<lsp::Location> {
        auto                       tree = parseCached(text);
        std::vector<lsp::Location> result;
        bool                       first = true;
        for (const auto &id : parser_->GetIdentifiers(tree, text)) {
            if (id.name != name)
                continue;
            if (first) {
                first = false;
                if (!includeDeclaration)
                    continue;  // 首个出现视为声明，includeDeclaration=false 时排除
            }
            lsp::Location loc;
            loc.uri   = uri;
            loc.range = toLspRange(text, id.startLine, id.startChar, id.startLine, id.startChar + id.length);
            result.push_back(std::move(loc));
        }
        return result;
    }

    auto RenameByName(const std::string &name, const std::string &newName, const std::string &text)
        -> std::vector<lsp::TextEdit> {
        auto                       tree = parseCached(text);
        std::vector<lsp::TextEdit> edits;
        for (const auto &id : parser_->GetIdentifiers(tree, text)) {
            if (id.name != name)
                continue;
            lsp::TextEdit te;
            te.range   = toLspRange(text, id.startLine, id.startChar, id.startLine, id.startChar + id.length);
            te.newText = newName;
            edits.push_back(std::move(te));
        }
        return edits;
    }

    auto PrepareRename(uint32_t line, uint32_t col, const std::string &text)
        -> std::optional<std::pair<lsp::Range, std::string>> {
        auto           tree    = parseCached(text);
        const uint32_t byteCol = toByteCol(text, line, col);
        const auto     atPos   = parser_->IdentifierAt(tree, text, line, byteCol);
        if (!atPos)
            return std::nullopt;
        auto range
            = toLspRange(text, atPos->startLine, atPos->startChar, atPos->startLine, atPos->startChar + atPos->length);
        return std::make_pair(range, atPos->name);
    }

    auto
    Rename(uint32_t line, uint32_t col, const std::string &uri, const std::string &newName, const std::string &text)
        -> lsp::WorkspaceEdit {
        lsp::WorkspaceEdit edit;
        auto               tree    = parseCached(text);
        const uint32_t     byteCol = toByteCol(text, line, col);
        const auto         atPos   = parser_->IdentifierAt(tree, text, line, byteCol);
        if (!atPos)
            return edit;
        std::vector<lsp::TextEdit> edits;
        for (const auto &id : parser_->GetIdentifiers(tree, text)) {
            if (id.name != atPos->name)
                continue;
            lsp::TextEdit te;
            te.range   = toLspRange(text, id.startLine, id.startChar, id.startLine, id.startChar + id.length);
            te.newText = newName;
            edits.push_back(std::move(te));
        }
        if (!edits.empty())
            edit.changes[uri] = std::move(edits);
        return edit;
    }

protected:
    static auto MarkdownToPlainText(std::string_view md) -> std::string {
        std::string out;
        out.reserve(md.size());
        for (std::size_t i = 0; i < md.size(); ++i) {
            if (md.compare(i, 3, "```") == 0) {
                i += 2;
                // 跳过代码围栏后的 info string（如 dot），保留其后的换行
                while (i + 1 < md.size() && md[i + 1] != '\n' && md[i + 1] != '\r')
                    ++i;
                continue;
            }
            if (md[i] == '*' && i + 1 < md.size() && md[i + 1] == '*') {
                ++i;
                continue;
            }
            if (md[i] == '`')
                continue;
            out.push_back(md[i]);
        }
        return out;
    }
};

}  // namespace domain::service
