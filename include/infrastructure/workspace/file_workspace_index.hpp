#pragma once

#include "domain/repository/workspace_repository.hpp"
#include "infrastructure/common/uri.hpp"

#include <algorithm>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace infrastructure::workspace {

// 基于本地文件系统的后台工作区索引实现（domain::repository::WorkspaceRepository port）。
class FileWorkspaceIndex final : public domain::repository::WorkspaceRepository {
public:
    FileWorkspaceIndex() {
        workspaceThread_ = std::thread([this] {
            IndexWorker();
        });
    }

    ~FileWorkspaceIndex() override {
        {
            std::lock_guard lk(bgMutex_);
            bgStop_    = true;
            bgPending_ = false;
        }
        bgCv_.notify_all();
        if (workspaceThread_.joinable())
            workspaceThread_.join();
    }

    void SetFolders(std::vector<domain::repository::WorkspaceFolder> folders) override {
        WaitForWorkspaceIndexReady();
        {
            std::lock_guard lk(workspaceMutex_);
            workspaceFolders_ = std::move(folders);
        }
        RequestWorkspaceIndexRefresh();
    }

    void ChangeFolders(const std::vector<std::string>                         &removedFolderUris,
                       const std::vector<domain::repository::WorkspaceFolder> &addedFolders) override {
        WaitForWorkspaceIndexReady();
        {
            std::lock_guard lk(workspaceMutex_);
            for (const auto &uri : removedFolderUris) {
                workspaceFolders_.erase(std::remove_if(workspaceFolders_.begin(),
                                                       workspaceFolders_.end(),
                                                       [&](const domain::repository::WorkspaceFolder &f) {
                                                           return f.uri == uri;
                                                       }),
                                        workspaceFolders_.end());
            }
            for (const auto &added : addedFolders) {
                const bool exists = std::any_of(workspaceFolders_.begin(),
                                                workspaceFolders_.end(),
                                                [&](const domain::repository::WorkspaceFolder &f) {
                                                    return f.uri == added.uri;
                                                });
                if (!exists)
                    workspaceFolders_.push_back(added);
            }
        }
        RequestWorkspaceIndexRefresh();
    }

    auto DiskDocuments() const -> std::vector<domain::repository::WorkspaceDocument> override {
        WaitForWorkspaceIndexReady();
        std::lock_guard                                    lk(workspaceMutex_);
        std::vector<domain::repository::WorkspaceDocument> result;
        result.reserve(workspaceFiles_.size());
        for (const auto &[uri, text] : workspaceFiles_)
            result.push_back(domain::repository::WorkspaceDocument{uri, text, false, 0});
        return result;
    }

    auto TextFor(const std::string &uri) const -> std::optional<std::string> override {
        WaitForWorkspaceIndexReady();
        std::lock_guard lk(workspaceMutex_);
        const auto      it = workspaceFiles_.find(uri);
        if (it == workspaceFiles_.end())
            return std::nullopt;
        return it->second;
    }

    auto IsInWorkspace(const std::string &uri) const -> bool override {
        std::lock_guard lk(workspaceMutex_);
        return IsInWorkspaceLocked(uri);
    }

    void RefreshFile(const std::string &uri) override {
        WaitForWorkspaceIndexReady();
        std::lock_guard lk(workspaceMutex_);
        if (IsInWorkspaceLocked(uri))
            RefreshDiskFileLocked(uri);
    }

    void SaveDocument(const std::string &uri, const std::string &text) override {
        WaitForWorkspaceIndexReady();
        std::lock_guard lk(workspaceMutex_);
        if (!IsInWorkspaceLocked(uri))
            return;
        workspaceFiles_[uri] = text;
        if (const auto path = infrastructure::common::FileUriToPath(uri))
            UpdateWorkspaceFileMetaLocked(uri, *path);
    }

    void CloseDocument(const std::string &uri) override {
        WaitForWorkspaceIndexReady();
        std::lock_guard lk(workspaceMutex_);
        if (IsInWorkspaceLocked(uri))
            RefreshDiskFileLocked(uri);
        else
            EraseWorkspaceFileLocked(uri);
    }

    void EraseFile(const std::string &uri) override {
        WaitForWorkspaceIndexReady();
        std::lock_guard lk(workspaceMutex_);
        EraseWorkspaceFileLocked(uri);
    }

