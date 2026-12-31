#pragma once

// 文档颜色与颜色呈现

#include "domain/service/language_support.hpp"

namespace domain::service {

class ColorFeatures : public virtual LanguageSupport {
protected:
    ColorFeatures() = default;

public:
    auto DocumentColors(const std::string &text) -> std::vector<lsp::ColorInformation> {
        auto                               tree    = parseCached(text);
        auto                               entries = parser_->GetColorAttributes(tree, text);
        std::vector<lsp::ColorInformation> result;
        for (const auto &e : entries) {
            auto parsed = catalog::TryParseColor(e.value);
            if (!parsed)
                continue;
            lsp::ColorInformation ci;
            ci.range = toLspRange(text, e.startLine, e.startChar, e.endLine, e.endChar);
            ci.color = *parsed;
            result.push_back(std::move(ci));
        }
        return result;
    }

    auto ColorPresentations(const std::string &text, const lsp::Color &color, const lsp::Range &range)
        -> std::vector<lsp::ColorPresentation> {
        // 通过范围起始位置判断该属性值原来是否带引号：range 覆盖整个属性值节点，
        // 若原值带引号，range 对应的源码文本首字符即为 '"'。仅取所需的单行文本
        // （而非像 splitLines 那样切分整篇文档），避免大文件下不必要的开销。
        uint32_t line     = static_cast<uint32_t>(range.start.line);
        auto     lineText = domain::value_object::LineTextAt(text, line);
        uint32_t byteCol  = domain::value_object::PositionToByte(lineText,
                                                                static_cast<uint32_t>(range.start.character),
                                                                positionEncoding_->Current());
        bool     quoted   = byteCol < lineText.size() && lineText[byteCol] == '"';
        return catalog::ColorPresentations(color, quoted);
    }
};

}  // namespace domain::service
