#pragma once

// 补全与 signature help

#include "domain/service/language_support.hpp"

namespace domain::service {

class CompletionFeatures : public virtual LanguageSupport {
protected:
    CompletionFeatures() = default;

public:
    auto Completion(const lsp::CompletionParams &param, const std::string &text) -> lsp::CompletionList {
        const auto &tree = parseCached(text);
        uint32_t    line = static_cast<uint32_t>(param.position.line);
        uint32_t    col  = toByteCol(text, line, static_cast<uint32_t>(param.position.character));
        auto        ctx  = parser_->DetectCompletionContext(text, line, col);

        switch (ctx.kind) {
            case domain::value_object::CompletionKind::AttributeName:
                return catalog::AttributeNameCompletions();
            case domain::value_object::CompletionKind::AttributeValue:
                return catalog::AttributeValueCompletions(ctx.attrName);
            case domain::value_object::CompletionKind::NodeReference:
                return catalog::NodeNameCompletions(*parser_, tree, text);
            case domain::value_object::CompletionKind::TopLevel:
                return catalog::TopLevelCompletions(*parser_, tree, text);
        }
        return {};
    }

    auto InlineCompletion(const lsp::InlineCompletionParams &param, const std::string &text)
        -> std::vector<lsp::InlineCompletionItem> {
        const auto    &tree    = parseCached(text);
        const uint32_t line    = static_cast<uint32_t>(param.position.line);
        const uint32_t byteCol = toByteCol(text, line, static_cast<uint32_t>(param.position.character));
        auto           ctx     = parser_->DetectCompletionContext(text, line, byteCol);

        lsp::CompletionList completions;
        switch (ctx.kind) {
            case domain::value_object::CompletionKind::AttributeName:
                completions = catalog::AttributeNameCompletions();
                break;
            case domain::value_object::CompletionKind::AttributeValue:
                completions = catalog::AttributeValueCompletions(ctx.attrName);
                break;
            case domain::value_object::CompletionKind::NodeReference:
                completions = catalog::NodeNameCompletions(*parser_, tree, text);
                break;
            case domain::value_object::CompletionKind::TopLevel:
                completions = catalog::TopLevelCompletions(*parser_, tree, text);
                break;
        }

        // 当前行光标前已输入的部分 token，用于构造替换范围
        const auto lineText   = domain::value_object::LineTextAt(text, line);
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

    auto SignatureHelp(uint32_t line, uint32_t col, const std::string &text) -> lsp::SignatureHelp {
        const uint32_t byteCol = toByteCol(text, line, col);
        auto           ctx     = parser_->DetectCompletionContext(text, line, byteCol);
        if (ctx.kind != domain::value_object::CompletionKind::AttributeValue || ctx.attrName.empty())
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
};

}  // namespace domain::service
