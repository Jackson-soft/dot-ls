#pragma once

// 语义 Token、提示与装饰用例

#include "application/use_case/context.hpp"

namespace application::use_case::language {

class SemanticUseCase {
public:
    explicit SemanticUseCase(Context &ctx) : ctx_(ctx) {}

    auto SemanticTokensFull(const nlohmann::json &params) -> nlohmann::json {
        lsp::SemanticTokensParams input;
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;
        auto tokens                            = ctx_.language_->SemanticTokensFull(doc->text);
        tokens.resultId                        = std::to_string(++ctx_.semanticResultCounter_);
        ctx_.semanticCache_[input.textDocument.uri] = {tokens.resultId, tokens.data};
        return tokens.Encode();
    }

    auto SemanticTokensDelta(const nlohmann::json &params) -> nlohmann::json {
        lsp::SemanticTokensDeltaParams input;
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;
        auto              tokens      = ctx_.language_->SemanticTokensFull(doc->text);
        const std::string newResultId = std::to_string(++ctx_.semanticResultCounter_);

        auto it = ctx_.semanticCache_.find(input.textDocument.uri);
        if (it == ctx_.semanticCache_.end() || it->second.resultId != input.previousResultId) {
            // 没有匹配的先前结果：退回返回完整 token 集合
            tokens.resultId                        = newResultId;
            ctx_.semanticCache_[input.textDocument.uri] = {newResultId, tokens.data};
            return tokens.Encode();
        }

        lsp::SemanticTokensDelta delta;
        delta.resultId                         = newResultId;
        delta.edits                            = ctx_.diffTokenData(it->second.data, tokens.data);
        ctx_.semanticCache_[input.textDocument.uri] = {newResultId, tokens.data};
        return delta.Encode();
    }

    auto SemanticTokensRange(const nlohmann::json &params) -> nlohmann::json {
        lsp::SemanticTokensRangeParams input;
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nullptr;
        return ctx_.language_->SemanticTokensRange(doc->text, input.range).Encode();
    }

    auto InlayHint(const nlohmann::json &params) -> nlohmann::json {
        lsp::InlayHintParams input;
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();
        auto           hints = ctx_.language_->InlayHints(doc->text, input.range);
        nlohmann::json arr   = nlohmann::json::array();
        for (auto &h : hints)
            arr.push_back(h.Encode());
        return arr;
    }

    auto InlayHintResolve(const nlohmann::json &params) -> nlohmann::json {
        return params;  // hints are fully resolved at request time
    }

    auto CodeLens(const nlohmann::json &params) -> nlohmann::json {
        lsp::CodeLensParams input;
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();
        auto           lenses = ctx_.language_->CodeLens(doc->text);
        nlohmann::json arr    = nlohmann::json::array();
        for (auto &lens : lenses) {
            // 将 URI 注入命令参数，供 workspace/executeCommand 使用
            if (!lens.command.command.empty())
                lens.command.arguments = {input.textDocument.uri};
            arr.push_back(lens.Encode());
        }
        return arr;
    }

    auto CodeLensResolve(const nlohmann::json &params) -> nlohmann::json {
        return params;  // already resolved at request time
    }

    auto DocumentLink(const nlohmann::json &params) -> nlohmann::json {
        lsp::DocumentLinkParams input;
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();
        auto           links = ctx_.language_->DocumentLinks(input.textDocument.uri, doc->text);
        nlohmann::json arr   = nlohmann::json::array();
        for (auto &l : links)
            arr.push_back(l.Encode());
        return arr;
    }

    auto DocumentLinkResolve(const nlohmann::json &params) -> nlohmann::json {
        return params;  // target already embedded
    }

    auto DocumentColor(const nlohmann::json &params) -> nlohmann::json {
        lsp::DocumentColorParams input;
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();
        auto           colors = ctx_.language_->DocumentColors(doc->text);
        nlohmann::json arr    = nlohmann::json::array();
        for (auto &c : colors)
            arr.push_back(c.Encode());
        return arr;
    }

    auto ColorPresentation(const nlohmann::json &params) -> nlohmann::json {
        lsp::ColorPresentationParams input;
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();
        auto           presentations = ctx_.language_->ColorPresentations(doc->text, input.color, input.range);
        nlohmann::json arr           = nlohmann::json::array();
        for (auto &p : presentations)
            arr.push_back(p.Encode());
        return arr;
    }

    auto InlineValue(const nlohmann::json &params) -> nlohmann::json {
        lsp::InlineValueParams input;
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();
        auto           values = ctx_.language_->InlineValues(doc->text, input.range);
        nlohmann::json arr    = nlohmann::json::array();
        for (auto &v : values)
            arr.push_back(v.Encode());
        return arr;
    }

private:
    Context &ctx_;
};

}  // namespace application::use_case::language
