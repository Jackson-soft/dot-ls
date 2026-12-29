#pragma once

#include "domain/service/dot_attribute_catalog.hpp"
#include "infra/common/cancel.hpp"
#include "infra/common/text_encoding.hpp"
#include "infra/common/uri.hpp"
#include "infra/config/flag.hpp"
#include "infra/formatter/dot_formatter.hpp"
#include "infra/parser/tree_sitter_adapter.hpp"
#include "protocol/lsp/language.hpp"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <nlohmann/json.hpp>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// 语言功能服务
namespace domain::service {

class Language {
public:
    Language()  = default;
    ~Language() = default;

    // ── 上下文感知代码补全 ─────────────────────────────────────────────────────
    auto Completion(const lsp::CompletionParams &param, const std::string &text) -> lsp::CompletionList {
        const auto *tree = parseCached(text);
        uint32_t    line = static_cast<uint32_t>(param.position.line);
        uint32_t    col  = toByteCol(text, line, static_cast<uint32_t>(param.position.character));
        auto        ctx  = infra::parser::TreeSitter::DetectCompletionContext(text, line, col);

        switch (ctx.kind) {
            case infra::parser::CompletionKind::AttributeName:
                return catalog::AttributeNameCompletions();
            case infra::parser::CompletionKind::AttributeValue:
                return catalog::AttributeValueCompletions(ctx.attrName);
            case infra::parser::CompletionKind::NodeReference:
                return catalog::NodeNameCompletions(ts_, tree, text);
            case infra::parser::CompletionKind::TopLevel:
                return catalog::TopLevelCompletions(ts_, tree, text);
        }
        return {};
    }

    // ── LSP 3.18: Inline Completion（行内补全）──────────────────────────────────
    auto InlineCompletion(const lsp::InlineCompletionParams &param, const std::string &text)
        -> std::vector<lsp::InlineCompletionItem> {
        const auto    *tree    = parseCached(text);
        const uint32_t line    = static_cast<uint32_t>(param.position.line);
        const uint32_t byteCol = toByteCol(text, line, static_cast<uint32_t>(param.position.character));
        auto           ctx     = infra::parser::TreeSitter::DetectCompletionContext(text, line, byteCol);

        lsp::CompletionList completions;
        switch (ctx.kind) {
            case infra::parser::CompletionKind::AttributeName:
                completions = catalog::AttributeNameCompletions();
                break;
            case infra::parser::CompletionKind::AttributeValue:
                completions = catalog::AttributeValueCompletions(ctx.attrName);
                break;
            case infra::parser::CompletionKind::NodeReference:
                completions = catalog::NodeNameCompletions(ts_, tree, text);
                break;
            case infra::parser::CompletionKind::TopLevel:
                completions = catalog::TopLevelCompletions(ts_, tree, text);
                break;
        }

        // 当前行光标前已输入的部分 token，用于构造替换范围
        const auto lineText   = infra::common::LineTextAt(text, line);
        uint32_t   tokenStart = byteCol;
        while (tokenStart > 0 && tokenStart <= lineText.size()) {
            const char ch = lineText[tokenStart - 1];
            if (std::isalnum(static_cast<unsigned char>(ch)) || ch == '_' || ch == '-' || ch == '.')
                --tokenStart;
            else
                break;
        }
        const std::string prefix(lineText.substr(tokenStart, byteCol - tokenStart));

        lsp::Range replaceRange;
        replaceRange.start = toLspPos(text, line, tokenStart);
        replaceRange.end   = toLspPos(text, line, byteCol);

        const bool  hasSelection = param.context.selectedCompletionInfo.has_value();
        const auto *sel          = hasSelection ? &*param.context.selectedCompletionInfo : nullptr;

        std::vector<lsp::InlineCompletionItem> items;
        for (const auto &c : completions.items) {
            // 内联补全只提供纯文本，跳过 snippet 模板
            if (c.insertTextFormat == lsp::InsertTextFormat::Snippet)
                continue;
            std::string candidate = c.insertText.empty() ? c.label : c.insertText;
            if (sel) {
                // 规范要求：存在选中补全项时，内联补全必须扩展其文本并使用相同 range
                if (candidate.rfind(sel->text, 0) != 0)
                    continue;
            } else if (!prefix.empty() && candidate.rfind(prefix, 0) != 0) {
                continue;
            }
            lsp::InlineCompletionItem item;
            item.insertText = std::move(candidate);
            item.filterText = c.label;
            item.range      = sel ? sel->range : replaceRange;
            items.push_back(std::move(item));
            if (items.size() >= 50)
                break;
        }
        return items;
    }

