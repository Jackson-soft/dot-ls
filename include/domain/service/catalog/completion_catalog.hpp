#pragma once

// DOT 属性名 / 属性值 / 节点名 / 顶层补全数据

#include "domain/port/parser.hpp"
#include "protocol/lsp/language.hpp"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace domain::service::catalog {

// DOT 语言关键字（用于顶层补全）
inline const std::vector<std::string> &Keywords() {
    static const std::vector<std::string> kKeywords{"node", "edge", "graph", "digraph", "subgraph", "strict"};
    return kKeywords;
}

// ── 属性名补全列表 ────────────────────────────────────────────────────────────
inline lsp::CompletionList AttributeNameCompletions() {
    static const std::vector<std::pair<std::string, std::string>> kAttrs = {
        {"label", "Display label"},
        {"color", "Border / line color"},
        {"fillcolor", "Fill color (requires style=filled)"},
        {"bgcolor", "Background color"},
        {"shape", "Node shape"},
        {"style", "Drawing style"},
        {"fontname", "Font family"},
        {"fontsize", "Font size in points"},
        {"fontcolor", "Font color"},
        {"width", "Node width (inches)"},
        {"height", "Node height (inches)"},
        {"penwidth", "Line width"},
        {"arrowhead", "Arrow head style"},
        {"arrowtail", "Arrow tail style"},
        {"dir", "Edge direction"},
        {"rankdir", "Layout direction (TB, BT, LR, RL)"},
        {"rank", "Node rank"},
        {"splines", "Edge routing style"},
        {"concentrate", "Merge parallel edges"},
        {"compound", "Allow edges between clusters"},
        {"nodesep", "Node separation (inches)"},
        {"ranksep", "Rank separation (inches)"},
        {"margin", "Graph margin (inches)"},
        {"URL", "URL for image maps / SVG"},
        {"tooltip", "Tooltip text"},
        {"weight", "Edge routing weight"},
        {"constraint", "If false, edge doesn't affect ranking"},
        {"lhead", "Logical head cluster"},
        {"ltail", "Logical tail cluster"},
        {"image", "Embedded image path"},
        {"fixedsize", "Fix node size to width×height"},
        {"ordering", "Edge ordering (out, in)"},
        {"peripheries", "Number of border polygons"},
        {"labeljust", "Label justification"},
        {"labelloc", "Label location"},
        {"minlen", "Minimum edge length in ranks"},
        {"headlabel", "Label at edge head"},
        {"taillabel", "Label at edge tail"},
        {"headport", "Entry point at head"},
        {"tailport", "Exit point at tail"},
        {"pos", "Node position (x,y)"},
    };
    lsp::CompletionList result;
    result.isIncomplete = false;
    for (const auto &[name, desc] : kAttrs) {
        lsp::CompletionItem item;
        item.label            = name;
        item.kind             = lsp::CompletionItemKind::Property;
        item.detail           = desc;
        item.insertText       = name;
        item.insertTextFormat = lsp::InsertTextFormat::PlainText;
        result.items.push_back(std::move(item));
    }
    return result;
}

// ── 属性值补全列表 ────────────────────────────────────────────────────────────
inline lsp::CompletionList AttributeValueCompletions(const std::string &attrName) {
    static const std::unordered_map<std::string, std::vector<std::string>> kValues = {
        {"shape",
         {"box",
          "circle",
          "ellipse",
          "diamond",
          "triangle",
          "plaintext",
          "point",
          "record",
          "Mrecord",
          "doublecircle",
          "doubleoctagon",
          "house",
          "pentagon",
          "hexagon",
          "octagon",
          "parallelogram",
          "trapezium",
          "egg",
          "none"}},
        {"style", {"filled", "dashed", "dotted", "bold", "rounded", "solid", "invis", "diagonals"}},
        {"dir", {"forward", "back", "both", "none"}},
        {"rankdir", {"TB", "BT", "LR", "RL"}},
        {"rank", {"same", "min", "max", "source", "sink"}},
        {"arrowhead", {"normal", "vee", "dot", "odot", "none", "box", "diamond", "open", "tee", "inv"}},
        {"arrowtail", {"normal", "vee", "dot", "odot", "none", "box", "diamond", "open", "tee", "inv"}},
        {"splines", {"none", "line", "polyline", "curved", "ortho", "spline"}},
        {"concentrate", {"true", "false"}},
        {"compound", {"true", "false"}},
        {"fixedsize", {"true", "false"}},
        {"constraint", {"true", "false"}},
        {"ordering", {"out", "in"}},
        {"labeljust", {"l", "c", "r"}},
        {"labelloc", {"t", "b", "c"}},
        {"color", {"black",      "white",       "red",       "green",    "blue",      "yellow",  "orange",
                   "purple",     "pink",        "brown",     "gray",     "cyan",      "magenta", "lightblue",
                   "lightgreen", "lightyellow", "lightgray", "darkblue", "darkgreen", "darkred", "navy",
                   "olive",      "teal",        "silver",    "gold",     "coral",     "salmon",  "violet"}},
        {"fillcolor", {"black",      "white",       "red",       "green",    "blue",      "yellow",  "orange",
                       "purple",     "pink",        "brown",     "gray",     "cyan",      "magenta", "lightblue",
                       "lightgreen", "lightyellow", "lightgray", "darkblue", "darkgreen", "darkred", "navy",
                       "olive",      "teal",        "silver",    "gold",     "coral",     "salmon",  "violet"}},
        {"fontcolor", {"black", "white", "red", "green", "blue", "yellow", "gray", "darkblue"}},
        {"bgcolor", {"white", "lightgray", "lightyellow", "lightblue", "transparent"}},
        {"fontname",
         {"Helvetica", "Arial", "Times-Roman", "Courier", "Courier-Bold", "Impact", "Georgia", "\"Helvetica-Bold\""}},
    };
    lsp::CompletionList result;
    auto                it = kValues.find(attrName);
    if (it != kValues.end()) {
        for (const auto &val : it->second) {
            lsp::CompletionItem item;
            item.label            = val;
            item.kind             = lsp::CompletionItemKind::Value;
            item.insertText       = val;
            item.insertTextFormat = lsp::InsertTextFormat::PlainText;
            result.items.push_back(std::move(item));
        }
    }
    return result;
}

