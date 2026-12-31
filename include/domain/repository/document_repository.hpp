#pragma once

#include "domain/entity/document.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace domain::repository {

struct TextChange {
    bool        hasRange{false};
    std::size_t startByte{0};
    std::size_t endByte{0};
    std::string text;
};

// 打开文档仓储端口；实现位于 infrastructure/persistence。
class DocumentRepository {
public:
    virtual ~DocumentRepository() = default;

    virtual auto Get(const std::string &uri) const -> const entity::DocumentEntry *                      = 0;
    virtual auto GetAllEntries() const -> const std::unordered_map<std::string, entity::DocumentEntry> & = 0;

    virtual void Open(entity::DocumentEntry entry) = 0;
    virtual auto Change(const std::string &uri, std::int64_t version, const std::vector<TextChange> &changes) -> bool
        = 0;
    virtual void Save(const std::string &uri, const std::string &text)           = 0;
    virtual void Close(const std::string &uri)                                   = 0;
    virtual void RenameUri(const std::string &oldUri, const std::string &newUri) = 0;
    virtual void Erase(const std::string &uri)                                   = 0;
};

}  // namespace domain::repository
