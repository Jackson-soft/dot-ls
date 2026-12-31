#pragma once

// 补全相关用例

#include "application/use_case/context.hpp"

namespace application::use_case::language {

class CompletionUseCase {
public:
    explicit CompletionUseCase(Context &ctx) : ctx_(ctx) {}

    auto Completion(const nlohmann::json &params) -> nlohmann::json {
        auto input = lsp::CompletionParams();
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        // 传入文档文本以支持上下文感知补全
        auto completions = ctx_.language_->Completion(input, doc ? doc->text : std::string{});
        if (!ctx_.clientCompletionSnippetSupport_) {
            for (auto &item : completions.items) {
                if (item.insertTextFormat == lsp::InsertTextFormat::Snippet) {
                    item.insertText       = ctx_.SnippetToPlainText(item.insertText);
                    item.insertTextFormat = lsp::InsertTextFormat::PlainText;
                    if (item.kind == lsp::CompletionItemKind::Snippet)
                        item.kind = lsp::CompletionItemKind::Text;
                }
            }
        }
        return completions.Encode();
    }

    auto Resolve(const nlohmann::json &params) -> nlohmann::json {
        nlohmann::json result = params;
        if (params.contains("label") && params["label"].is_string()) {
            const auto  label = params["label"].template get<std::string>();
            const auto &docs  = domain::service::catalog::HoverDocs();
            if (const auto it = docs.find(label); it != docs.end()) {
                if (!result.contains("documentation") || result["documentation"].is_null()
                    || result["documentation"].empty())
                    result["documentation"] = it->second;
            }
        }
        return result;
    }

    auto SignatureHelp(const nlohmann::json &params) -> nlohmann::json {
        lsp::SignatureHelpParams input;
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;
        return ctx_.language_
            ->SignatureHelp(static_cast<uint32_t>(input.position.line),
                            static_cast<uint32_t>(input.position.character),
                            doc->text)
            .Encode();
    }

    auto InlineCompletion(const nlohmann::json &params) -> nlohmann::json {
        lsp::InlineCompletionParams input;
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;
        auto items = ctx_.language_->InlineCompletion(input, doc->text);
        if (items.empty())
            return nullptr;
        nlohmann::json arr = nlohmann::json::array();
        for (auto &item : items)
            arr.push_back(item.Encode());
        return arr;
    }

private:
    Context &ctx_;
};

}  // namespace application::use_case::language
