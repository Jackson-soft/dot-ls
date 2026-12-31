#pragma once

#include <cstdint>
#include <string>

namespace domain::entity {

// 内存中的文档快照（领域实体数据）。
struct DocumentEntry {
    std::string  uri;
    std::string  languageId;
    std::int64_t version{0};
    std::string  text;
};

}  // namespace domain::entity