    // ── LSP 3.16: workspace/willRenameFiles —— 更新 image 属性中的文件引用 ──
    auto RenameFileLinks(const std::string &docUri,
                         const std::string &oldUri,
                         const std::string &newUri,
                         const std::string &text) -> std::vector<lsp::TextEdit> {
        const auto oldPath = infra::common::FileUriToPath(oldUri);
        const auto newPath = infra::common::FileUriToPath(newUri);
        const auto docPath = infra::common::FileUriToPath(docUri);
        if (!oldPath || !newPath)
            return {};
        const auto oldNorm = oldPath->lexically_normal();
        const auto newNorm = newPath->lexically_normal();
        const auto docDir  = docPath ? docPath->parent_path().lexically_normal() : std::filesystem::path{};

        auto                       tree = parseCached(text);
        std::vector<lsp::TextEdit> edits;
        for (const auto &e : ts_.GetAttributeLinks(tree, text)) {
            if (e.attrName == "URL" || e.attrName == "url")
                continue;
            if (e.value.find("://") != std::string::npos)
                continue;
            const std::filesystem::path valuePath(e.value);
            const std::filesystem::path resolved = valuePath.is_absolute() ? valuePath : (docDir / valuePath);
            if (resolved.lexically_normal() != oldNorm)
                continue;

            std::string newValue
                = valuePath.is_absolute() ? newNorm.string() : newNorm.lexically_relative(docDir).string();
            const auto lineText = infra::common::LineTextAt(text, e.startLine);
            const bool quoted   = e.startChar < lineText.size() && lineText[e.startChar] == '"';
            if (quoted)
                newValue = "\"" + newValue + "\"";

            lsp::TextEdit te;
            te.range   = toLspRange(text, e.startLine, e.startChar, e.endLine, e.endChar);
            te.newText = std::move(newValue);
            edits.push_back(std::move(te));
        }
        return edits;
    }

    // ── LSP 3.16: workspace/willDeleteFiles —— 移除指向被删文件的 image 属性 ──
    auto RemoveFileLinks(const std::string           &docUri,
                         const std::set<std::string> &deletedPaths,
                         const std::string           &text,
                         const std::set<std::string> &deletedDirs = {}) -> std::vector<lsp::TextEdit> {
        const auto docPath = infra::common::FileUriToPath(docUri);
        if (!docPath)
            return {};
        const auto                 docDir = docPath->parent_path().lexically_normal();
        auto                       tree   = parseCached(text);
        std::vector<lsp::TextEdit> edits;
        for (const auto &e : ts_.GetAttributeLinks(tree, text)) {
            if (e.attrName == "URL" || e.attrName == "url")
                continue;
            if (e.value.find("://") != std::string::npos)
                continue;
            const std::filesystem::path valuePath(e.value);
            const std::filesystem::path resolved
                = (valuePath.is_absolute() ? valuePath : (docDir / valuePath)).lexically_normal();
            const auto resolvedStr = resolved.generic_string();
            bool       matched     = deletedPaths.contains(resolvedStr);
            if (!matched) {
                for (const auto &dir : deletedDirs) {
                    if (resolvedStr == dir) {
                        matched = true;
                        break;
                    }
                    if (resolvedStr.size() > dir.size() && resolvedStr.compare(0, dir.size(), dir) == 0
                        && (dir == "/" || dir.back() == '/' || resolvedStr[dir.size()] == '/')) {
                        matched = true;
                        break;
                    }
                }
            }
            if (!matched)
                continue;
            auto              endLine = e.attrEndLine;
            auto              endChar = e.attrEndChar;
            const std::string lineText(infra::common::LineTextAt(text, endLine));
            std::size_t       pos = endChar;
            while (pos < lineText.size() && (lineText[pos] == ' ' || lineText[pos] == '\t'))
                ++pos;
            // 如果属性后面紧跟分隔符 , 或 ;，一并删除，避免留下前导分隔符导致语法错误
            if (pos < lineText.size() && (lineText[pos] == ',' || lineText[pos] == ';'))
                endChar = static_cast<decltype(endChar)>(pos + 1);
            lsp::TextEdit te;
            te.range   = toLspRange(text, e.attrStartLine, e.attrStartChar, endLine, endChar);
            te.newText = "";
            edits.push_back(std::move(te));
        }
        return edits;
    }