    void RenameFile(const std::string &oldUri, const std::string &newUri) override {
        WaitForWorkspaceIndexReady();
        std::lock_guard lk(workspaceMutex_);
        if (auto it = workspaceFiles_.find(oldUri); it != workspaceFiles_.end()) {
            auto text = std::move(it->second);
            workspaceFiles_.erase(it);
            workspaceFiles_[newUri] = std::move(text);
            if (auto mit = workspaceFileMeta_.find(oldUri); mit != workspaceFileMeta_.end()) {
                workspaceFileMeta_[newUri] = mit->second;
                workspaceFileMeta_.erase(mit);
            } else if (const auto path = infrastructure::common::FileUriToPath(newUri)) {
                UpdateWorkspaceFileMetaLocked(newUri, *path);
            }
        } else if (IsInWorkspaceLocked(newUri)) {
            RefreshDiskFileLocked(newUri);
        }
    }

private:
    struct WorkspaceFileMeta {
        std::filesystem::file_time_type writeTime{};
        std::uintmax_t                  size{0};
    };

    std::vector<domain::repository::WorkspaceFolder>   workspaceFolders_;
    std::unordered_map<std::string, std::string>       workspaceFiles_;
    std::unordered_map<std::string, WorkspaceFileMeta> workspaceFileMeta_;

    mutable std::mutex              workspaceMutex_;
    mutable std::mutex              bgMutex_;
    mutable std::condition_variable bgCv_;
    mutable std::condition_variable bgDoneCv_;
    bool                            bgStop_{false};
    bool                            bgPending_{false};
    bool                            bgRunning_{false};
    std::uint64_t                   bgRequestedGeneration_{0};
    std::uint64_t                   bgCompletedGeneration_{0};
    std::thread                     workspaceThread_;

    void RequestWorkspaceIndexRefresh() {
        {
            std::lock_guard lk(bgMutex_);
            ++bgRequestedGeneration_;
            bgPending_ = true;
        }
        bgCv_.notify_one();
    }

    void WaitForWorkspaceIndexReady() const {
        std::unique_lock lk(bgMutex_);
        bgDoneCv_.wait(lk, [&] {
            return !bgPending_ && !bgRunning_ && bgCompletedGeneration_ >= bgRequestedGeneration_;
        });
    }

    void IndexWorker() {
        for (;;) {
            std::uint64_t target = 0;
            {
                std::unique_lock lk(bgMutex_);
                bgCv_.wait(lk, [&] {
                    return bgStop_ || bgPending_;
                });
                if (bgStop_ && !bgPending_)
                    return;
                bgPending_ = false;
                bgRunning_ = true;
                target     = bgRequestedGeneration_;
            }
            {
                std::lock_guard lk(workspaceMutex_);
                try {
                    RefreshWorkspaceIndexLocked();
                } catch (...) {
                    // 后台索引失败不应终止进程；下一次事件可重新触发扫描
                }
            }
            {
                std::lock_guard lk(bgMutex_);
                bgRunning_ = false;
                if (target > bgCompletedGeneration_)
                    bgCompletedGeneration_ = target;
            }
            bgDoneCv_.notify_all();
            {
                std::lock_guard lk(bgMutex_);
                if (bgStop_)
                    return;
            }
        }
    }

    static auto IsDotFile(const std::filesystem::path &path) -> bool {
        const auto ext = path.extension().string();
        return ext == ".dot" || ext == ".gv";
    }

    static auto IsPathUnderRoot(const std::filesystem::path &path, const std::filesystem::path &root) -> bool {
        const auto str     = path.lexically_normal().generic_string();
        auto       rootStr = root.lexically_normal().generic_string();
        while (rootStr.size() > 1 && rootStr.back() == '/')
            rootStr.pop_back();
        if (rootStr.empty())
            return false;
        if (str == rootStr)
            return true;
        return str.size() > rootStr.size() && str.compare(0, rootStr.size(), rootStr) == 0
            && (rootStr.back() == '/' || str[rootStr.size()] == '/');
    }

    static auto ReadFileText(const std::filesystem::path &path) -> std::optional<std::string> {
        std::ifstream in(path, std::ios::binary);
        if (!in)
            return std::nullopt;
        return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    }

    auto IsInWorkspaceLocked(const std::string &uri) const -> bool {
        const auto path = infrastructure::common::FileUriToPath(uri);
        if (!path)
            return false;
        for (const auto &folder : workspaceFolders_) {
            const auto root = infrastructure::common::FileUriToPath(folder.uri);
            if (root && IsPathUnderRoot(*path, *root))
                return true;
        }
        return false;
    }

    void EraseWorkspaceFileLocked(const std::string &uri) {
        workspaceFiles_.erase(uri);
        workspaceFileMeta_.erase(uri);
    }

