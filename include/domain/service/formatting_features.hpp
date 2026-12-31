#pragma once

// 格式化与命令执行

#include "domain/service/language_support.hpp"

namespace domain::service {

class FormattingFeatures : public virtual LanguageSupport {
protected:
    FormattingFeatures() = default;

public:
    auto RenameFileLinks(const std::string &docUri,
                         const std::string &oldUri,
                         const std::string &newUri,
                         const std::string &text) -> std::vector<lsp::TextEdit> {
        const auto oldPath = uriToPath(oldUri);
        const auto newPath = uriToPath(newUri);
        const auto docPath = uriToPath(docUri);
        if (!oldPath || !newPath)
            return {};
        const auto oldNorm = oldPath->lexically_normal();
        const auto newNorm = newPath->lexically_normal();
        const auto docDir  = docPath ? docPath->parent_path().lexically_normal() : std::filesystem::path{};

        auto                       tree = parseCached(text);
        std::vector<lsp::TextEdit> edits;
        for (const auto &e : parser_->GetAttributeLinks(tree, text)) {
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
            const auto lineText = domain::value_object::LineTextAt(text, e.startLine);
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

    auto RemoveFileLinks(const std::string           &docUri,
                         const std::set<std::string> &deletedPaths,
                         const std::string           &text,
                         const std::set<std::string> &deletedDirs = {}) -> std::vector<lsp::TextEdit> {
        const auto docPath = uriToPath(docUri);
        if (!docPath)
            return {};
        const auto                 docDir = docPath->parent_path().lexically_normal();
        auto                       tree   = parseCached(text);
        std::vector<lsp::TextEdit> edits;
        for (const auto &e : parser_->GetAttributeLinks(tree, text)) {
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
            const std::string lineText(domain::value_object::LineTextAt(text, endLine));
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

    auto OnTypeFormatting(const std::string &text,
                          uint32_t           line,
                          uint32_t /*col*/,
                          const std::string                             &ch,
                          const domain::value_object::FormattingOptions &opts) -> std::vector<lsp::TextEdit> {
        if (ch != "}" && ch != "\n")
            return {};
        auto formatted = formatter_->Format(text, opts);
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

    auto ExecuteCommand(const std::string                             &command,
                        const std::string                             &uri,
                        const std::string                             &text,
                        const domain::value_object::FormattingOptions &opts = {}) -> nlohmann::json {
        if (command == "dot-ls.formatDocument") {
            auto formatted = formatter_->Format(text, opts);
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

    auto Formatting(const std::string &text, const domain::value_object::FormattingOptions &opts)
        -> std::vector<lsp::TextEdit> {
        auto formatted = formatter_->Format(text, opts);
        if (formatted.empty() || formatted == text)
            return {};
        lsp::TextEdit edit;
        edit.range   = wholeDocRange(text);
        edit.newText = std::move(formatted);
        return {std::move(edit)};
    }

    auto RangeFormatting(const std::string                             &text,
                         const lsp::Range                              &range,
                         const domain::value_object::FormattingOptions &opts) -> std::vector<lsp::TextEdit> {
        auto formatted = formatter_->Format(text, opts);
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

    auto RangesFormatting(const std::string                             &text,
                          const std::vector<lsp::Range>                 &ranges,
                          const domain::value_object::FormattingOptions &opts) -> std::vector<lsp::TextEdit> {
        if (ranges.empty())
            return {};
        auto formatted = formatter_->Format(text, opts);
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
};

}  // namespace domain::service
