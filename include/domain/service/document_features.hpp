#pragma once

// 文档符号、折叠、选区、inlay hint、code lens、document link

#include "domain/service/language_support.hpp"

namespace domain::service {

class DocumentFeatures : public virtual LanguageSupport {
protected:
    DocumentFeatures() = default;

public:
    auto InlineValues(const std::string &text, const lsp::Range &range) -> std::vector<lsp::InlineValueText> {
        auto                              tree  = parseCached(text);
        auto                              stats = parser_->GetGraphStats(tree, text);
        std::vector<lsp::InlineValueText> result;
        if (stats.graphType.empty())
            return result;
        auto startLine = static_cast<uint32_t>(range.start.line);
        auto endLine   = static_cast<uint32_t>(range.end.line);
        if (stats.headerLine < startLine || stats.headerLine > endLine)
            return result;
        auto lines = splitLines(text);
        if (stats.headerLine >= lines.size())
            return result;
        lsp::InlineValueText value;
        value.range.start = toLspPos(text, stats.headerLine, static_cast<uint32_t>(lines[stats.headerLine].size()));
        value.range.end   = value.range.start;
        value.text = "  // " + std::to_string(stats.nodeCount) + " node" + (stats.nodeCount != 1 ? "s" : "") + ", "
                   + std::to_string(stats.edgeCount) + " edge" + (stats.edgeCount != 1 ? "s" : "");
        result.push_back(std::move(value));
        return result;
    }

    auto DocumentSymbols(const std::string &text) -> std::vector<lsp::DocumentSymbol> {
        auto                             tree    = parseCached(text);
        auto                             entries = parser_->GetDocumentSymbols(tree, text);
        std::vector<lsp::DocumentSymbol> result;
        result.reserve(entries.size());
        for (auto &e : entries)
            result.push_back(toDocSymbol(e, text));
        return result;
    }

    auto FoldingRanges(const std::string &text) -> std::vector<lsp::FoldingRange> {
        auto                           tree    = parseCached(text);
        auto                           entries = parser_->GetFoldingRanges(tree, text);
        std::vector<lsp::FoldingRange> result;
        result.reserve(entries.size());
        for (const auto &e : entries) {
            lsp::FoldingRange fr;
            fr.startLine = e.startLine;
            fr.endLine   = e.endLine;
            fr.kind      = e.isComment ? lsp::FoldingRangeKind::Comment : lsp::FoldingRangeKind::Region;
            result.push_back(fr);
        }
        return result;
    }

    auto SelectionRanges(const std::vector<lsp::Position> &positions, const std::string &text)
        -> std::vector<lsp::SelectionRange> {
        auto                             tree = parseCached(text);
        std::vector<lsp::SelectionRange> result;
        result.reserve(positions.size());
        for (const auto &pos : positions) {
            const uint32_t                       line    = static_cast<uint32_t>(pos.line);
            const uint32_t                       byteCol = toByteCol(text, line, static_cast<uint32_t>(pos.character));
            auto                                 chain   = parser_->GetAncestorChain(tree, line, byteCol);
            std::shared_ptr<lsp::SelectionRange> cur;
            for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
                auto next    = std::make_shared<lsp::SelectionRange>();
                next->range  = toLspRange(text, it->startLine, it->startChar, it->endLine, it->endChar);
                next->parent = cur;
                cur          = next;
            }
            if (cur) {
                result.push_back(*cur);
            } else {
                lsp::SelectionRange sr;
                sr.range.start = pos;
                sr.range.end   = pos;
                result.push_back(sr);
            }
        }
        return result;
    }

    auto InlayHints(const std::string &text, const lsp::Range &range) -> std::vector<lsp::InlayHint> {
        auto                        tree  = parseCached(text);
        auto                        stats = parser_->GetGraphStats(tree, text);
        std::vector<lsp::InlayHint> result;
        if (stats.graphType.empty())
            return result;
        auto startLine = static_cast<uint32_t>(range.start.line);
        auto endLine   = static_cast<uint32_t>(range.end.line);
        if (stats.headerLine < startLine || stats.headerLine > endLine)
            return result;
        auto lines = splitLines(text);
        if (stats.headerLine >= lines.size())
            return result;
        lsp::InlayHint hint;
        hint.position = toLspPos(text, stats.headerLine, static_cast<uint32_t>(lines[stats.headerLine].size()));
        hint.label    = "  // " + std::to_string(stats.nodeCount) + " node" + (stats.nodeCount != 1 ? "s" : "") + ", "
                   + std::to_string(stats.edgeCount) + " edge" + (stats.edgeCount != 1 ? "s" : "");
        hint.kind        = lsp::InlayHintKind::Parameter;
        hint.paddingLeft = true;
        result.push_back(std::move(hint));
        return result;
    }

    auto CodeLens(const std::string &text) -> std::vector<lsp::CodeLens> {
        auto                       tree  = parseCached(text);
        auto                       stats = parser_->GetGraphStats(tree, text);
        std::vector<lsp::CodeLens> result;
        if (stats.graphType.empty())
            return result;
        auto makeRange = [&]() -> lsp::Range {
            return toLspRange(text,
                              stats.headerLine,
                              stats.headerChar,
                              stats.headerLine,
                              stats.headerChar + static_cast<uint32_t>(stats.graphType.size()));
        };
        {
            lsp::CodeLens lens;
            lens.range           = makeRange();
            lens.command.title   = "✓ Validate";
            lens.command.command = "dot-ls.validate";
            result.push_back(lens);
        }
        {
            lsp::CodeLens lens;
            lens.range           = makeRange();
            lens.command.title   = "⚙ Format";
            lens.command.command = "dot-ls.formatDocument";
            result.push_back(lens);
        }
        return result;
    }

    auto DocumentLinks(const std::string &docUri, const std::string &text) -> std::vector<lsp::DocumentLink> {
        auto                           tree    = parseCached(text);
        auto                           entries = parser_->GetAttributeLinks(tree, text);
        std::vector<lsp::DocumentLink> result;
        const auto                     docPath = uriToPath(docUri);
        const auto docDir = docPath ? docPath->parent_path().lexically_normal() : std::filesystem::path{};
        for (const auto &e : entries) {
            lsp::DocumentLink dl;
            dl.range = toLspRange(text, e.startLine, e.startChar, e.endLine, e.endChar);
            if (e.attrName == "URL" || e.attrName == "url") {
                dl.target  = e.value;
                dl.tooltip = "Open URL: " + e.value;
            } else {
                if (e.value.find("://") != std::string::npos) {
                    dl.target = e.value;
                } else if (docPath) {
                    const std::filesystem::path valuePath(e.value);
                    const std::filesystem::path resolved = valuePath.is_absolute()
                                                             ? valuePath.lexically_normal()
                                                             : (docDir / valuePath).lexically_normal();
                    dl.target                            = pathToUri(resolved);
                } else {
                    dl.target = e.value;
                }
                dl.tooltip = "Open image: " + e.value;
            }
            result.push_back(std::move(dl));
        }
        return result;
    }
};

}  // namespace domain::service
