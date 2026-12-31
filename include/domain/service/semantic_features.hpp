#pragma once

// 语义 token

#include "domain/service/language_support.hpp"

namespace domain::service {

class SemanticTokenFeatures : public virtual LanguageSupport {
protected:
    SemanticTokenFeatures() = default;

public:
    auto SemanticTokensFull(const std::string &text) -> lsp::SemanticTokens {
        auto                tree = parseCached(text);
        auto                raw  = parser_->SemanticTokens(tree, text);  // 字节偏移，delta 编码
        lsp::SemanticTokens result;
        result.data = encodeTokensUtf16(text, decodeTokens(raw));
        return result;
    }

    auto SemanticTokensRange(const std::string &text, const lsp::Range &range) -> lsp::SemanticTokens {
        auto tree   = parseCached(text);
        auto raw    = parser_->SemanticTokens(tree, text);
        auto tokens = decodeTokens(raw);

        auto           startLine    = static_cast<uint32_t>(range.start.line);
        auto           endLine      = static_cast<uint32_t>(range.end.line);
        const uint32_t startByteCol = toByteCol(text, startLine, static_cast<uint32_t>(range.start.character));
        const uint32_t endByteCol   = toByteCol(text, endLine, static_cast<uint32_t>(range.end.character));

        std::vector<RawTok> filtered;
        for (const auto &tok : tokens) {
            if (tok.line < startLine || tok.line > endLine)
                continue;
            if (tok.line == startLine && tok.col + tok.len <= startByteCol)
                continue;
            if (tok.line == endLine && tok.col >= endByteCol)
                continue;
            filtered.push_back(tok);
        }

        lsp::SemanticTokens result;
        result.data = encodeTokensUtf16(text, filtered);
        return result;
    }

protected:
    struct RawTok {
        uint32_t line, col, len, type, mod;  // col / len 均为字节偏移单位
    };

    std::vector<RawTok> decodeTokens(const std::vector<uint32_t> &data) const {
        std::vector<RawTok> tokens;
        uint32_t            prevLine = 0, prevChar = 0;
        for (std::size_t i = 0; i + 4 < data.size(); i += 5) {
            if ((cancellation_ && cancellation_->IsCanceled()))
                break;
            uint32_t dl = data[i], dc = data[i + 1], len = data[i + 2];
            uint32_t tp = data[i + 3], md = data[i + 4];
            uint32_t ln = prevLine + dl;
            uint32_t cl = (dl == 0) ? prevChar + dc : dc;
            tokens.push_back({ln, cl, len, tp, md});
            prevLine = ln;
            prevChar = cl;
        }
        return tokens;
    }

    std::vector<uint32_t> encodeTokensUtf16(const std::string &text, const std::vector<RawTok> &tokens) const {
        std::vector<uint32_t> encoded;
        encoded.reserve(tokens.size() * 5);
        uint32_t prevLine = 0, prevChar = 0;
        for (const auto &tok : tokens) {
            if ((cancellation_ && cancellation_->IsCanceled()))
                break;
            auto     line   = domain::value_object::LineTextAt(text, tok.line);
            uint32_t u16Col = domain::value_object::ByteToPosition(line, tok.col, positionEncoding_->Current());
            uint32_t u16EndCol
                = domain::value_object::ByteToPosition(line, tok.col + tok.len, positionEncoding_->Current());
            uint32_t u16Len = u16EndCol - u16Col;
            uint32_t dl     = tok.line - prevLine;
            uint32_t dc     = (dl == 0) ? u16Col - prevChar : u16Col;
            encoded.insert(encoded.end(), {dl, dc, u16Len, tok.type, tok.mod});
            prevLine = tok.line;
            prevChar = u16Col;
        }
        return encoded;
    }
};

}  // namespace domain::service
