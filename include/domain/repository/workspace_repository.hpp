#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace domain::repository {

struct WorkspaceFolder {
    std::string uri;
    std::string name;
};

struct WorkspaceDocument {
    std::string  uri;
    std::string  text;
    bool         open{false};
    std::int64_t version{0};
};

// 工作区文件索引端口：由应用层依赖，基础设施层提供实现。
class WorkspaceRepository {
public:
    virtual ~WorkspaceRepository() = default;

    virtual void SetFolders(std::vector<WorkspaceFolder> folders) = 0;
    virtual void ChangeFolders(const std::vector<std::string>     &removedFolderUris,
                               const std::vector<WorkspaceFolder> &addedFolders)
        = 0;

    virtual auto DiskDocuments() const -> std::vector<WorkspaceDocument>             = 0;
    virtual auto TextFor(const std::string &uri) const -> std::optional<std::string> = 0;
    virtual auto IsInWorkspace(const std::string &uri) const -> bool                 = 0;

    virtual void RefreshFile(const std::string &uri)                              = 0;
    virtual void SaveDocument(const std::string &uri, const std::string &text)    = 0;
    virtual void CloseDocument(const std::string &uri)                            = 0;
    virtual void EraseFile(const std::string &uri)                                = 0;
    virtual void RenameFile(const std::string &oldUri, const std::string &newUri) = 0;
};

}  // namespace domain::repository
