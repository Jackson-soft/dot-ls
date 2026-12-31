#pragma once

// 工作区与文件事件用例

#include "application/use_case/context.hpp"

namespace application::use_case::workspace {

class WorkspaceUseCase {
public:
    explicit WorkspaceUseCase(Context &ctx) : ctx_(ctx) {}

    auto DidRenameFiles(const nlohmann::json &params) -> nlohmann::json {
        lsp::RenameFilesParams input;
        input.Decode(params);
        for (const auto &f : input.files) {
            ctx_.document_->RenameUri(f.oldUri, f.newUri);
            ctx_.RenameDocumentCaches(f.oldUri, f.newUri);
            ctx_.workspaceIndex_->RenameFile(f.oldUri, f.newUri);
        }
        return nlohmann::json::object();
    }

    auto DidDeleteFiles(const nlohmann::json &params) -> nlohmann::json {
        lsp::DeleteFilesParams input;
        input.Decode(params);
        for (const auto &f : input.files) {
            ctx_.document_->Erase(f.uri);
            ctx_.workspaceIndex_->EraseFile(f.uri);
            ctx_.EraseDocumentCaches(f.uri);
        }
        return nlohmann::json::object();
    }

    auto DidCreateFiles(const nlohmann::json &params) -> nlohmann::json {
        lsp::CreateFilesParams input;
        input.Decode(params);
        for (const auto &f : input.files) {
            ctx_.EraseDocumentCaches(f.uri);
            ctx_.workspaceIndex_->RefreshFile(f.uri);
        }
        return nlohmann::json::object();
    }

    auto WillCreateFiles(const nlohmann::json &params) -> nlohmann::json {
        lsp::CreateFilesParams input;
        input.Decode(params);
        return nullptr;  // 当前无需在文件创建前修改其他文档
    }

    auto WillDeleteFiles(const nlohmann::json &params) -> nlohmann::json {
        lsp::DeleteFilesParams input;
        input.Decode(params);
        std::set<std::string> deletedPaths;
        std::set<std::string> deletedDirs;
        for (const auto &f : input.files) {
            if (auto path = ctx_.uriToPath(f.uri)) {
                const auto      norm = path->lexically_normal();
                std::error_code ec;
                if (std::filesystem::is_directory(norm, ec) && !ec)
                    deletedDirs.insert(norm.generic_string());
                else
                    deletedPaths.insert(norm.generic_string());
            }
        }
        if (deletedPaths.empty() && deletedDirs.empty())
            return nullptr;
        lsp::WorkspaceEdit edit;
        for (const auto &wd : ctx_.CollectWorkspaceDocuments()) {
            auto edits = ctx_.language_->RemoveFileLinks(wd.uri, deletedPaths, wd.text, deletedDirs);
            if (!edits.empty())
                edit.changes[wd.uri] = std::move(edits);
        }
        if (edit.changes.empty())
            return nullptr;
        return edit.Encode();
    }

    auto DidChangeWatchedFiles(const nlohmann::json &params) -> nlohmann::json {
        lsp::DidChangeWatchedFilesParams input;
        input.Decode(params);
        for (const auto &change : input.changes) {
            ctx_.EraseDocumentCaches(change.uri);
            if (change.type == static_cast<int>(lsp::FileChangeType::Deleted)) {
                ctx_.workspaceIndex_->EraseFile(change.uri);
                continue;
            }
            ctx_.workspaceIndex_->RefreshFile(change.uri);
        }
        return nlohmann::json::object();
    }

    auto DidChangeWorkspaceFolders(const nlohmann::json &params) -> nlohmann::json {
        lsp::DidChangeWorkspaceFoldersParams input;
        input.Decode(params);
        std::vector<std::string>                         removedUris;
        std::vector<domain::repository::WorkspaceFolder> addedFolders;
        for (const auto &removed : input.event.removed)
            removedUris.push_back(removed.uri);
        for (const auto &added : input.event.added)
            addedFolders.push_back(domain::repository::WorkspaceFolder{added.uri, added.name});
        ctx_.workspaceIndex_->ChangeFolders(removedUris, addedFolders);
        ctx_.diagnosticCache_.clear();
        return nlohmann::json::object();
    }

