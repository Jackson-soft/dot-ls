#pragma once

#include "domain/entity/document.hpp"
#include "domain/repository/document_repository.hpp"
#include "domain/value_object/text_encoding.hpp"
#include "protocol/lsp/document.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace application::mapper {

inline auto ToDocumentEntry(const lsp::DidOpenTextDocumentParams &params) -> domain::entity::DocumentEntry {
    domain::entity::DocumentEntry entry;
    entry.uri        = params.textDocument.uri;
    entry.languageId = params.textDocument.languageId;
    entry.version    = params.textDocument.version;
    entry.text       = params.textDocument.text;
    return entry;
}

inline auto AbsoluteByteOffset(const std::string                     &text,
                               const lsp::Position                   &pos,
                               domain::value_object::PositionEncoding encoding) -> std::size_t {
    std::size_t   byte = 0;
    std::uint64_t line = 0;
    while (line < pos.line) {
        const auto nl = text.find('\n', byte);
        if (nl == std::string::npos)
            return text.size();
        byte = nl + 1;
        ++line;
    }
    const auto row = domain::value_object::LineTextAt(text, pos.line);
    return byte + domain::value_object::PositionToByte(row, pos.character, encoding);
}

// 将 LSP 增量/全量 contentChanges 转换为连续的字节区间修改。
// offsets 基于“应用前一个修改后的文本”计算，与仓储按顺序应用时的状态一致。
inline auto ToTextChanges(const std::string                      &currentText,
                          const lsp::DidChangeTextDocumentParams &params,
                          domain::value_object::PositionEncoding  encoding)
    -> std::vector<domain::repository::TextChange> {
    std::vector<domain::repository::TextChange> changes;
    changes.reserve(params.contentChanges.size());
    std::string text = currentText;
    for (const auto &change : params.contentChanges) {
        domain::repository::TextChange mapped;
        mapped.text = change.text;
        if (change.hasRange) {
            const auto start = AbsoluteByteOffset(text, change.range.start, encoding);
            const auto end   = std::max(start, AbsoluteByteOffset(text, change.range.end, encoding));
            mapped.hasRange  = true;
            mapped.startByte = start;
            mapped.endByte   = end;
            text.replace(start, end - start, change.text);
        } else {
            mapped.hasRange = false;
            text            = change.text;
        }
        changes.push_back(std::move(mapped));
    }
    return changes;
}

}  // namespace application::mapper
