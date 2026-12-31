#pragma once

// 文档同步与内容用例

#include "application/use_case/context.hpp"

namespace application::use_case::document {

class DocumentUseCase {
public:
    explicit DocumentUseCase(Context &ctx) : ctx_(ctx) {}

    auto DidOpen(const nlohmann::json &params) -> nlohmann::json {
        auto input = lsp::DidOpenTextDocumentParams();
        input.Decode(params);
        ctx_.document_->Open(application::mapper::ToDocumentEntry(input));
        ctx_.EraseDocumentCaches(input.textDocument.uri);
        return nlohmann::json::object();
    }

    auto DidSave(const nlohmann::json &params) -> nlohmann::json {
        auto input = lsp::DidSaveTextDocumentParams();
        input.Decode(params);
        if (!input.text.empty())
            ctx_.document_->Save(input.textDocument.uri, input.text);
        ctx_.diagnosticCache_.erase(input.textDocument.uri);
        if (const auto *doc = ctx_.document_->Get(input.textDocument.uri))
            ctx_.workspaceIndex_->SaveDocument(input.textDocument.uri, doc->text);
        return nlohmann::json::object();
    }

    auto DidChange(const nlohmann::json &params) -> nlohmann::json {
        auto input = lsp::DidChangeTextDocumentParams();
        input.Decode(params);
        if (const auto *doc = ctx_.document_->Get(input.textDocument.uri);
            doc && input.textDocument.version > doc->version) {
            auto changes = application::mapper::ToTextChanges(doc->text, input, ctx_.positionEncoding_->Current());
            ctx_.document_->Change(input.textDocument.uri, input.textDocument.version, changes);
        }
        // 文档内容变化后旧诊断结果失效，避免 pull diagnostics 凭 previousResultId
        // 命中旧缓存而错误返回 unchanged。
        ctx_.diagnosticCache_.erase(input.textDocument.uri);
        return nlohmann::json::object();
    }

    auto DidClose(const nlohmann::json &params) -> nlohmann::json {
        auto input = lsp::DidCloseTextDocumentParams();
        input.Decode(params);
        ctx_.document_->Close(input.textDocument.uri);
        ctx_.EraseDocumentCaches(input.textDocument.uri);
        ctx_.workspaceIndex_->CloseDocument(input.textDocument.uri);
        return nlohmann::json::object();
    }

    auto WillSave(const nlohmann::json &params) -> nlohmann::json {
        lsp::WillSaveTextDocumentParams input;
        input.Decode(params);
        return nlohmann::json::object();
    }

    auto WillSaveWaitUntil(const nlohmann::json &params) -> nlohmann::json {
        lsp::WillSaveTextDocumentParams input;
        input.Decode(params);
        const auto *doc = ctx_.document_->Get(input.textDocument.uri);
        if (!doc)
            return nlohmann::json::array();
        auto           edits = ctx_.language_->Formatting(doc->text, ctx_.defaultFormatting_);
        nlohmann::json arr   = nlohmann::json::array();
        for (auto &e : edits)
            arr.push_back(e.Encode());
        return arr;
    }

    auto TextDocumentContent(const nlohmann::json &params) -> nlohmann::json {
        lsp::TextDocumentContentParams input;
        input.Decode(params);
        if (input.uri.empty())
            return nullptr;
        // 仅支持配置声明的 schemes: file / untitled
        const auto colon = input.uri.find(':');
        if (colon == std::string::npos)
            return nullptr;
        const auto scheme = input.uri.substr(0, colon);
        if (scheme != "file" && scheme != "untitled")
            return nullptr;
        if (const auto *doc = ctx_.document_->Get(input.uri)) {
            lsp::TextDocumentContentResult result;
            result.text = doc->text;
            return result.Encode();
        }
        // 未打开的文档：对 file:// URI 尝试从磁盘读取（untitled 未打开时无内容）
        if (scheme == "file") {
            if (auto path = ctx_.uriToPath(input.uri)) {
                std::ifstream in(*path, std::ios::binary);
                if (in) {
                    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                    lsp::TextDocumentContentResult result;
                    result.text = std::move(text);
                    return result.Encode();
                }
            }
        }
        return nullptr;
    }

private:
    Context &ctx_;
};

}  // namespace application::use_case::document