    auto SetWorkspaceFolders(const nlohmann::json &folders) -> nlohmann::json {
        if (!folders.is_array())
            return nlohmann::json::object();
        std::vector<domain::repository::WorkspaceFolder> next;
        for (const auto &item : folders) {
            if (!item.is_object() || !item.contains("uri") || !item["uri"].is_string())
                continue;
            domain::repository::WorkspaceFolder folder;
            folder.uri = item["uri"].template get<std::string>();
            if (item.contains("name") && item["name"].is_string())
                folder.name = item["name"].template get<std::string>();
            next.push_back(std::move(folder));
        }
        ctx_.workspaceIndex_->SetFolders(std::move(next));
        ctx_.diagnosticCache_.clear();
        return nlohmann::json::object();
    }

    auto WillRenameFiles(const nlohmann::json &params) -> nlohmann::json {
        lsp::RenameFilesParams input;
        input.Decode(params);
        lsp::WorkspaceEdit edit;
        for (const auto &f : input.files) {
            for (const auto &wd : ctx_.CollectWorkspaceDocuments()) {
                auto edits = ctx_.language_->RenameFileLinks(wd.uri, f.oldUri, f.newUri, wd.text);
                if (!edits.empty()) {
                    auto &dst = edit.changes[wd.uri];
                    dst.insert(dst.end(), std::make_move_iterator(edits.begin()), std::make_move_iterator(edits.end()));
                }
            }
        }
        if (edit.changes.empty())
            return nullptr;
        return edit.Encode();
    }

    auto ApplySettings(const nlohmann::json &settings) -> nlohmann::json {
        if (!settings.is_object())
            return nlohmann::json{};
        const nlohmann::json *fmt = &settings;
        if (settings.contains("formatting") && settings["formatting"].is_object())
            fmt = &settings["formatting"];
        if (fmt->contains("tabSize") && (*fmt)["tabSize"].is_number_integer())
            ctx_.defaultFormatting_.tabSize = (*fmt)["tabSize"].template get<uint32_t>();
        if (fmt->contains("insertSpaces") && (*fmt)["insertSpaces"].is_boolean())
            ctx_.defaultFormatting_.insertSpaces = (*fmt)["insertSpaces"].template get<bool>();
        if (fmt->contains("trimTrailingWhitespace") && (*fmt)["trimTrailingWhitespace"].is_boolean())
            ctx_.defaultFormatting_.trimTrailingWhitespace = (*fmt)["trimTrailingWhitespace"].template get<bool>();
        if (fmt->contains("insertFinalNewline") && (*fmt)["insertFinalNewline"].is_boolean())
            ctx_.defaultFormatting_.insertFinalNewline = (*fmt)["insertFinalNewline"].template get<bool>();
        if (fmt->contains("trimFinalNewlines") && (*fmt)["trimFinalNewlines"].is_boolean())
            ctx_.defaultFormatting_.trimFinalNewlines = (*fmt)["trimFinalNewlines"].template get<bool>();
        return nlohmann::json{};
    }

    auto DidChangeConfiguration(const nlohmann::json &params) -> nlohmann::json {
        if (params.contains("settings") && params["settings"].is_object()) {
            const auto &settings = params["settings"];
            if (settings.contains("dot-ls") && settings["dot-ls"].is_object())
                ApplySettings(settings["dot-ls"]);
            else
                ApplySettings(settings);
        }
        return nlohmann::json{};
    }

    auto WorkspaceSymbol(const nlohmann::json &params) -> nlohmann::json {
        lsp::WorkspaceSymbolParams input;
        input.Decode(params);
        nlohmann::json arr = nlohmann::json::array();
        for (const auto &wd : ctx_.CollectWorkspaceDocuments()) {
            auto syms = ctx_.language_->DocumentSymbols(wd.text);
            ctx_.flattenSymbols(syms, wd.uri, input.query, arr, {}, ctx_.clientWorkspaceSymbolResolveLocation_);
        }
        return arr;
    }

    auto WorkspaceSymbolResolve(const nlohmann::json &params) -> nlohmann::json {
        nlohmann::json result = params;
        // 若客户端只拿到部分位置（仅有 uri），且 data 中带有 range，则补充完整 location
        if (result.contains("location") && result["location"].is_object() && !result["location"].contains("range")
            && result.contains("data") && result["data"].is_object() && result["data"].contains("range")) {
            result["location"]["range"] = result["data"]["range"];
        }
        return result;
    }

private:
    Context &ctx_;
};

}  // namespace application::use_case::workspace
