#pragma once

// 格式化与命令执行用例

#include "application/use_case/context.hpp"

namespace application::use_case::language {

class FormattingUseCase {
public:
    explicit FormattingUseCase(Context &ctx) : ctx_(ctx) {}

    auto Formatting(const nlohmann::json &params) -> nlohmann::json {
        lsp::DocumentFormattingParams input;
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();

        auto           opts  = ctx_.ToFormattingOptions(input.options);
        auto           edits = ctx_.language_->Formatting(doc->text, opts);
        nlohmann::json arr   = nlohmann::json::array();
        for (auto &edit : edits)
            arr.push_back(edit.Encode());
        return arr;
    }

    auto RangeFormatting(const nlohmann::json &params) -> nlohmann::json {
        lsp::DocumentRangeFormattingParams input;
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();

        auto           opts  = ctx_.ToFormattingOptions(input.options);
        auto           edits = ctx_.language_->RangeFormatting(doc->text, input.range, opts);
        nlohmann::json arr   = nlohmann::json::array();
        for (auto &edit : edits)
            arr.push_back(edit.Encode());
        return arr;
    }

    auto RangesFormatting(const nlohmann::json &params) -> nlohmann::json {
        lsp::DocumentRangesFormattingParams input;
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();
        auto           opts  = ctx_.ToFormattingOptions(input.options);
        auto           edits = ctx_.language_->RangesFormatting(doc->text, input.ranges, opts);
        nlohmann::json arr   = nlohmann::json::array();
        for (auto &edit : edits)
            arr.push_back(edit.Encode());
        return arr;
    }

    auto OnTypeFormatting(const nlohmann::json &params) -> nlohmann::json {
        lsp::DocumentOnTypeFormattingParams input;
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();
        auto           opts  = ctx_.ToFormattingOptions(input.options);
        auto           edits = ctx_.language_->OnTypeFormatting(doc->text,
                                                 static_cast<uint32_t>(input.position.line),
                                                 static_cast<uint32_t>(input.position.character),
                                                 input.ch,
                                                 opts);
        nlohmann::json arr   = nlohmann::json::array();
        for (auto &e : edits)
            arr.push_back(e.Encode());
        return arr;
    }

    auto ExecuteCommand(const nlohmann::json &params) -> nlohmann::json {
        lsp::ExecuteCommandParams input;
        input.Decode(params);
        // 通用编辑应用命令：arguments[0] 为 WorkspaceEdit，交给 server 以 workspace/applyEdit 发送
        if (input.command == "dot-ls.applyEdit") {
            if (!input.arguments.empty() && input.arguments[0].is_object())
                return nlohmann::json{{"edit", input.arguments[0]}};
            return nullptr;
        }
        std::string uri;
        if (!input.arguments.empty() && input.arguments[0].is_string())
            uri = input.arguments[0].template get<std::string>();
        const auto *doc = uri.empty() ? nullptr : ctx_.document_->Get(uri);
        if (!doc)
            return nullptr;
        return ctx_.language_->ExecuteCommand(input.command, uri, doc->text, ctx_.defaultFormatting_);
    }

private:
    Context &ctx_;
};

}  // namespace application::use_case::language
