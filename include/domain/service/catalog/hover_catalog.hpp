#pragma once

// DOT 关键字 / 属性 Hover 文档

#include <string>
#include <unordered_map>

namespace domain::service::catalog {

// ── DOT 关键字 / 属性文档（用于 Hover）────────────────────────────────────────
inline const std::unordered_map<std::string, std::string> &HoverDocs() {
    static const std::unordered_map<std::string, std::string> docs = {
        {"graph", "**graph** — Undirected graph\n\n```dot\ngraph G { A -- B }\n```"},
        {"digraph", "**digraph** — Directed graph\n\n```dot\ndigraph G { A -> B }\n```"},
        {"strict", "**strict** — Prohibits multi-edges and self-loops."},
        {"subgraph", "**subgraph** — Subgraph / cluster (prefix `cluster_` for visible border)."},
        {"node", "**node** — Set default attributes for all subsequent nodes."},
        {"edge", "**edge** — Set default attributes for all subsequent edges."},
        {"label", "**label** `string | HTML`\n\nDisplay text."},
        {"color", "**color** `colorname | #RRGGBB`\n\nBorder / line color."},
        {"fillcolor", "**fillcolor** `colorname`\n\nFill color (requires `style=filled`)."},
        {"bgcolor", "**bgcolor** `colorname`\n\nBackground color."},
        {"shape", "**shape** `shapename`\n\nNode shape: `box` `circle` `ellipse` `diamond` …"},
        {"style",
         "**style**\n\nNode: `filled` `dashed` `dotted` `bold` `rounded`.\nEdge: `solid` `dashed` `dotted` `bold` "
         "`invis`."},
        {"fontname", "**fontname** `font-family`\n\nFont for labels."},
        {"fontsize", "**fontsize** `number`\n\nFont size in points (default: 14)."},
        {"fontcolor", "**fontcolor** `colorname`\n\nLabel font color."},
        {"width", "**width** `number`\n\nMinimum node width in inches."},
        {"height", "**height** `number`\n\nMinimum node height in inches."},
        {"penwidth", "**penwidth** `number`\n\nLine width (default: 1.0)."},
        {"arrowhead", "**arrowhead** `name`\n\nArrow at edge destination."},
        {"arrowtail", "**arrowtail** `name`\n\nArrow at edge source."},
        {"dir", "**dir** `forward | back | both | none`\n\nEdge direction."},
        {"rankdir", "**rankdir** `TB | BT | LR | RL`\n\nLayout direction (default: `TB`)."},
        {"rank", "**rank** `same | min | max | source | sink`\n\nRank constraint."},
        {"splines", "**splines** `none | line | polyline | curved | ortho | spline`\n\nEdge routing."},
        {"concentrate", "**concentrate** `true | false`\n\nMerge parallel edges."},
        {"compound", "**compound** `true | false`\n\nAllow edges between clusters."},
        {"nodesep", "**nodesep** `number`\n\nSpace between nodes on same rank (inches)."},
        {"ranksep", "**ranksep** `number`\n\nSeparation between ranks (inches)."},
        {"margin", "**margin** `number | \"x,y\"`\n\nGraph margin in inches."},
        {"URL", "**URL** `url`\n\nURL for image maps / SVG output."},
        {"tooltip", "**tooltip** `string`\n\nTooltip on hover."},
        {"weight", "**weight** `number`\n\nEdge routing weight (default: 1)."},
        {"constraint", "**constraint** `true | false`\n\nIf false, edge does not affect ranking."},
        {"lhead", "**lhead** `cluster`\n\nLogical head cluster (requires `compound=true`)."},
        {"ltail", "**ltail** `cluster`\n\nLogical tail cluster (requires `compound=true`)."},
        {"image", "**image** `path`\n\nEmbed an image inside a node."},
        {"fixedsize", "**fixedsize** `true | false`\n\nFix node size to `width`×`height`."},
        {"ordering", "**ordering** `out | in`\n\nConstrain edge order."},
        {"peripheries", "**peripheries** `integer`\n\nNumber of border polygons (default: 1)."},
        {"labeljust", "**labeljust** `l | c | r`\n\nLabel justification."},
        {"labelloc", "**labelloc** `t | b | c`\n\nLabel location."},
        {"minlen", "**minlen** `integer`\n\nMinimum edge length in ranks (default: 1)."},
        {"headlabel", "**headlabel** `string`\n\nExtra label at the edge head."},
        {"taillabel", "**taillabel** `string`\n\nExtra label at the edge tail."},
        {"headport", "**headport** `portname | compass`\n\nEntry point at head node."},
        {"tailport", "**tailport** `portname | compass`\n\nExit point at tail node."},
        {"pos", "**pos** `x,y | x,y!`\n\nNode position."},
    };
    return docs;
}


}  // namespace domain::service::catalog
