#pragma once

#include "protocol/lsp/basic.hpp"
#include "protocol/lsp/lifecycle.hpp"

#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace lsp {

// ── LSP 3.18: Text Document Content ──────────────────────────────────────────

// workspace/textDocumentContent 请求参数（client -> server）
struct TextDocumentContentParams : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("uri") && input["uri"].is_string())
            uri = input["uri"].template get<std::string>();
    }

    std::string uri;
};

struct TextDocumentContentResult : public Protocol {
    auto Encode() -> nlohmann::json override {
        return nlohmann::json{{"text", text}};
    }

    std::string text;
};

// workspace/textDocumentContent/refresh 请求参数（server -> client）
struct TextDocumentContentRefreshParams : public Protocol {
    auto Encode() -> nlohmann::json override {
        return nlohmann::json{{"uri", uri}};
    }

    std::string uri;
};

// ── LSP 3.16: Workspace Folders ────────────────────────────────────────────

struct WorkspaceFoldersChangeEvent : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("added") && input["added"].is_array()) {
            for (const auto &f : input["added"]) {
                WorkspaceFolder wf;
                wf.Decode(f);
                added.push_back(std::move(wf));
            }
        }
        if (input.contains("removed") && input["removed"].is_array()) {
            for (const auto &f : input["removed"]) {
                WorkspaceFolder wf;
                wf.Decode(f);
                removed.push_back(std::move(wf));
            }
        }
    }

    std::vector<WorkspaceFolder> added;
    std::vector<WorkspaceFolder> removed;
};

struct DidChangeWorkspaceFoldersParams : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("event") && input["event"].is_object())
            event.Decode(input["event"]);
    }

    WorkspaceFoldersChangeEvent event;
};

// ── LSP 3.16: Workspace File Operations ────────────────────────────────

struct FileCreate : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("uri") && input["uri"].is_string())
            uri = input["uri"].template get<std::string>();
    }

    std::string uri;
};

struct CreateFilesParams : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("files") && input["files"].is_array()) {
            for (const auto &f : input["files"]) {
                FileCreate file;
                file.Decode(f);
                files.push_back(std::move(file));
            }
        }
    }

    std::vector<FileCreate> files;
};

struct FileRename : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("oldUri") && input["oldUri"].is_string())
            oldUri = input["oldUri"].template get<std::string>();
        if (input.contains("newUri") && input["newUri"].is_string())
            newUri = input["newUri"].template get<std::string>();
    }

    std::string oldUri;
    std::string newUri;
};

struct RenameFilesParams : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("files") && input["files"].is_array()) {
            for (const auto &f : input["files"]) {
                FileRename file;
                file.Decode(f);
                files.push_back(std::move(file));
            }
        }
    }

    std::vector<FileRename> files;
};

struct FileDelete : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("uri") && input["uri"].is_string())
            uri = input["uri"].template get<std::string>();
    }

    std::string uri;
};

struct DeleteFilesParams : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("files") && input["files"].is_array()) {
            for (const auto &f : input["files"]) {
                FileDelete file;
                file.Decode(f);
                files.push_back(std::move(file));
            }
        }
    }

    std::vector<FileDelete> files;
};

// ── LSP 3.17: workspace/didChangeWatchedFiles ──────────────────────────────

enum class FileChangeType : int { Created = 1, Changed = 2, Deleted = 3 };

struct FileEvent : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("uri") && input["uri"].is_string())
            uri = input["uri"].template get<std::string>();
        if (input.contains("type") && input["type"].is_number_integer())
            type = input["type"].template get<int>();
    }

    std::string uri;
    int         type{0};
};

struct DidChangeWatchedFilesParams : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("changes") && input["changes"].is_array()) {
            for (const auto &c : input["changes"]) {
                FileEvent ev;
                ev.Decode(c);
                changes.push_back(std::move(ev));
            }
        }
    }

    std::vector<FileEvent> changes;
};

}  // namespace lsp
