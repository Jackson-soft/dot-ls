#pragma once

#include "domain/repository/document_repository.hpp"

#include <algorithm>
#include <cstdint>
#include <unordered_map>
#include <utility>

namespace infrastructure::persistence {

class MemoryDocumentRepository final : public domain::repository::DocumentRepository {
public:
    auto Get(const std::string &uri) const -> const domain::entity::DocumentEntry * override {
        const auto it = store_.find(uri);
        return it != store_.end() ? &it->second : nullptr;
    }

    auto GetAllEntries() const -> const std::unordered_map<std::string, domain::entity::DocumentEntry> & override {
        return store_;
    }

    void Open(domain::entity::DocumentEntry entry) override {
        store_[entry.uri] = std::move(entry);
    }

    auto Change(const std::string                                 &uri,
                std::int64_t                                       version,
                const std::vector<domain::repository::TextChange> &changes) -> bool override {
        const auto it = store_.find(uri);
        if (it == store_.end())
            return false;
        // 版本号必须单调递增
        if (version <= it->second.version)
            return false;
        it->second.version = version;
        auto &text         = it->second.text;
        for (const auto &change : changes) {
            if (change.hasRange) {
                const auto start = std::min(change.startByte, text.size());
                const auto end   = std::min(std::max(start, change.endByte), text.size());
                text.replace(start, end - start, change.text);
            } else {
                text = change.text;  // Full 同步：整篇替换
            }
        }
        return true;
    }

    void Save(const std::string &uri, const std::string &text) override {
        if (text.empty())
            return;
        if (const auto it = store_.find(uri); it != store_.end())
            it->second.text = text;
    }

    void Close(const std::string &uri) override {
        store_.erase(uri);
    }

    void RenameUri(const std::string &oldUri, const std::string &newUri) override {
        if (const auto it = store_.find(oldUri); it != store_.end()) {
            auto entry = std::move(it->second);
            entry.uri  = newUri;
            store_.erase(it);
            store_[newUri] = std::move(entry);
        }
    }

    void Erase(const std::string &uri) override {
        store_.erase(uri);
    }

private:
    std::unordered_map<std::string, domain::entity::DocumentEntry> store_;
};

}  // namespace infrastructure::persistence