    // ── LSP 3.17: Inline Value（展示图统计）───────────────────────────
    auto InlineValues(const std::string &text, const lsp::Range &range) -> std::vector<lsp::InlineValueText> {
        auto                              tree  = parseCached(text);
        auto                              stats = ts_.GetGraphStats(tree, text);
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

    // ── LSP 3.16: Moniker ──────────────────────────────────────────────
    auto Monikers(uint32_t line, uint32_t col, const std::string &text) -> std::vector<lsp::Moniker> {
        auto           tree    = parseCached(text);
        const uint32_t byteCol = toByteCol(text, line, col);
        const auto     atPos   = ts_.IdentifierAt(tree, text, line, byteCol);
        if (!atPos)
            return {};
        lsp::Moniker moniker;
        moniker.scheme     = "dot-ls";
        moniker.identifier = atPos->name;
        moniker.unique     = "document";
        moniker.kind       = "local";
        return {std::move(moniker)};
    }

    // ── LSP 3.16: Call Hierarchy ──────────────────────────────────────────
    auto PrepareCallHierarchy(uint32_t line, uint32_t col, const std::string &uri, const std::string &text)
        -> std::vector<lsp::CallHierarchyItem> {
        auto           tree    = parseCached(text);
        const uint32_t byteCol = toByteCol(text, line, col);
        const auto     atPos   = ts_.IdentifierAt(tree, text, line, byteCol);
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

    // ── LSP 3.17: Type Hierarchy ──────────────────────────────────────────
    auto PrepareTypeHierarchy(uint32_t line, uint32_t col, const std::string &uri, const std::string &text)
        -> std::vector<lsp::TypeHierarchyItem> {
        auto           tree    = parseCached(text);
        const uint32_t byteCol = toByteCol(text, line, col);
        const auto     atPos   = ts_.IdentifierAt(tree, text, line, byteCol);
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

    // ── LSP 3.16: Call Hierarchy 真实数据（基于边）────────────────────────
    auto CallHierarchyIncoming(const lsp::CallHierarchyItem &item, const std::string &uri, const std::string &text)
        -> nlohmann::json {
        nlohmann::json arr   = nlohmann::json::array();
        auto           edges = ts_.GetEdges(parseCached(text), text);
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
        auto           edges = ts_.GetEdges(parseCached(text), text);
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

    // ── LSP 3.17: Type Hierarchy 真实数据（基于 subgraph 嵌套）───────────────
    auto TypeHierarchySupertypes(const lsp::TypeHierarchyItem &item, const std::string &uri, const std::string &text)
        -> std::vector<lsp::TypeHierarchyItem> {
        auto        entries = ts_.GetDocumentSymbols(parseCached(text), text);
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
        auto        entries = ts_.GetDocumentSymbols(parseCached(text), text);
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

    // ── Hover ────────────────────────────────────────────────────────────────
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

    // ── SignatureHelp（属性值上下文：= 触发后列出合法取值）──────────────────
    auto SignatureHelp(uint32_t line, uint32_t col, const std::string &text) -> lsp::SignatureHelp {
        const uint32_t byteCol = toByteCol(text, line, col);
        auto           ctx     = infra::parser::TreeSitter::DetectCompletionContext(text, line, byteCol);
        if (ctx.kind != infra::parser::CompletionKind::AttributeValue || ctx.attrName.empty())
            return {};
        auto completions = catalog::AttributeValueCompletions(ctx.attrName);
        if (completions.items.empty())
            return {};

        // 构造 signature label: "attrName = val1 | val2 | ..."
        std::string                            sigLabel = ctx.attrName + " =";
        std::vector<lsp::ParameterInformation> params;
        params.reserve(completions.items.size());
        for (const auto &item : completions.items) {
            // 直接 append 而非 "a + b" 拼接临时字符串，避免每个候选值都构造一次临时 std::string
            sigLabel += " | ";
            sigLabel += item.label;
            lsp::ParameterInformation p;
            p.label = item.label;
            params.push_back(std::move(p));
        }

        lsp::SignatureInformation sig;
        sig.label           = std::move(sigLabel);
        sig.documentation   = "Valid values for the `" + ctx.attrName + "` attribute";
        sig.parameters      = std::move(params);
        sig.activeParameter = 0u;

        lsp::SignatureHelp result;
        result.signatures.push_back(std::move(sig));
        result.activeSignature = 0u;
        result.activeParameter = 0u;
        return result;
    }

    // ── LinkedEditingRange（同名标识符联动编辑范围）──────────────────────────
    auto LinkedEditingRange(uint32_t line, uint32_t col, const std::string &text) -> lsp::LinkedEditingRanges {
        auto           tree    = parseCached(text);
        const uint32_t byteCol = toByteCol(text, line, col);
        auto           atPos   = ts_.IdentifierAt(tree, text, line, byteCol);
        if (!atPos)
            return {};
        lsp::LinkedEditingRanges result;
        for (const auto &id : ts_.GetIdentifiers(tree, text)) {
            if (id.name != atPos->name)
                continue;
            result.ranges.push_back(
                toLspRange(text, id.startLine, id.startChar, id.startLine, id.startChar + id.length));
        }
        return result;
    }

    // ── Definition（首次出现位置）────────────────────────────────────────────
    auto Definition(uint32_t line, uint32_t col, const std::string &uri, const std::string &text)
        -> std::vector<lsp::Location> {
        auto           tree    = parseCached(text);
        const uint32_t byteCol = toByteCol(text, line, col);
        auto           atPos   = ts_.IdentifierAt(tree, text, line, byteCol);
        if (!atPos)
            return {};
        for (const auto &id : ts_.GetIdentifiers(tree, text)) {
            if (id.name != atPos->name)
                continue;
            lsp::Location loc;
            loc.uri   = uri;
            loc.range = toLspRange(text, id.startLine, id.startChar, id.startLine, id.startChar + id.length);
            return {std::move(loc)};
        }
        return {};
    }

    // ── Document Highlight（所有同名标识符）─────────────────────────────────
    auto DocumentHighlight(uint32_t line, uint32_t col, const std::string &text)
        -> std::vector<lsp::DocumentHighlight> {
        auto           tree    = parseCached(text);
        const uint32_t byteCol = toByteCol(text, line, col);
        auto           atPos   = ts_.IdentifierAt(tree, text, line, byteCol);
        if (!atPos)
            return {};
        std::vector<lsp::DocumentHighlight> result;
        for (const auto &id : ts_.GetIdentifiers(tree, text)) {
            if (id.name != atPos->name)
                continue;
            lsp::DocumentHighlight hl;
            hl.kind  = lsp::DocumentHighlightKind::Text;
            hl.range = toLspRange(text, id.startLine, id.startChar, id.startLine, id.startChar + id.length);
            result.push_back(std::move(hl));
        }
        return result;
    }

    // ── References（所有同名标识符，返回 Location[]）────────────────────────
    auto References(uint32_t line, uint32_t col, const std::string &uri, const std::string &text)
        -> std::vector<lsp::Location> {
        auto           tree    = parseCached(text);
        const uint32_t byteCol = toByteCol(text, line, col);
        auto           atPos   = ts_.IdentifierAt(tree, text, line, byteCol);
        if (!atPos)
            return {};
        std::vector<lsp::Location> result;
        for (const auto &id : ts_.GetIdentifiers(tree, text)) {
            if (id.name != atPos->name)
                continue;
            lsp::Location loc;
            loc.uri   = uri;
            loc.range = toLspRange(text, id.startLine, id.startChar, id.startLine, id.startChar + id.length);
            result.push_back(std::move(loc));
        }
        return result;
    }

    // ── 跨文档引用 / 重命名辅助 ────────────────────────────────────────────
    auto IdentifierAtPos(uint32_t line, uint32_t col, const std::string &text) -> std::optional<std::string> {
        auto           tree    = parseCached(text);
        const uint32_t byteCol = toByteCol(text, line, col);
        const auto     atPos   = ts_.IdentifierAt(tree, text, line, byteCol);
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
        for (const auto &id : ts_.GetIdentifiers(tree, text)) {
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
        for (const auto &id : ts_.GetIdentifiers(tree, text)) {
            if (id.name != name)
                continue;
            lsp::TextEdit te;
            te.range   = toLspRange(text, id.startLine, id.startChar, id.startLine, id.startChar + id.length);
            te.newText = newName;
            edits.push_back(std::move(te));
        }
        return edits;
    }

    // ── Semantic Tokens（全文）──────────────────────────────────────────────
    auto SemanticTokensFull(const std::string &text) -> lsp::SemanticTokens {
        auto                tree = parseCached(text);
        auto                raw  = ts_.SemanticTokens(tree, text);  // 字节偏移，delta 编码
        lsp::SemanticTokens result;
        result.data = encodeTokensUtf16(text, decodeTokens(raw));
        return result;
    }

    // ── Semantic Tokens（Range 子集）─────────────────────────────────────────
    auto SemanticTokensRange(const std::string &text, const lsp::Range &range) -> lsp::SemanticTokens {
        auto tree   = parseCached(text);
        auto raw    = ts_.SemanticTokens(tree, text);
        auto tokens = decodeTokens(raw);

        auto           startLine    = static_cast<uint32_t>(range.start.line);
        auto           endLine      = static_cast<uint32_t>(range.end.line);
        const uint32_t startByteCol = toByteCol(text, startLine, static_cast<uint32_t>(range.start.character));
        const uint32_t endByteCol   = toByteCol(text, endLine, static_cast<uint32_t>(range.end.character));

        std::vector<RawTok> filtered;
        for (const auto &tok : tokens) {
            if (tok.line < startLine || tok.line > endLine)
                continue;
            if (tok.line == startLine && tok.col + tok.len <= startByteCol)
                continue;
            if (tok.line == endLine && tok.col >= endByteCol)
                continue;
            filtered.push_back(tok);
        }

        lsp::SemanticTokens result;
        result.data = encodeTokensUtf16(text, filtered);
        return result;
    }

    // ── 诊断（语法 + 语义错误）──────────────────────────────────────────────
    auto Diagnostics(const std::string &text) -> std::vector<lsp::Diagnostic> {
        auto tree  = parseCached(text);
        auto diags = ts_.GetErrors(tree, text);
        // GetErrors 内部使用字节偏移填充 range，这里统一转换为 LSP 要求的 UTF-16 偏移
        for (auto &d : diags) {
            d.range = toLspRange(text,
                                 static_cast<uint32_t>(d.range.start.line),
                                 static_cast<uint32_t>(d.range.start.character),
                                 static_cast<uint32_t>(d.range.end.line),
                                 static_cast<uint32_t>(d.range.end.character));
        }
        return diags;
    }

    // ── 文档符号 ─────────────────────────────────────────────────────────────
    auto DocumentSymbols(const std::string &text) -> std::vector<lsp::DocumentSymbol> {
        auto                             tree    = parseCached(text);
        auto                             entries = ts_.GetDocumentSymbols(tree, text);
        std::vector<lsp::DocumentSymbol> result;
        result.reserve(entries.size());
        for (auto &e : entries)
            result.push_back(toDocSymbol(e, text));
        return result;
    }

    // ── 重命名预检 ─────────────────────────────────────────────────────────────
    auto PrepareRename(uint32_t line, uint32_t col, const std::string &text)
        -> std::optional<std::pair<lsp::Range, std::string>> {
        auto           tree    = parseCached(text);
        const uint32_t byteCol = toByteCol(text, line, col);
        const auto     atPos   = ts_.IdentifierAt(tree, text, line, byteCol);
        if (!atPos)
            return std::nullopt;
        auto range
            = toLspRange(text, atPos->startLine, atPos->startChar, atPos->startLine, atPos->startChar + atPos->length);
        return std::make_pair(range, atPos->name);
    }

    // ── 重命名 ─────────────────────────────────────────────────────────────────
    auto
    Rename(uint32_t line, uint32_t col, const std::string &uri, const std::string &newName, const std::string &text)
        -> lsp::WorkspaceEdit {
        lsp::WorkspaceEdit edit;
        auto               tree    = parseCached(text);
        const uint32_t     byteCol = toByteCol(text, line, col);
        const auto         atPos   = ts_.IdentifierAt(tree, text, line, byteCol);
        if (!atPos)
            return edit;
        std::vector<lsp::TextEdit> edits;
        for (const auto &id : ts_.GetIdentifiers(tree, text)) {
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

    // ── 折叠范围 ─────────────────────────────────────────────────────────────
    auto FoldingRanges(const std::string &text) -> std::vector<lsp::FoldingRange> {
        auto                           tree    = parseCached(text);
        auto                           entries = ts_.GetFoldingRanges(tree, text);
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

    // ── 选区扩展 ─────────────────────────────────────────────────────────────
    auto SelectionRanges(const std::vector<lsp::Position> &positions, const std::string &text)
        -> std::vector<lsp::SelectionRange> {
        auto                             tree = parseCached(text);
        std::vector<lsp::SelectionRange> result;
        result.reserve(positions.size());
        for (const auto &pos : positions) {
            const uint32_t                       line    = static_cast<uint32_t>(pos.line);
            const uint32_t                       byteCol = toByteCol(text, line, static_cast<uint32_t>(pos.character));
            auto                                 chain   = ts_.GetAncestorChain(tree, line, byteCol);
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

    // ── Code Action（格式化 + 关键字规范化）────────────────────────────────────
    auto CodeActions(const std::string                         &uri,
                     const std::string                         &text,
                     const lsp::Range                          &range,
                     const std::vector<std::string>            &only = {},
                     const infra::formatter::FormattingOptions &opts = {}) -> nlohmann::json {
        nlohmann::json arr = nlohmann::json::array();

        // LSP CodeActionContext.only 过滤：请求的种类可以是动作种类的共同前缀
        // （例如 only=["source"] 匹配 "source" / "source.fixAll"）。
        const auto kindRequested = [&](std::string_view kind) {
            if (only.empty())
                return true;
            for (const auto &requested : only) {
                if (kind == requested)
                    return true;
                if (kind.size() > requested.size() && kind.rfind(requested, 0) == 0 && kind[requested.size()] == '.')
                    return true;
            }
            return false;
        };

        // ── QuickFix：修正有向/无向边方向不匹配 ───────────────────────────
        if (kindRequested("quickfix")) {
            for (auto &diag : Diagnostics(text)) {
                const bool overlaps
                    = diag.range.start.line <= range.end.line && diag.range.end.line >= range.start.line;
                if (!overlaps)
                    continue;
                std::string replacement;
                if (diag.message.find("Undirected edge '--'") != std::string::npos)
                    replacement = "->";
                else if (diag.message.find("Directed edge '->'") != std::string::npos)
                    replacement = "--";
                else
                    continue;

                lsp::WorkspaceEdit edit;
                lsp::TextEdit      te;
                te.range          = diag.range;
                te.newText        = replacement;
                edit.changes[uri] = {std::move(te)};

                nlohmann::json action;
                action["title"]       = replacement == "->" ? "Change edge to '->'" : "Change edge to '--'";
                action["kind"]        = "quickfix";
                action["isPreferred"] = true;
                action["diagnostics"] = nlohmann::json::array({diag.Encode()});
                action["edit"]        = edit.Encode();
                arr.push_back(std::move(action));
            }
        }

        // ── Source：格式化整个文档 ───────────────────────────────────────
        if (kindRequested("source")) {
            auto formatted = infra::formatter::DotFormatter::Format(text, opts);
            if (!formatted.empty() && formatted != text) {
                lsp::WorkspaceEdit edit;
                lsp::TextEdit      te;
                te.range          = wholeDocRange(text);
                te.newText        = std::move(formatted);
                edit.changes[uri] = {std::move(te)};

                nlohmann::json action;
                action["title"]       = "Format Document";
                action["kind"]        = "source";
                action["isPreferred"] = true;
                action["edit"]        = edit.Encode();
                arr.push_back(std::move(action));
            }
        }
        return arr;
    }

    // ── InlayHints（图统计：节点数 + 边数）────────────────────────────────────
    auto InlayHints(const std::string &text, const lsp::Range &range) -> std::vector<lsp::InlayHint> {
        auto                        tree  = parseCached(text);
        auto                        stats = ts_.GetGraphStats(tree, text);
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

    // ── CodeLens（Validate + Format 按钮）─────────────────────────────────────
    auto CodeLens(const std::string &text) -> std::vector<lsp::CodeLens> {
        auto                       tree  = parseCached(text);
        auto                       stats = ts_.GetGraphStats(tree, text);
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

    // ── DocumentLinks（image / URL 属性值可点击）──────────────────────────────
    auto DocumentLinks(const std::string &docUri, const std::string &text) -> std::vector<lsp::DocumentLink> {
        auto                           tree    = parseCached(text);
        auto                           entries = ts_.GetAttributeLinks(tree, text);
        std::vector<lsp::DocumentLink> result;
        const auto                     docPath = infra::common::FileUriToPath(docUri);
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
                    dl.target                            = infra::common::PathToFileUri(resolved);
                } else {
                    dl.target = e.value;
                }
                dl.tooltip = "Open image: " + e.value;
            }
            result.push_back(std::move(dl));
        }
        return result;
    }

    // ── DocumentColor（color / fillcolor / bgcolor / fontcolor 等取值渲染色块）
    auto DocumentColors(const std::string &text) -> std::vector<lsp::ColorInformation> {
        auto                               tree    = parseCached(text);
        auto                               entries = ts_.GetColorAttributes(tree, text);
        std::vector<lsp::ColorInformation> result;
        for (const auto &e : entries) {
            auto parsed = catalog::TryParseColor(e.value);
            if (!parsed)
                continue;
            lsp::ColorInformation ci;
            ci.range = toLspRange(text, e.startLine, e.startChar, e.endLine, e.endChar);
            ci.color = *parsed;
            result.push_back(std::move(ci));
        }
        return result;
    }

    // ── ColorPresentation（颜色选择器确认后回填的文本表示）───────────────────
    auto ColorPresentations(const std::string &text, const lsp::Color &color, const lsp::Range &range)
        -> std::vector<lsp::ColorPresentation> {
        // 通过范围起始位置判断该属性值原来是否带引号：range 覆盖整个属性值节点，
        // 若原值带引号，range 对应的源码文本首字符即为 '"'。仅取所需的单行文本
        // （而非像 splitLines 那样切分整篇文档），避免大文件下不必要的开销。
        uint32_t line     = static_cast<uint32_t>(range.start.line);
        auto     lineText = infra::common::LineTextAt(text, line);
        uint32_t byteCol  = infra::common::PositionToByte(lineText,
                                                         static_cast<uint32_t>(range.start.character),
                                                         infra::common::NegotiatedPositionEncoding());
        bool     quoted   = byteCol < lineText.size() && lineText[byteCol] == '"';
        return catalog::ColorPresentations(color, quoted);
    }

    // ── OnTypeFormatting（输入 } 时重排当前行缩进）───────────────────────────
    auto OnTypeFormatting(const std::string &text,
                          uint32_t           line,
                          uint32_t /*col*/,
                          const std::string                         &ch,
                          const infra::formatter::FormattingOptions &opts) -> std::vector<lsp::TextEdit> {
        if (ch != "}" && ch != "\n")
            return {};
        auto formatted = infra::formatter::DotFormatter::Format(text, opts);
        if (formatted.empty() || formatted == text)
            return {};
        auto origLines = splitLines(text);
        auto fmtLines  = splitLines(formatted);
        if (line >= origLines.size() || line >= fmtLines.size())
            return {};
        if (origLines[line] == fmtLines[line])
            return {};
        lsp::TextEdit edit;
        edit.range.start.line      = line;
        edit.range.start.character = 0;
        edit.range.end             = toLspPos(text, line, static_cast<uint32_t>(origLines[line].size()));
        edit.newText               = fmtLines[line];
        return {std::move(edit)};
    }

    // ── ExecuteCommand（返回 workspace/applyEdit 参数，null 表示无操作）──────
    auto ExecuteCommand(const std::string                         &command,
                        const std::string                         &uri,
                        const std::string                         &text,
                        const infra::formatter::FormattingOptions &opts = {}) -> nlohmann::json {
        if (command == "dot-ls.formatDocument") {
            auto formatted = infra::formatter::DotFormatter::Format(text, opts);
            if (formatted.empty() || formatted == text)
                return nullptr;
            lsp::TextEdit edit;
            edit.range              = wholeDocRange(text);
            edit.newText            = std::move(formatted);
            nlohmann::json editsArr = nlohmann::json::array();
            editsArr.push_back(edit.Encode());
            nlohmann::json changes;
            changes[uri] = editsArr;
            return nlohmann::json{{"edit", nlohmann::json{{"changes", changes}}}};
        }
        // dot-ls.validate: diagnostics are already pushed via publishDiagnostics
        return nullptr;
    }

    // ── 全文格式化 → TextEdit[] ──────────────────────────────────────────────
    auto Formatting(const std::string &text, const infra::formatter::FormattingOptions &opts)
        -> std::vector<lsp::TextEdit> {
        auto formatted = infra::formatter::DotFormatter::Format(text, opts);
        if (formatted.empty() || formatted == text)
            return {};
        lsp::TextEdit edit;
        edit.range   = wholeDocRange(text);
        edit.newText = std::move(formatted);
        return {std::move(edit)};
    }

    // ── 区间格式化 ─────────────────────────────────────────────────────────────
    auto RangeFormatting(const std::string                         &text,
                         const lsp::Range                          &range,
                         const infra::formatter::FormattingOptions &opts) -> std::vector<lsp::TextEdit> {
        auto formatted = infra::formatter::DotFormatter::Format(text, opts);
        if (formatted.empty())
            return {};
        auto origLines = splitLines(text);
        auto fmtLines  = splitLines(formatted);
        auto startLine = static_cast<std::size_t>(range.start.line);
        auto endLine   = static_cast<std::size_t>(range.end.line);
        if (startLine >= origLines.size() || startLine >= fmtLines.size())
            return Formatting(text, opts);
        auto        fmtEndLine = std::min(endLine, fmtLines.size() > 0 ? fmtLines.size() - 1 : 0);
        std::string newText;
        for (std::size_t i = startLine; i <= fmtEndLine; ++i) {
            newText += fmtLines[i];
            if (i < fmtEndLine)
                newText += '\n';
        }
        lsp::Range editRange;
        editRange.start.line      = startLine;
        editRange.start.character = 0;
        auto actualEnd            = std::min(endLine, origLines.size() > 0 ? origLines.size() - 1 : 0);
        editRange.end
            = toLspPos(text, static_cast<uint32_t>(actualEnd), static_cast<uint32_t>(origLines[actualEnd].size()));
        lsp::TextEdit edit;
        edit.range   = editRange;
        edit.newText = std::move(newText);
        return {std::move(edit)};
    }

    // ── LSP 3.18: Ranges Formatting（一次格式化多个区间）─────────────────
    auto RangesFormatting(const std::string                         &text,
                          const std::vector<lsp::Range>             &ranges,
                          const infra::formatter::FormattingOptions &opts) -> std::vector<lsp::TextEdit> {
        if (ranges.empty())
            return {};
        auto formatted = infra::formatter::DotFormatter::Format(text, opts);
        if (formatted.empty())
            return {};
        auto origLines = splitLines(text);
        auto fmtLines  = splitLines(formatted);
        if (origLines.empty() || fmtLines.empty())
            return {};

        struct LineRange {
            std::size_t start;
            std::size_t end;
        };

        std::vector<LineRange> lineRanges;
        for (const auto &r : ranges) {
            std::size_t s = static_cast<std::size_t>(r.start.line);
            std::size_t e = static_cast<std::size_t>(r.end.line);
            if (s >= origLines.size())
                continue;
            if (e >= origLines.size())
                e = origLines.size() - 1;
            if (e < s)
                continue;
            lineRanges.push_back({s, e});
        }
        std::sort(lineRanges.begin(), lineRanges.end(), [](const LineRange &a, const LineRange &b) {
            return a.start < b.start || (a.start == b.start && a.end < b.end);
        });

        std::vector<lsp::TextEdit> edits;
        bool                       hasLast = false;
        std::size_t                lastEnd = 0;
        for (const auto &lr : lineRanges) {
            if (hasLast && lr.start <= lastEnd)
                continue;  // 跳过重叠区间
            const std::size_t fmtEnd = std::min(lr.end, fmtLines.size() - 1);
            std::string       newText;
            for (std::size_t i = lr.start; i <= fmtEnd; ++i) {
                newText += fmtLines[i];
                if (i < fmtEnd)
                    newText += '\n';
            }
            lsp::TextEdit edit;
            edit.range.start.line      = static_cast<uint32_t>(lr.start);
            edit.range.start.character = 0;
            edit.range.end
                = toLspPos(text, static_cast<uint32_t>(lr.end), static_cast<uint32_t>(origLines[lr.end].size()));
            edit.newText = std::move(newText);
            edits.push_back(std::move(edit));
            lastEnd = lr.end;
            hasLast = true;
        }
        return edits;
    }

private:
    infra::parser::TreeSitter ts_;

    // ── 内容寻址的语法树缓存 ───────────────────────────────────────────────────
    // 此前每个请求（hover / completion / diagnostics / documentSymbol …）都会
    // 各自对整篇文档重新执行一次 tree-sitter 全量 parse；同一编辑周期内经常有
    // 多个特性请求针对同一份未变化的文本触发（例如 didChange 后自动推送诊断，
    // 紧接着客户端又请求 documentSymbol/codeLens），此时可以复用上一次的语法树，
    // 避免重复解析。仅当 text 内容发生变化时才会重新 parse。
    mutable std::string                        lastText_;
    mutable infra::parser::TreeSitter::TreePtr lastTree_;

    [[nodiscard]] const TSTree *parseCached(const std::string &text) const {
        if (!lastTree_ || lastText_ != text) {
            lastTree_ = ts_.Parse(text);
            lastText_ = text;
        }
        return lastTree_.get();
    }

    // ── Type Hierarchy 辅助：在 SymbolEntry 树中定位符号 / 父节点 ──────────────
    static auto findSymbolEntry(const std::vector<infra::parser::SymbolEntry> &entries,
                                const std::string                             &name,
                                uint32_t line) -> const infra::parser::SymbolEntry * {
        for (const auto &e : entries) {
            if (e.name == name && e.selLine <= line && line <= e.selEndLine)
                return &e;
            if (const auto *r = findSymbolEntry(e.children, name, line))
                return r;
        }
        return nullptr;
    }

    static auto findSymbolParent(const std::vector<infra::parser::SymbolEntry> &entries,
                                 const infra::parser::SymbolEntry              *target,
                                 const infra::parser::SymbolEntry              *parent = nullptr)
        -> const infra::parser::SymbolEntry * {
        for (const auto &e : entries) {
            if (&e == target)
                return parent;
            if (const auto *r = findSymbolParent(e.children, target, &e))
                return r;
        }
        return nullptr;
    }

    static auto toTypeHierarchyItem(const infra::parser::SymbolEntry &e,
                                    const std::string                &uri,
                                    const std::string                &text) -> lsp::TypeHierarchyItem {
        lsp::TypeHierarchyItem item;
        item.name           = e.name;
        item.kind           = lsp::SymbolKind::Class;
        item.detail         = "DOT subgraph";
        item.uri            = uri;
        item.range          = toLspRange(text, e.startLine, e.startChar, e.endLine, e.endChar);
        item.selectionRange = toLspRange(text, e.selLine, e.selChar, e.selEndLine, e.selEndChar);
        return item;
    }

    // ── SymbolEntry → lsp::DocumentSymbol（byte 偏移转换为 LSP 要求的 UTF-16）──
    static auto toDocSymbol(const infra::parser::SymbolEntry &e, const std::string &text) -> lsp::DocumentSymbol {
        lsp::DocumentSymbol sym;
        sym.name           = e.name;
        sym.kind           = static_cast<lsp::SymbolKind>(e.kind);
        sym.range          = toLspRange(text, e.startLine, e.startChar, e.endLine, e.endChar);
        sym.selectionRange = toLspRange(text, e.selLine, e.selChar, e.selEndLine, e.selEndChar);
        for (const auto &child : e.children)
            sym.children.push_back(toDocSymbol(child, text));
        return sym;
    }

    // ── 计算文档末尾位置 ─────────────────────────────────────────────────────
    static auto wholeDocRange(const std::string &text) -> lsp::Range {
        lsp::Range range;
        range.start   = {0, 0};
        uint32_t line = 0, col = 0;  // col 为字节偏移
        for (char c : text) {
            if (c == '\n') {
                ++line;
                col = 0;
            } else {
                ++col;
            }
        }
        range.end = toLspPos(text, line, col);
        return range;
    }

    // ── UTF-16 ↔ 字节偏移转换（LSP 协议边界）────────────────────────────────
    // 将客户端传入的 UTF-16 code unit 列偏移转换为内部处理使用的 UTF-8 字节偏移。
    static uint32_t toByteCol(const std::string &text, uint32_t line, uint32_t clientCol) {
        return infra::common::PositionToByte(infra::common::LineTextAt(text, line),
                                             clientCol,
                                             infra::common::NegotiatedPositionEncoding());
    }

    // 将内部（tree-sitter / 字节偏移）位置转换为 LSP Position（编码按协商结果）。
    static lsp::Position toLspPos(const std::string &text, uint32_t line, uint32_t byteCol) {
        return lsp::Position{line,
                             infra::common::ByteToPosition(infra::common::LineTextAt(text, line),
                                                           byteCol,
                                                           infra::common::NegotiatedPositionEncoding())};
    }

    // 将内部（字节偏移）范围转换为 LSP 要求的 UTF-16 Range。
    static lsp::Range toLspRange(const std::string &text,
                                 uint32_t           startLine,
                                 uint32_t           startByteCol,
                                 uint32_t           endLine,
                                 uint32_t           endByteCol) {
        lsp::Range range;
        range.start = toLspPos(text, startLine, startByteCol);
        range.end   = toLspPos(text, endLine, endByteCol);
        return range;
    }

    // ── 语义 token 的字节偏移 delta 解码 / UTF-16 重编码 ─────────────────────
    struct RawTok {
        uint32_t line, col, len, type, mod;  // col / len 均为字节偏移单位
    };

    static std::vector<RawTok> decodeTokens(const std::vector<uint32_t> &data) {
        std::vector<RawTok> tokens;
        uint32_t            prevLine = 0, prevChar = 0;
        for (std::size_t i = 0; i + 4 < data.size(); i += 5) {
            if (infra::common::IsCanceled())
                break;
            uint32_t dl = data[i], dc = data[i + 1], len = data[i + 2];
            uint32_t tp = data[i + 3], md = data[i + 4];
            uint32_t ln = prevLine + dl;
            uint32_t cl = (dl == 0) ? prevChar + dc : dc;
            tokens.push_back({ln, cl, len, tp, md});
            prevLine = ln;
            prevChar = cl;
        }
        return tokens;
    }

    static std::vector<uint32_t> encodeTokensUtf16(const std::string &text, const std::vector<RawTok> &tokens) {
        std::vector<uint32_t> encoded;
        encoded.reserve(tokens.size() * 5);
        uint32_t prevLine = 0, prevChar = 0;
        for (const auto &tok : tokens) {
            if (infra::common::IsCanceled())
                break;
            auto     line   = infra::common::LineTextAt(text, tok.line);
            uint32_t u16Col = infra::common::ByteToPosition(line, tok.col, infra::common::NegotiatedPositionEncoding());
            uint32_t u16EndCol
                = infra::common::ByteToPosition(line, tok.col + tok.len, infra::common::NegotiatedPositionEncoding());
            uint32_t u16Len = u16EndCol - u16Col;
            uint32_t dl     = tok.line - prevLine;
            uint32_t dc     = (dl == 0) ? u16Col - prevChar : u16Col;
            encoded.insert(encoded.end(), {dl, dc, u16Len, tok.type, tok.mod});
            prevLine = tok.line;
            prevChar = u16Col;
        }
        return encoded;
    }

    // ── 按行分割 ─────────────────────────────────────────────────────────────
    // 将简单的 Markdown 文本转换为纯文本（供 client hover.contentFormat 只支持 plaintext 时使用）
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

    static auto splitLines(const std::string &text) -> std::vector<std::string> {
        std::vector<std::string> lines;
        std::string              cur;
        for (char c : text) {
            if (c == '\n') {
                lines.push_back(std::move(cur));
                cur.clear();
            } else if (c != '\r') {
                cur += c;
            }
        }
        if (!cur.empty() || (!text.empty() && text.back() == '\n'))
            lines.push_back(std::move(cur));
        return lines;
    }

    // ── 光标下的单词 ─────────────────────────────────────────────────────────
    static std::string wordAt(const std::string &text, uint32_t line, uint32_t col) {
        std::string_view sv  = text;
        uint32_t         cur = 0;
        std::string_view lineView;
        while (!sv.empty()) {
            auto             pos = sv.find('\n');
            std::string_view row = (pos == std::string_view::npos) ? sv : sv.substr(0, pos);
            if (!row.empty() && row.back() == '\r')
                row.remove_suffix(1);
            if (cur == line) {
                lineView = row;
                break;
            }
            sv.remove_prefix(pos == std::string_view::npos ? sv.size() : pos + 1);
            ++cur;
        }
        if (lineView.empty() || col >= static_cast<uint32_t>(lineView.size()))
            return {};
        auto isIdChar = [](char c) {
            return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
        };
        uint32_t s = col, e = col;
        while (s > 0 && isIdChar(lineView[s - 1]))
            --s;
        while (e < static_cast<uint32_t>(lineView.size()) && isIdChar(lineView[e]))
            ++e;
        return std::string(lineView.substr(s, e - s));
    }
};
}  // namespace domain::service
