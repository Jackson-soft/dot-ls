#pragma once

// 应用模块

#include "application/mapper/document_mapper.hpp"
#include "application/service/lifecycle.hpp"
#include "application/service/position_encoding_state.hpp"
#include "domain/entity/document.hpp"
#include "domain/port/file_uri.hpp"
#include "domain/repository/document_repository.hpp"
#include "domain/repository/workspace_repository.hpp"
#include "domain/service/language.hpp"
#include "domain/value_object/formatting_options.hpp"
#include "protocol/lsp/basic.hpp"
#include "protocol/lsp/language.hpp"
#include "protocol/lsp/workspace.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <nlohmann/json.hpp>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace application::use_case {

// 用例共享上下文：仓储、语言服务、缓存与客户端能力状态。
// 依赖由外层（组合根）注入。
struct Context {
    Context(std::unique_ptr<domain::repository::DocumentRepository>      document,
            std::unique_ptr<domain::repository::WorkspaceRepository>     workspaceIndex,
            std::unique_ptr<domain::service::Language>                   language,
            std::unique_ptr<application::service::Lifecycle>             lifecycle,
            std::shared_ptr<application::service::PositionEncodingState> positionEncoding,
            std::shared_ptr<domain::port::FileUri>                       fileUri)
        : document_(std::move(document)), workspaceIndex_(std::move(workspaceIndex)), language_(std::move(language)),
          lifecycle_(std::move(lifecycle)), positionEncoding_(std::move(positionEncoding)),
          fileUri_(std::move(fileUri)) {}

    std::unique_ptr<domain::repository::DocumentRepository>      document_;
    std::unique_ptr<domain::repository::WorkspaceRepository>     workspaceIndex_;
    std::unique_ptr<domain::service::Language>                   language_;
    std::unique_ptr<application::service::Lifecycle>             lifecycle_;
    std::shared_ptr<application::service::PositionEncodingState> positionEncoding_;
    std::shared_ptr<domain::port::FileUri>                       fileUri_;
    domain::value_object::FormattingOptions                      defaultFormatting_;
    lsp::ClientCapabilities                                      clientCapabilities_;
    bool                                                         clientHierarchicalSymbols_{true};
    bool                                                         clientCompletionSnippetSupport_{true};
    bool                                                         clientCodeActionLiteralSupport_{true};
    bool                                                         clientWorkspaceSymbolResolveLocation_{false};
    std::string                                                  clientHoverMarkupKind_{"markdown"};

