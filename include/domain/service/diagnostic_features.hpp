#pragma once

// 诊断与 code action

#include "domain/service/language_support.hpp"

namespace domain::service {

class DiagnosticFeatures : public virtual LanguageSupport {
protected:
    DiagnosticFeatures() = default;

public:
    auto Diagnostics(const std::string &text) -> std::vector<lsp::Diagnostic> {
        auto tree  = parseCached(text);
        auto diags = parser_->GetErrors(tree, text);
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

    auto CodeActions(const std::string                             &uri,
                     const std::string                             &text,
                     const lsp::Range                              &range,
                     const std::vector<std::string>                &only = {},
                     const domain::value_object::FormattingOptions &opts = {}) -> nlohmann::json {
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
            auto formatted = formatter_->Format(text, opts);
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
};

}  // namespace domain::service
