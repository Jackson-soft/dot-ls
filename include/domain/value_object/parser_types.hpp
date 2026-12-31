#pragma once

// 解析器产出的领域值对象（与具体解析器实现无关）

#include <cstdint>
#include <string>
#include <vector>

namespace domain::value_object {

// 语义 token 类型（索引必须与 ServerCapabilities.semanticTokensProvider.legend 顺序一致）
enum class TokenType : uint32_t {
    Keyword   = 0,  // strict graph digraph subgraph node edge
    Variable  = 1,  // 节点 / 图标识符
    Namespace = 2,  // 子图 id
    Type      = 3,  // 属性名称
    String    = 4,
    Number    = 5,
    Operator  = 6,  // -> --
};

// 语义 token 图例名称（顺序必须与 TokenType 一致）
inline auto TokenTypeNames() -> std::vector<std::string> {
    return {"keyword", "variable", "namespace", "type", "string", "number", "operator"};
}

// 文档中的一个标识符出现位置
struct IdentifierOccurrence {
    std::string name;
    uint32_t    startLine;
    uint32_t    startChar;
    uint32_t    length;
};

// 补全上下文
enum class CompletionKind { TopLevel, AttributeName, AttributeValue, NodeReference };

struct CompletionInfo {
    CompletionKind kind{CompletionKind::TopLevel};
    std::string    attrName;  // 当 kind == AttributeValue 时有效
};

// 文档符号条目（供 Language 服务转为 lsp::DocumentSymbol）
struct SymbolEntry {
    std::string              name;
    int                      kind;                                      // lsp::SymbolKind integer
    uint32_t                 startLine, startChar, endLine, endChar;    // 完整范围
    uint32_t                 selLine, selChar, selEndLine, selEndChar;  // 名称高亮范围
    std::vector<SymbolEntry> children;
};

// 折叠范围条目
struct FoldingEntry {
    uint32_t startLine, endLine;
    bool     isComment{false};
};

// 选区祖先链的一环
struct AncestorRange {
    uint32_t startLine, startChar, endLine, endChar;
};

// 可点击链接（image / URL 属性值）
struct LinkEntry {
    uint32_t    startLine, startChar, endLine, endChar;
    std::string value;     // 原始值（去引号）
    std::string attrName;  // "image" 或 "URL"
    uint32_t    attrStartLine{0}, attrStartChar{0}, attrEndLine{0}, attrEndChar{0};
};

// 颜色属性值（用于 documentColor / colorPresentation）
struct ColorEntry {
    uint32_t    startLine, startChar, endLine, endChar;  // 覆盖整个属性值节点（含引号，若有）
    std::string value;                                   // 去引号、去首尾空白后的原始取值
    std::string attrName;
    bool        quoted{false};
};

// 边端点（用于 call hierarchy）
struct EdgeEntry {
    std::string fromName;
    std::string toName;
    uint32_t    fromLine{0}, fromChar{0}, fromEndLine{0}, fromEndChar{0};
    uint32_t    toLine{0}, toChar{0}, toEndLine{0}, toEndChar{0};
};

// 图统计（用于 inlay hint / code lens）
struct GraphStats {
    uint32_t    nodeCount{0};
    uint32_t    edgeCount{0};
    uint32_t    headerLine{0};
    uint32_t    headerChar{0};
    std::string graphType;  // "graph" 或 "digraph"
    std::string graphId;
};

}  // namespace domain::value_object