    // 将 LSP snippet 语法降级为纯文本（供不支持 snippet 的客户端使用）：
    // ${1:default} -> default（递归处理 default 内的占位符），$0 / ${2} / $1 -> 移除。
    static auto SnippetToPlainText(std::string_view s) -> std::string {
        std::string out;
        out.reserve(s.size());
        const auto isDigit = [](char c) {
            return c >= '0' && c <= '9';
        };
        for (std::size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '$') {
                if (i + 1 < s.size() && s[i + 1] == '{') {
                    const auto close = s.find('}', i + 2);
                    if (close != std::string_view::npos) {
                        const auto colon = s.find(':', i + 2);
                        if (colon != std::string_view::npos && colon < close)
                            out += SnippetToPlainText(s.substr(colon + 1, close - colon - 1));
                        i = close;
                        continue;
                    }
                } else if (i + 1 < s.size() && isDigit(s[i + 1])) {
                    ++i;
                    while (i + 1 < s.size() && isDigit(s[i + 1]))
                        ++i;
                    continue;
                }
            }
            out.push_back(s[i]);
        }
        return out;
    }

    static auto ToFormattingOptions(const lsp::FormattingOptions &in) -> domain::value_object::FormattingOptions {
        return {
            .tabSize                = in.tabSize,
            .insertSpaces           = in.insertSpaces,
            .trimTrailingWhitespace = in.trimTrailingWhitespace,
            .insertFinalNewline     = in.insertFinalNewline,
            .trimFinalNewlines      = in.trimFinalNewlines,
        };
    }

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

    void EraseDocumentCaches(const std::string &uri) {
        diagnosticCache_.erase(uri);
        semanticCache_.erase(uri);
    }

    void RenameDocumentCaches(const std::string &oldUri, const std::string &newUri) {
        if (oldUri == newUri)
            return;
        if (auto it = diagnosticCache_.find(oldUri); it != diagnosticCache_.end()) {
            diagnosticCache_[newUri] = std::move(it->second);
            diagnosticCache_.erase(oldUri);
        }
        if (auto it = semanticCache_.find(oldUri); it != semanticCache_.end()) {
            semanticCache_[newUri] = std::move(it->second);
            semanticCache_.erase(oldUri);
        }
    }

    auto FindDocumentText(const std::string &uri) const -> std::optional<std::string> {
        if (const auto *doc = document_->Get(uri))
            return doc->text;
        return workspaceIndex_->TextFor(uri);
    }

    auto CollectWorkspaceDocuments() const -> std::vector<domain::repository::WorkspaceDocument> {
        auto                                                         disk = workspaceIndex_->DiskDocuments();
        std::map<std::string, domain::repository::WorkspaceDocument> docs;
        for (auto &wd : disk)
            docs[wd.uri] = std::move(wd);
        for (const auto &[uri, entry] : document_->GetAllEntries())
            docs[uri] = domain::repository::WorkspaceDocument{uri, entry.text, true, entry.version};
        std::vector<domain::repository::WorkspaceDocument> result;
        result.reserve(docs.size());
        for (auto &[uri, doc] : docs)
            result.push_back(std::move(doc));
        return result;
    }

    [[nodiscard]] auto uriToPath(std::string_view uri) const -> std::optional<std::filesystem::path> {
        if (auto path = fileUri_->ToPath(uri))
            return std::filesystem::path(*path);
        return std::nullopt;
    }

    [[nodiscard]] auto pathToUri(const std::filesystem::path &path) const -> std::string {
        return fileUri_->FromPath(path.generic_string());
    }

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

    // 递归将 DocumentSymbol 层次展平为 SymbolInformation（供 workspace/symbol 与
    // 不支持 hierarchicalDocumentSymbolSupport 的客户端使用）
    // lazyLocation=true 时仅返回 location.uri，并在 data.range 中保存完整范围，
    // 由 workspaceSymbol/resolve 按需补全（对应 workspace.symbol.resolveSupport）。
    static void flattenSymbols(const std::vector<lsp::DocumentSymbol> &syms,
                               const std::string                      &uri,
                               const std::string                      &query,
                               nlohmann::json                         &out,
                               const std::string                      &container    = {},
                               bool                                    lazyLocation = false) {
        for (auto sym : syms) {  // 按值拷贝以调用非 const Encode()
            bool match = query.empty();
            if (!match) {
                const auto lower = [](char c) {
                    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
                };
                match = std::search(sym.name.begin(),
                                    sym.name.end(),
                                    query.begin(),
                                    query.end(),
                                    [&](char a, char b) {
                                        return lower(a) == lower(b);
                                    })
                     != sym.name.end();
            }
            if (match) {
                nlohmann::json info;
                info["name"] = sym.name;
                info["kind"] = static_cast<int>(sym.kind);
                if (lazyLocation) {
                    info["location"] = nlohmann::json{{"uri", uri}};
                    info["data"]     = nlohmann::json{{"range", sym.range.Encode()}};
                } else {
                    info["location"] = nlohmann::json{{"uri", uri}, {"range", sym.range.Encode()}};
                }
                if (!container.empty())
                    info["containerName"] = container;
                out.push_back(std::move(info));
            }
            flattenSymbols(sym.children, uri, query, out, sym.name, lazyLocation);
        }
    }
};

}  // namespace application::use_case