    void UpdateWorkspaceFileMetaLocked(const std::string &uri, const std::filesystem::path &path) {
        std::error_code ec;
        const auto      writeTime = std::filesystem::last_write_time(path, ec);
        if (ec) {
            workspaceFileMeta_.erase(uri);
            return;
        }
        const auto size = std::filesystem::file_size(path, ec);
        if (ec) {
            workspaceFileMeta_.erase(uri);
            return;
        }
        workspaceFileMeta_[uri] = WorkspaceFileMeta{writeTime, size};
    }

    auto IsWorkspaceFileUnchangedLocked(const std::string &uri, const std::filesystem::path &path) const -> bool {
        if (!workspaceFiles_.contains(uri))
            return false;
        const auto metaIt = workspaceFileMeta_.find(uri);
        if (metaIt == workspaceFileMeta_.end())
            return false;
        std::error_code ec;
        const auto      writeTime = std::filesystem::last_write_time(path, ec);
        if (ec || metaIt->second.writeTime != writeTime)
            return false;
        const auto size = std::filesystem::file_size(path, ec);
        return !ec && metaIt->second.size == size;
    }

    void ScanWorkspaceFolderLocked(const domain::repository::WorkspaceFolder &folder) {
        const auto root = infrastructure::common::FileUriToPath(folder.uri);
        if (!root)
            return;
        std::error_code ec;
        if (!std::filesystem::is_directory(*root, ec) || ec)
            return;
        std::filesystem::recursive_directory_iterator it(*root,
                                                         std::filesystem::directory_options::skip_permission_denied,
                                                         ec);
        std::filesystem::recursive_directory_iterator end;
        if (ec)
            return;
        std::set<std::string> seen;
        for (; it != end; it.increment(ec)) {
            if (ec) {
                ec.clear();
                continue;
            }
            std::error_code fileEc;
            if (!it->is_regular_file(fileEc) || fileEc)
                continue;
            if (!IsDotFile(it->path()))
                continue;
            const auto path = it->path().lexically_normal();
            const auto uri  = infrastructure::common::PathToFileUri(path);
            seen.insert(uri);
            if (IsWorkspaceFileUnchangedLocked(uri, path))
                continue;
            auto text = ReadFileText(path);
            if (!text) {
                EraseWorkspaceFileLocked(uri);
                continue;
            }
            workspaceFiles_[uri] = std::move(*text);
            UpdateWorkspaceFileMetaLocked(uri, path);
        }
        // 清理该文件夹下已不存在的缓存文件
        for (auto it2 = workspaceFiles_.begin(); it2 != workspaceFiles_.end();) {
            const auto path = infrastructure::common::FileUriToPath(it2->first);
            if (path && IsPathUnderRoot(*path, *root) && !seen.contains(it2->first)) {
                workspaceFileMeta_.erase(it2->first);
                it2 = workspaceFiles_.erase(it2);
            } else {
                ++it2;
            }
        }
    }

    void RefreshWorkspaceIndexLocked() {
        // 移除不再属于任何工作区文件夹的缓存（文件夹集合可能已变化）
        for (auto it = workspaceFiles_.begin(); it != workspaceFiles_.end();) {
            bool keep = false;
            if (const auto path = infrastructure::common::FileUriToPath(it->first)) {
                for (const auto &folder : workspaceFolders_) {
                    if (const auto root = infrastructure::common::FileUriToPath(folder.uri);
                        root && IsPathUnderRoot(*path, *root)) {
                        keep = true;
                        break;
                    }
                }
            }
            if (!keep) {
                workspaceFileMeta_.erase(it->first);
                it = workspaceFiles_.erase(it);
            } else {
                ++it;
            }
        }
        for (const auto &folder : workspaceFolders_)
            ScanWorkspaceFolderLocked(folder);
    }

    void RefreshDiskFileLocked(const std::string &uri) {
        const auto path = infrastructure::common::FileUriToPath(uri);
        if (!path) {
            EraseWorkspaceFileLocked(uri);
            return;
        }
        std::error_code ec;
        if (!std::filesystem::is_regular_file(*path, ec) || ec || !IsDotFile(*path)) {
            EraseWorkspaceFileLocked(uri);
            return;
        }
        auto text = ReadFileText(*path);
        if (!text) {
            EraseWorkspaceFileLocked(uri);
            return;
        }
        workspaceFiles_[uri] = std::move(*text);
        UpdateWorkspaceFileMetaLocked(uri, *path);
    }
};

}  // namespace infrastructure::workspace
