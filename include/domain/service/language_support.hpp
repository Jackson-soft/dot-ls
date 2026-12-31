#pragma once

// Language 子服务共享状态与辅助函数（解析器缓存、位置转换、符号辅助等）

#include "domain/port/cancellation.hpp"
#include "domain/port/file_uri.hpp"
#include "domain/port/formatter.hpp"
#include "domain/port/parser.hpp"
#include "domain/port/position_encoding.hpp"
#include "domain/service/dot_attribute_catalog.hpp"
#include "domain/value_object/text_encoding.hpp"
#include "protocol/lsp/language.hpp"

#include <algorithm>
#include <cassert>
#include <cctype>
#include <filesystem>
#include <memory>
#include <nlohmann/json.hpp>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace domain::service {

class LanguageSupport {
public:
    LanguageSupport(std::unique_ptr<domain::port::Formatter>                formatter,
                    std::unique_ptr<domain::port::Parser>                   parser,
                    std::shared_ptr<domain::port::PositionEncodingProvider> positionEncoding,
                    std::shared_ptr<domain::port::FileUri>                  fileUri,
                    std::shared_ptr<domain::port::Cancellation>             cancellation = nullptr)
        : formatter_(std::move(formatter)), parser_(std::move(parser)), positionEncoding_(std::move(positionEncoding)),
          fileUri_(std::move(fileUri)), cancellation_(std::move(cancellation)) {
        assert(formatter_ != nullptr);
        assert(parser_ != nullptr);
        assert(positionEncoding_ != nullptr);
        assert(fileUri_ != nullptr);
    }

    virtual ~LanguageSupport() = default;

protected:
    // 仅供特征混入类（派生类）默认构造使用；实际依赖必须由最终派生类 Language 注入。
    LanguageSupport() = default;

    std::unique_ptr<domain::port::Formatter>                formatter_;
    std::unique_ptr<domain::port::Parser>                   parser_;
    std::shared_ptr<domain::port::PositionEncodingProvider> positionEncoding_;
    std::shared_ptr<domain::port::FileUri>                  fileUri_;
    std::shared_ptr<domain::port::Cancellation>             cancellation_;

    mutable std::string lastText_;

    mutable domain::port::Parser::Tree lastTree_;

    [[nodiscard]] const domain::port::Parser::Tree &parseCached(const std::string &text) const {
        if (!lastTree_ || lastText_ != text) {
            lastTree_ = parser_->Parse(text);
            lastText_ = text;
        }
        return lastTree_;
    }

    static auto findSymbolEntry(const std::vector<domain::value_object::SymbolEntry> &entries,
                                const std::string                                    &name,
                                uint32_t line) -> const domain::value_object::SymbolEntry * {
        for (const auto &e : entries) {
            if (e.name == name && e.selLine <= line && line <= e.selEndLine)
                return &e;
            if (const auto *r = findSymbolEntry(e.children, name, line))
                return r;
        }
        return nullptr;
    }

    static auto findSymbolParent(const std::vector<domain::value_object::SymbolEntry> &entries,
                                 const domain::value_object::SymbolEntry              *target,
                                 const domain::value_object::SymbolEntry              *parent = nullptr)
        -> const domain::value_object::SymbolEntry * {
        for (const auto &e : entries) {
            if (&e == target)
                return parent;
            if (const auto *r = findSymbolParent(e.children, target, &e))
                return r;
        }
        return nullptr;
    }

    [[nodiscard]] auto toTypeHierarchyItem(const domain::value_object::SymbolEntry &e,
                                           const std::string                       &uri,
                                           const std::string &text) const -> lsp::TypeHierarchyItem {
        lsp::TypeHierarchyItem item;
        item.name           = e.name;
        item.kind           = lsp::SymbolKind::Class;
        item.detail         = "DOT subgraph";
        item.uri            = uri;
        item.range          = toLspRange(text, e.startLine, e.startChar, e.endLine, e.endChar);
        item.selectionRange = toLspRange(text, e.selLine, e.selChar, e.selEndLine, e.selEndChar);
        return item;
    }

    [[nodiscard]] auto toDocSymbol(const domain::value_object::SymbolEntry &e, const std::string &text) const
        -> lsp::DocumentSymbol {
        lsp::DocumentSymbol sym;
        sym.name           = e.name;
        sym.kind           = static_cast<lsp::SymbolKind>(e.kind);
        sym.range          = toLspRange(text, e.startLine, e.startChar, e.endLine, e.endChar);
        sym.selectionRange = toLspRange(text, e.selLine, e.selChar, e.selEndLine, e.selEndChar);
        for (const auto &child : e.children)
            sym.children.push_back(toDocSymbol(child, text));
        return sym;
    }

    [[nodiscard]] auto wholeDocRange(const std::string &text) const -> lsp::Range {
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

    [[nodiscard]] uint32_t toByteCol(const std::string &text, uint32_t line, uint32_t clientCol) const {
        return domain::value_object::PositionToByte(domain::value_object::LineTextAt(text, line),
                                                    clientCol,
                                                    positionEncoding_->Current());
    }

    [[nodiscard]] lsp::Position toLspPos(const std::string &text, uint32_t line, uint32_t byteCol) const {
        return lsp::Position{line,
                             domain::value_object::ByteToPosition(domain::value_object::LineTextAt(text, line),
                                                                  byteCol,
                                                                  positionEncoding_->Current())};
    }

    [[nodiscard]] lsp::Range toLspRange(const std::string &text,
                                        uint32_t           startLine,
                                        uint32_t           startByteCol,
                                        uint32_t           endLine,
                                        uint32_t           endByteCol) const {
        lsp::Range range;
        range.start = toLspPos(text, startLine, startByteCol);
        range.end   = toLspPos(text, endLine, endByteCol);
        return range;
    }

    [[nodiscard]] auto uriToPath(std::string_view uri) const -> std::optional<std::filesystem::path> {
        if (auto path = fileUri_->ToPath(uri))
            return std::filesystem::path(*path);
        return std::nullopt;
    }

    [[nodiscard]] auto pathToUri(const std::filesystem::path &path) const -> std::string {
        return fileUri_->FromPath(path.generic_string());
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