// ── 节点名补全（用于边引用上下文）────────────────────────────────────────────
inline lsp::CompletionList
NodeNameCompletions(const domain::port::Parser &parser, const domain::port::Parser::Tree &tree, std::string_view text) {
    lsp::CompletionList result;
    for (const auto &name : parser.GetUniqueNodeNames(tree, text)) {
        lsp::CompletionItem item;
        item.label            = name;
        item.kind             = lsp::CompletionItemKind::Variable;
        item.detail           = "node";
        item.insertText       = name;
        item.insertTextFormat = lsp::InsertTextFormat::PlainText;
        result.items.push_back(std::move(item));
    }
    return result;
}

// ── 顶层补全（关键字 + Snippet 模板 + 已有节点名）──────────────────────────────
inline lsp::CompletionList
TopLevelCompletions(const domain::port::Parser &parser, const domain::port::Parser::Tree &tree, std::string_view text) {
    lsp::CompletionList result;
    result.isIncomplete = false;

    // ── Snippet 模板 ──────────────────────────────────────────────────────────
    static const std::vector<std::pair<std::string, std::string>> kSnippets = {
        {"digraph", "digraph ${1:G} {\n\t$0\n}"},
        {"graph", "graph ${1:G} {\n\t$0\n}"},
        {"subgraph", "subgraph cluster_${1:name} {\n\tlabel=\"${2:cluster}\"\n\t$0\n}"},
        {"node []", "node [shape=${1:box}, style=${2:filled}, fillcolor=\"${3:lightblue}\"]\n$0"},
        {"edge []", "edge [color=${1:black}, style=${2:solid}]\n$0"},
        {"->", "${1:A} -> ${2:B} [label=\"${3}\"]"},
        {"--", "${1:A} -- ${2:B}"},
        {"node stmt", "${1:name} [shape=${2:box}, label=\"${3:$1}\"]"},
    };
    for (const auto &[label, snippet] : kSnippets) {
        lsp::CompletionItem item;
        item.label            = label;
        item.kind             = lsp::CompletionItemKind::Snippet;
        item.detail           = "DOT snippet";
        item.insertText       = snippet;
        item.insertTextFormat = lsp::InsertTextFormat::Snippet;
        result.items.push_back(std::move(item));
    }

    // ── 关键字 ────────────────────────────────────────────────────────────────
    for (const auto &kw : Keywords()) {
        lsp::CompletionItem item;
        item.label            = std::string(kw);
        item.kind             = lsp::CompletionItemKind::Keyword;
        item.detail           = "DOT keyword";
        item.insertText       = std::string(kw);
        item.insertTextFormat = lsp::InsertTextFormat::PlainText;
        result.items.push_back(std::move(item));
    }
    for (const auto &name : parser.GetUniqueNodeNames(tree, text)) {
        lsp::CompletionItem item;
        item.label            = name;
        item.kind             = lsp::CompletionItemKind::Variable;
        item.detail           = "node";
        item.insertText       = name;
        item.insertTextFormat = lsp::InsertTextFormat::PlainText;
        result.items.push_back(std::move(item));
    }
    return result;
}

}  // namespace domain::service::catalog
