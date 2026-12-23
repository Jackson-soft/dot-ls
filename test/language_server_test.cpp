#include "application/app.hpp"
#include "domain/service/dot_attribute_catalog.hpp"
#include "domain/service/lifecycle.hpp"
#include "infra/common/cancel.hpp"
#include "infra/common/text_encoding.hpp"
#include "infra/formatter/dot_formatter.hpp"
#include "infra/parser/tree_sitter_adapter.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <string>

// ── DotFormatter 单元测试 ─────────────────────────────────────────────────────

TEST_CASE("formatter: basic digraph", "[formatter]") {
    const std::string                   src = "DIGRAPH G{A->B}";
    infra::formatter::FormattingOptions opts{.tabSize = 4, .insertSpaces = true};
    auto                                result = infra::formatter::DotFormatter::Format(src, opts);
    REQUIRE_FALSE(result.empty());
    REQUIRE(result.find("digraph") != std::string::npos);
    REQUIRE(result.find("A -> B") != std::string::npos);
    REQUIRE(result.find('\n') != std::string::npos);
}

TEST_CASE("formatter: attr_list normalized", "[formatter]") {
    const std::string                   src = "graph G { node [shape=box;color=red] }";
    infra::formatter::FormattingOptions opts;
    auto                                result = infra::formatter::DotFormatter::Format(src, opts);
    REQUIRE_FALSE(result.empty());
    REQUIRE(result.find("[shape=box, color=red]") != std::string::npos);
}

TEST_CASE("formatter: strict keyword preserved", "[formatter]") {
    const std::string                   src = "strict digraph G { A -> B }";
    infra::formatter::FormattingOptions opts;
    auto                                result = infra::formatter::DotFormatter::Format(src, opts);
    REQUIRE_FALSE(result.empty());
    REQUIRE(result.find("strict") != std::string::npos);
    REQUIRE(result.find("digraph") != std::string::npos);
}

TEST_CASE("formatter: subgraph indented", "[formatter]") {
    const std::string                   src = "digraph G{subgraph cluster_0{A B}}";
    infra::formatter::FormattingOptions opts{.tabSize = 4, .insertSpaces = true};
    auto                                result = infra::formatter::DotFormatter::Format(src, opts);
    REQUIRE_FALSE(result.empty());
    REQUIRE(result.find("subgraph cluster_0") != std::string::npos);
    REQUIRE(result.find("        A") != std::string::npos);
}

TEST_CASE("formatter: comment preserved", "[formatter]") {
    const std::string                   src = "digraph G {\n// hello\nA -> B\n}";
    infra::formatter::FormattingOptions opts;
    auto                                result = infra::formatter::DotFormatter::Format(src, opts);
    REQUIRE_FALSE(result.empty());
    REQUIRE(result.find("// hello") != std::string::npos);
}

TEST_CASE("formatter: broken source returns empty", "[formatter]") {
    const std::string                   src = "digraph G { A ->  ";
    infra::formatter::FormattingOptions opts;
    REQUIRE(infra::formatter::DotFormatter::Format(src, opts).empty());
}

TEST_CASE("formatter: tab indentation option", "[formatter]") {
    const std::string                   src = "digraph G { A -> B }";
    infra::formatter::FormattingOptions opts{.tabSize = 4, .insertSpaces = false};
    auto                                result = infra::formatter::DotFormatter::Format(src, opts);
    REQUIRE_FALSE(result.empty());
    REQUIRE(result.find('\t') != std::string::npos);
}

TEST_CASE("formatter: final newline added", "[formatter]") {
    const std::string                   src = "graph G{}";
    infra::formatter::FormattingOptions opts;
    auto                                result = infra::formatter::DotFormatter::Format(src, opts);
    REQUIRE_FALSE(result.empty());
    REQUIRE(result.back() == '\n');
}

TEST_CASE("lifecycle: advertise typeDefinition capability", "[lsp][capability]") {
    domain::service::Lifecycle lifecycle;
    lsp::InitializeParams      params;
    auto                       result = lifecycle.Initialize(params);
    REQUIRE(result.capabilities.typeDefinitionProvider);
}

TEST_CASE("lifecycle: advertise implementation capability", "[lsp][capability]") {
    domain::service::Lifecycle lifecycle;
    lsp::InitializeParams      params;
    auto                       result = lifecycle.Initialize(params);
    REQUIRE(result.capabilities.implementationProvider);
}

TEST_CASE("lifecycle: advertise prepareRename capability", "[lsp][capability]") {
    domain::service::Lifecycle lifecycle;
    lsp::InitializeParams      params;
    auto                       result   = lifecycle.Initialize(params);
    auto                       capsJson = result.capabilities.Encode();
    REQUIRE(capsJson.contains("renameProvider"));
    REQUIRE(capsJson["renameProvider"].is_object());
    REQUIRE(capsJson["renameProvider"]["prepareProvider"].template get<bool>());
}

TEST_CASE("lifecycle: advertise resolve providers consistently", "[lsp][capability]") {
    domain::service::Lifecycle lifecycle;
    lsp::InitializeParams      params;
    auto                       result   = lifecycle.Initialize(params);
    auto                       capsJson = result.capabilities.Encode();
    REQUIRE(result.capabilities.completionProvider.resolveProvider);
    REQUIRE(capsJson["codeLensProvider"]["resolveProvider"].template get<bool>());
    REQUIRE(capsJson["documentLinkProvider"]["resolveProvider"].template get<bool>());
}

// ── TreeSitter 新功能测试 ──────────────────────────────────────────────────────

static const std::string kSrc = "digraph G {\n"
                                "    node [shape=box]\n"
                                "    A -> B -> C\n"
                                "    A [label=\"start\"]\n"
                                "    subgraph cluster_0 {\n"
                                "        D\n"
                                "        E -> F\n"
                                "    }\n"
                                "}";

TEST_CASE("document symbol: top-level is Module", "[symbol]") {
    infra::parser::TreeSitter ts;
    auto                      tree = ts.Parse(kSrc);
    auto                      syms = ts.GetDocumentSymbols(tree.get(), kSrc);
    REQUIRE(syms.size() == 1);
    REQUIRE(syms[0].kind == 2);  // Module
    REQUIRE(syms[0].name.find("digraph") != std::string::npos);
}

TEST_CASE("document symbol: node_stmt as Variable child", "[symbol]") {
    infra::parser::TreeSitter ts;
    auto                      tree     = ts.Parse(kSrc);
    auto                      syms     = ts.GetDocumentSymbols(tree.get(), kSrc);
    const auto               &children = syms[0].children;
    REQUIRE_FALSE(children.empty());
    bool foundA = false;
    for (const auto &c : children) {
        if (c.name == "A" && c.kind == 13)
            foundA = true;
    }
    REQUIRE(foundA);
}

TEST_CASE("document symbol: subgraph as Namespace child", "[symbol]") {
    infra::parser::TreeSitter ts;
    auto                      tree         = ts.Parse(kSrc);
    auto                      syms         = ts.GetDocumentSymbols(tree.get(), kSrc);
    bool                      foundCluster = false;
    for (const auto &c : syms[0].children) {
        if (c.kind == 3 && c.name.find("cluster") != std::string::npos) {
            foundCluster = true;
            bool foundD  = false;
            for (const auto &gc : c.children) {
                if (gc.name == "D")
                    foundD = true;
            }
            REQUIRE(foundD);
        }
    }
    REQUIRE(foundCluster);
}

TEST_CASE("folding range: block gives region", "[folding]") {
    infra::parser::TreeSitter ts;
    auto                      tree   = ts.Parse(kSrc);
    auto                      ranges = ts.GetFoldingRanges(tree.get(), kSrc);
    REQUIRE(ranges.size() >= 2);
    for (const auto &r : ranges) {
        REQUIRE(r.endLine > r.startLine);
    }
}

TEST_CASE("folding range: multi-line comment folding", "[folding]") {
    const std::string         src = "digraph G {\n"
                                    "    /* multi\n"
                                    "       line\n"
                                    "       comment */\n"
                                    "    A -> B\n"
                                    "}";
    infra::parser::TreeSitter ts;
    auto                      tree       = ts.Parse(src);
    auto                      ranges     = ts.GetFoldingRanges(tree.get(), src);
    bool                      hasComment = false;
    for (const auto &r : ranges) {
        if (r.isComment)
            hasComment = true;
    }
    REQUIRE(hasComment);
}

TEST_CASE("selection range: returns ancestor chain", "[selection]") {
    infra::parser::TreeSitter ts;
    auto                      tree = ts.Parse(kSrc);
    // 第 2 行第 4 列（'A' in "    A -> B -> C"）
    auto chain = ts.GetAncestorChain(tree.get(), 2, 4);
    REQUIRE(chain.size() >= 4);
    REQUIRE(chain[0].startChar == 4);
}

TEST_CASE("selection range: root reached at end of chain", "[selection]") {
    infra::parser::TreeSitter ts;
    auto                      tree  = ts.Parse(kSrc);
    auto                      chain = ts.GetAncestorChain(tree.get(), 0, 0);
    REQUIRE_FALSE(chain.empty());
    // 最后一个是 source_file 根节点，起始 (0,0)
    REQUIRE(chain.back().startLine == 0);
    REQUIRE(chain.back().startChar == 0);
}

// ── GetGraphStats 测试 ────────────────────────────────────────────────────────

TEST_CASE("graph stats: type and id detected", "[stats]") {
    infra::parser::TreeSitter ts;
    auto                      tree  = ts.Parse(kSrc);
    auto                      stats = ts.GetGraphStats(tree.get(), kSrc);
    REQUIRE(stats.graphType == "digraph");
    REQUIRE(stats.graphId == "G");
    REQUIRE(stats.headerLine == 0);
}

TEST_CASE("graph stats: node and edge counts", "[stats]") {
    infra::parser::TreeSitter ts;
    // 2 node_stmt: "node [shape=box]" 和 "A [label=...]"
    // 2 edge_stmt: "A -> B -> C" 和 "E -> F"
    auto tree  = ts.Parse(kSrc);
    auto stats = ts.GetGraphStats(tree.get(), kSrc);
    REQUIRE(stats.nodeCount >= 1);
    REQUIRE(stats.edgeCount >= 2);
}

TEST_CASE("graph stats: empty source gives no type", "[stats]") {
    infra::parser::TreeSitter ts;
    const std::string         src   = "";
    auto                      tree  = ts.Parse(src);
    auto                      stats = ts.GetGraphStats(tree.get(), src);
    REQUIRE(stats.graphType.empty());
}

// ── GetAttributeLinks 测试 ────────────────────────────────────────────────────

TEST_CASE("document link: image attribute extracted", "[link]") {
    const std::string         src = "digraph G { A [image=\"/path/to/img.png\"] }";
    infra::parser::TreeSitter ts;
    auto                      tree  = ts.Parse(src);
    auto                      links = ts.GetAttributeLinks(tree.get(), src);
    REQUIRE(links.size() == 1);
    REQUIRE(links[0].attrName == "image");
    REQUIRE(links[0].value == "/path/to/img.png");
}

TEST_CASE("document link: URL attribute extracted", "[link]") {
    const std::string         src = "digraph G { A [URL=\"https://example.com\"] }";
    infra::parser::TreeSitter ts;
    auto                      tree  = ts.Parse(src);
    auto                      links = ts.GetAttributeLinks(tree.get(), src);
    REQUIRE(links.size() == 1);
    REQUIRE(links[0].attrName == "URL");
    REQUIRE(links[0].value == "https://example.com");
}

TEST_CASE("document link: no links in plain graph", "[link]") {
    infra::parser::TreeSitter ts;
    auto                      tree  = ts.Parse(kSrc);
    auto                      links = ts.GetAttributeLinks(tree.get(), kSrc);
    REQUIRE(links.empty());
}

// ── 语义诊断测试 ──────────────────────────────────────────────────────────────

TEST_CASE("diagnostics: undirected edge in digraph is error", "[diag]") {
    const std::string         src = "digraph G { A -- B }";
    infra::parser::TreeSitter ts;
    auto                      tree  = ts.Parse(src);
    auto                      diags = ts.GetErrors(tree.get(), src);
    REQUIRE_FALSE(diags.empty());
    REQUIRE(diags[0].severity == lsp::DiagnosticSeverity::Error);
}

TEST_CASE("diagnostics: directed edge in undirected graph is error", "[diag]") {
    const std::string         src = "graph G { A -> B }";
    infra::parser::TreeSitter ts;
    auto                      tree  = ts.Parse(src);
    auto                      diags = ts.GetErrors(tree.get(), src);
    REQUIRE_FALSE(diags.empty());
}

TEST_CASE("diagnostics: valid digraph has no errors", "[diag]") {
    infra::parser::TreeSitter ts;
    auto                      tree  = ts.Parse(kSrc);
    auto                      diags = ts.GetErrors(tree.get(), kSrc);
    REQUIRE(diags.empty());
}

// ── Document Color 测试 ───────────────────────────────────────────────────────

TEST_CASE("lifecycle: advertise colorProvider capability", "[lsp][capability]") {
    domain::service::Lifecycle lifecycle;
    auto                       result = lifecycle.Initialize({});
    REQUIRE(result.capabilities.colorProvider);
}

TEST_CASE("document color: hex fillcolor attribute extracted", "[color]") {
    const std::string         src = "digraph G { A [fillcolor=\"#ff0000\"] }";
    infra::parser::TreeSitter ts;
    auto                      tree    = ts.Parse(src);
    auto                      entries = ts.GetColorAttributes(tree.get(), src);
    REQUIRE(entries.size() == 1);
    REQUIRE(entries[0].attrName == "fillcolor");
    REQUIRE(entries[0].value == "#ff0000");
    REQUIRE(entries[0].quoted);

    auto color = domain::service::catalog::TryParseColor(entries[0].value);
    REQUIRE(color.has_value());
    REQUIRE(color->red == 1.0);
    REQUIRE(color->green == 0.0);
    REQUIRE(color->blue == 0.0);
}

TEST_CASE("document color: named color attribute extracted", "[color]") {
    const std::string         src = "digraph G { A [color=lightblue] }";
    infra::parser::TreeSitter ts;
    auto                      tree    = ts.Parse(src);
    auto                      entries = ts.GetColorAttributes(tree.get(), src);
    REQUIRE(entries.size() == 1);
    REQUIRE_FALSE(entries[0].quoted);

    auto color = domain::service::catalog::TryParseColor(entries[0].value);
    REQUIRE(color.has_value());
    REQUIRE(color->red == Catch::Approx(173.0 / 255.0));
    REQUIRE(color->green == Catch::Approx(216.0 / 255.0));
    REQUIRE(color->blue == Catch::Approx(230.0 / 255.0));
}

TEST_CASE("document color: X11 green differs from CSS green", "[color]") {
    auto color = domain::service::catalog::TryParseColor("green");
    REQUIRE(color.has_value());
    // Graphviz 默认使用 X11 配色方案：green = (0,255,0)，而非 CSS 的 (0,128,0)
    REQUIRE(color->red == 0.0);
    REQUIRE(color->green == 1.0);
    REQUIRE(color->blue == 0.0);
}

TEST_CASE("document color: grayNN percentage parsed", "[color]") {
    auto color = domain::service::catalog::TryParseColor("gray50");
    REQUIRE(color.has_value());
    REQUIRE(color->red == Catch::Approx(0.5));
    REQUIRE(color->green == Catch::Approx(0.5));
    REQUIRE(color->blue == Catch::Approx(0.5));
}

TEST_CASE("document color: overlong grayNNN digit string does not throw", "[color]") {
    // 曾经直接调用 std::stoi(suffix)，对超长数字串会抛出 std::out_of_range；
    // 现在应安全地判定为无法解析的颜色（而非抛出异常）。
    REQUIRE_NOTHROW([] {
        auto color = domain::service::catalog::TryParseColor("gray99999999999999999999");
        REQUIRE_FALSE(color.has_value());
    }());
}

TEST_CASE("document color: named lookup is deterministic for duplicate RGB", "[color]") {
    // green 和 lime 在 X11 方案下 RGB 相同 (0,255,0)；反查应稳定返回字典序最小者。
    lsp::Color color;
    color.red   = 0.0;
    color.green = 1.0;
    color.blue  = 0.0;
    color.alpha = 1.0;
    auto p1     = domain::service::catalog::ColorPresentations(color, false);
    auto p2     = domain::service::catalog::ColorPresentations(color, false);
    REQUIRE(p1.size() == p2.size());
    REQUIRE(p1.back().label == p2.back().label);
    REQUIRE(p1.back().label == "green");
}

TEST_CASE("document color: HSV triple parsed", "[color]") {
    auto color = domain::service::catalog::TryParseColor("0.0 1.0 1.0");
    REQUIRE(color.has_value());
    REQUIRE(color->red == Catch::Approx(1.0));
    REQUIRE(color->green == Catch::Approx(0.0).margin(1e-6));
    REQUIRE(color->blue == Catch::Approx(0.0).margin(1e-6));
}

TEST_CASE("document color: multi-color list is skipped", "[color]") {
    auto color = domain::service::catalog::TryParseColor("red:blue");
    REQUIRE_FALSE(color.has_value());
}

TEST_CASE("document color: presentation formats hex and preserves quoting", "[color]") {
    lsp::Color color;
    color.red   = 1.0;
    color.green = 0.0;
    color.blue  = 0.0;
    color.alpha = 1.0;
    auto quoted = domain::service::catalog::ColorPresentations(color, true);
    REQUIRE_FALSE(quoted.empty());
    REQUIRE(quoted[0].label == "\"#ff0000\"");

    auto unquoted = domain::service::catalog::ColorPresentations(color, false);
    REQUIRE_FALSE(unquoted.empty());
    REQUIRE(unquoted[0].label == "#ff0000");
}

TEST_CASE("document color: no colors in plain graph", "[color]") {
    infra::parser::TreeSitter ts;
    auto                      tree    = ts.Parse(kSrc);
    auto                      entries = ts.GetColorAttributes(tree.get(), kSrc);
    REQUIRE(entries.empty());
}

// ── LSP 3.18 能力与功能测试 ──────────────────────────────────────────────

TEST_CASE("lifecycle: advertise 3.18 inlineCompletion capability", "[lsp][capability][3.18]") {
    domain::service::Lifecycle lifecycle;
    lsp::InitializeParams      params;
    auto                       result   = lifecycle.Initialize(params);
    auto                       capsJson = result.capabilities.Encode();
    REQUIRE(result.capabilities.inlineCompletionProvider);
    REQUIRE(capsJson.contains("inlineCompletionProvider"));
    REQUIRE(capsJson["inlineCompletionProvider"].template get<bool>());
}

TEST_CASE("lifecycle: advertise 3.18 rangesFormatting capability", "[lsp][capability][3.18]") {
    domain::service::Lifecycle lifecycle;
    lsp::InitializeParams      params;
    auto                       result   = lifecycle.Initialize(params);
    auto                       capsJson = result.capabilities.Encode();
    REQUIRE(result.capabilities.documentRangeFormattingRangesSupport);
    REQUIRE(capsJson["documentRangeFormattingProvider"].is_object());
    REQUIRE(capsJson["documentRangeFormattingProvider"]["rangesSupport"].template get<bool>());
}

TEST_CASE("lifecycle: advertise 3.18 workspace textDocumentContent capability", "[lsp][capability][3.18]") {
    domain::service::Lifecycle lifecycle;
    lsp::InitializeParams      params;
    auto                       result   = lifecycle.Initialize(params);
    auto                       capsJson = result.capabilities.Encode();
    REQUIRE(capsJson.contains("workspace"));
    REQUIRE(capsJson["workspace"].contains("textDocumentContent"));
    const auto schemes = capsJson["workspace"]["textDocumentContent"]["schemes"];
    REQUIRE(schemes.is_array());
    REQUIRE(schemes.size() >= 1);
}

TEST_CASE("inline completion: extends typed prefix with attribute value", "[completion][inline][3.18]") {
    domain::service::Language   language;
    const std::string           src = "digraph G {\n    A [shape=ci\n}\n";
    lsp::InlineCompletionParams params;
    params.textDocument.uri   = "file:///tmp/test.dot";
    params.position.line      = 1;
    params.position.character = 15;
    auto items                = language.InlineCompletion(params, src);
    REQUIRE_FALSE(items.empty());
    bool found = false;
    for (const auto &item : items) {
        if (item.insertText == "circle")
            found = true;
        REQUIRE(item.range.has_value());
    }
    REQUIRE(found);
}

TEST_CASE("ranges formatting: returns edits for multiple disjoint ranges", "[formatting][ranges][3.18]") {
    domain::service::Language language;
    const std::string         src = "digraph G {\nA->B\nC->D\n}\n";
    std::vector<lsp::Range>   ranges;
    lsp::Range                r1;
    r1.start = {1, 0};
    r1.end   = {1, 0};
    lsp::Range r2;
    r2.start = {2, 0};
    r2.end   = {2, 0};
    ranges.push_back(r1);
    ranges.push_back(r2);
    infra::formatter::FormattingOptions opts{.tabSize = 4, .insertSpaces = true};
    auto                                edits = language.RangesFormatting(src, ranges, opts);
    REQUIRE(edits.size() == 2);
    REQUIRE(edits[0].newText.find("A -> B") != std::string::npos);
    REQUIRE(edits[1].newText.find("C -> D") != std::string::npos);
}

TEST_CASE("textDocumentContent: returns open document content", "[lsp][content][3.18]") {
    application::App app;
    app.DidOpen(nlohmann::json{
        {"textDocument",
         {{"uri", "file:///tmp/a.dot"}, {"languageId", "dot"}, {"version", 1}, {"text", "digraph G {}"}}}});
    auto result = app.TextDocumentContent(nlohmann::json{{"uri", "file:///tmp/a.dot"}});
    REQUIRE_FALSE(result.is_null());
    REQUIRE(result["text"].template get<std::string>() == "digraph G {}");
}

// ── LSP 3.16/3.17 能力与功能测试 ──────────────────────────────────────────────

TEST_CASE("lifecycle: advertise hierarchy / inlineValue / moniker capabilities", "[lsp][capability][3.16]") {
    domain::service::Lifecycle lifecycle;
    lsp::InitializeParams      params;
    auto                       result   = lifecycle.Initialize(params);
    auto                       capsJson = result.capabilities.Encode();
    REQUIRE(result.capabilities.callHierarchyProvider);
    REQUIRE(result.capabilities.typeHierarchyProvider);
    REQUIRE(result.capabilities.inlineValueProvider);
    REQUIRE(result.capabilities.monikerProvider);
    REQUIRE(capsJson["callHierarchyProvider"].template get<bool>());
    REQUIRE(capsJson["typeHierarchyProvider"].template get<bool>());
    REQUIRE(capsJson["inlineValueProvider"].template get<bool>());
    REQUIRE(capsJson["monikerProvider"].template get<bool>());
}

TEST_CASE("lifecycle: advertise pull diagnostics and workspace file operations", "[lsp][capability][3.17]") {
    domain::service::Lifecycle lifecycle;
    lsp::InitializeParams      params;
    auto                       result   = lifecycle.Initialize(params);
    auto                       capsJson = result.capabilities.Encode();
    REQUIRE(capsJson.contains("diagnosticProvider"));
    REQUIRE(capsJson["diagnosticProvider"]["workspaceDiagnostics"].template get<bool>());
    REQUIRE(capsJson.contains("workspace"));
    REQUIRE(capsJson["workspace"].contains("workspaceFolders"));
    REQUIRE(capsJson["workspace"]["workspaceFolders"]["supported"].template get<bool>());
    REQUIRE(capsJson["workspace"].contains("fileOperations"));
    REQUIRE(capsJson["workspace"]["fileOperations"]["willRename"].contains("filters"));
}

TEST_CASE("lifecycle: advertise willSave and semantic tokens delta", "[lsp][capability][3.16]") {
    domain::service::Lifecycle lifecycle;
    lsp::InitializeParams      params;
    auto                       result   = lifecycle.Initialize(params);
    auto                       capsJson = result.capabilities.Encode();
    REQUIRE(capsJson["textDocumentSync"]["willSave"].template get<bool>());
    REQUIRE(capsJson["textDocumentSync"]["willSaveWaitUntil"].template get<bool>());
    REQUIRE(capsJson["semanticTokensProvider"]["full"]["delta"].template get<bool>());
}

TEST_CASE("semantic tokens: delta returns edits for unchanged document", "[semanticTokens][delta]") {
    application::App app;
    app.DidOpen(nlohmann::json{
        {"textDocument",
         {{"uri", "file:///tmp/s.dot"}, {"languageId", "dot"}, {"version", 1}, {"text", "digraph G { A -> B }"}}}});
    auto full = app.SemanticTokensFull(nlohmann::json{{"textDocument", {{"uri", "file:///tmp/s.dot"}}}});
    REQUIRE(full.contains("resultId"));
    const std::string id    = full["resultId"].template get<std::string>();
    auto              delta = app.SemanticTokensDelta(
        nlohmann::json{{"textDocument", {{"uri", "file:///tmp/s.dot"}}}, {"previousResultId", id}});
    REQUIRE(delta.contains("edits"));
    REQUIRE(delta["edits"].is_array());
}

TEST_CASE("pull diagnostics: full then unchanged", "[diagnostic][3.17]") {
    application::App app;
    app.DidOpen(nlohmann::json{
        {"textDocument",
         {{"uri", "file:///tmp/p.dot"}, {"languageId", "dot"}, {"version", 1}, {"text", "digraph G { A ->  "}}}});
    auto first = app.Diagnostic(nlohmann::json{{"textDocument", {{"uri", "file:///tmp/p.dot"}}}});
    REQUIRE(first["kind"].template get<std::string>() == "full");
    REQUIRE(first["items"].is_array());
    REQUIRE_FALSE(first["items"].empty());
    const std::string id = first["resultId"].template get<std::string>();
    auto              second
        = app.Diagnostic(nlohmann::json{{"textDocument", {{"uri", "file:///tmp/p.dot"}}}, {"previousResultId", id}});
    REQUIRE(second["kind"].template get<std::string>() == "unchanged");
}

TEST_CASE("workspace diagnostics: reports open documents", "[diagnostic][workspace]") {
    application::App app;
    app.DidOpen(nlohmann::json{
        {"textDocument",
         {{"uri", "file:///tmp/w.dot"}, {"languageId", "dot"}, {"version", 1}, {"text", "digraph G { A -> B }"}}}});
    auto report = app.WorkspaceDiagnostic(nlohmann::json{{"previousResultIds", nlohmann::json::array()}});
    REQUIRE(report["items"].is_array());
    REQUIRE(report["items"].size() == 1);
    REQUIRE(report["items"][0]["kind"].template get<std::string>() == "full");
}

TEST_CASE("inline value: reports graph stats at header", "[inlineValue][3.17]") {
    domain::service::Language language;
    const std::string         src = "digraph G { A -> B }";
    lsp::Range                range;
    range.start = {0, 0};
    range.end   = {0, 20};
    auto values = language.InlineValues(src, range);
    REQUIRE_FALSE(values.empty());
    REQUIRE(values[0].text.find("node") != std::string::npos);
}

TEST_CASE("moniker: returns moniker for identifier", "[moniker][3.16]") {
    domain::service::Language language;
    const std::string         src      = "digraph G { A -> B }";
    auto                      monikers = language.Monikers(0, 12, src);
    REQUIRE_FALSE(monikers.empty());
    REQUIRE(monikers[0].identifier == "A");
}

TEST_CASE("call hierarchy: prepare returns item for identifier", "[callHierarchy][3.16]") {
    domain::service::Language language;
    const std::string         src   = "digraph G { A -> B }";
    auto                      items = language.PrepareCallHierarchy(0, 12, "file:///tmp/c.dot", src);
    REQUIRE_FALSE(items.empty());
    REQUIRE(items[0].name == "A");
}

TEST_CASE("type hierarchy: prepare returns item for identifier", "[typeHierarchy][3.17]") {
    domain::service::Language language;
    const std::string         src   = "digraph G { A -> B }";
    auto                      items = language.PrepareTypeHierarchy(0, 12, "file:///tmp/t.dot", src);
    REQUIRE_FALSE(items.empty());
    REQUIRE(items[0].name == "A");
}

// ── LSP 3.16/3.17 续：编码协商、跨文档、CodeAction ──────────────────────

TEST_CASE("lifecycle: negotiate position encoding by client preference", "[lsp][encoding][3.17]") {
    domain::service::Lifecycle lifecycle;
    lsp::InitializeParams      params;
    params.capabilities.positionEncodings = {"utf-8", "utf-16"};
    auto result                           = lifecycle.Initialize(params);
    REQUIRE(result.capabilities.positionEncoding == "utf-16");
    REQUIRE(infra::common::NegotiatedPositionEncoding() == infra::common::PositionEncoding::Utf16);

    lsp::InitializeParams params2;
    params2.capabilities.positionEncodings = {"utf-8"};
    auto result2                           = lifecycle.Initialize(params2);
    REQUIRE(result2.capabilities.positionEncoding == "utf-8");
    REQUIRE(infra::common::NegotiatedPositionEncoding() == infra::common::PositionEncoding::Utf8);

    // 恢复默认编码，避免影响其他用例
    lsp::InitializeParams reset;
    lifecycle.Initialize(reset);
    REQUIRE(infra::common::NegotiatedPositionEncoding() == infra::common::PositionEncoding::Utf16);
}

TEST_CASE("references: cross-document search finds same identifier", "[references][workspace]") {
    application::App app;
    app.DidOpen(nlohmann::json{
        {"textDocument",
         {{"uri", "file:///tmp/r1.dot"}, {"languageId", "dot"}, {"version", 1}, {"text", "digraph G { A -> B }"}}}});
    app.DidOpen(nlohmann::json{
        {"textDocument",
         {{"uri", "file:///tmp/r2.dot"}, {"languageId", "dot"}, {"version", 1}, {"text", "digraph H { A -> C }"}}}});
    auto refs = app.References(nlohmann::json{{"textDocument", {{"uri", "file:///tmp/r1.dot"}}},
                                              {"position", {{"line", 0}, {"character", 12}}}});
    REQUIRE(refs.is_array());
    REQUIRE(refs.size() >= 2);
}

TEST_CASE("rename: cross-document edits target same identifier", "[rename][workspace]") {
    application::App app;
    app.DidOpen(nlohmann::json{
        {"textDocument",
         {{"uri", "file:///tmp/r1.dot"}, {"languageId", "dot"}, {"version", 1}, {"text", "digraph G { A -> B }"}}}});
    app.DidOpen(nlohmann::json{
        {"textDocument",
         {{"uri", "file:///tmp/r2.dot"}, {"languageId", "dot"}, {"version", 1}, {"text", "digraph H { A -> C }"}}}});
    auto edit = app.Rename(nlohmann::json{{"textDocument", {{"uri", "file:///tmp/r1.dot"}}},
                                          {"position", {{"line", 0}, {"character", 12}}},
                                          {"newName", "Z"}});
    REQUIRE(edit.contains("changes"));
    REQUIRE(edit["changes"].contains("file:///tmp/r1.dot"));
    REQUIRE(edit["changes"].contains("file:///tmp/r2.dot"));
    REQUIRE(edit["changes"]["file:///tmp/r1.dot"][0]["newText"].template get<std::string>() == "Z");
}

TEST_CASE("code action: offers quickfix for wrong edge direction", "[codeAction][3.16]") {
    application::App app;
    app.DidOpen(nlohmann::json{
        {"textDocument",
         {{"uri", "file:///tmp/ca.dot"}, {"languageId", "dot"}, {"version", 1}, {"text", "digraph G { A -- B }"}}}});
    auto actions = app.CodeAction(nlohmann::json{
        {"textDocument", {{"uri", "file:///tmp/ca.dot"}}},
        {"range", {{"start", {{"line", 0}, {"character", 0}}}, {"end", {{"line", 0}, {"character", 10}}}}},
        {"context", {{"diagnostics", nlohmann::json::array()}}}});
    REQUIRE(actions.is_array());
    bool found = false;
    for (auto &a : actions) {
        if (a["kind"] == "quickfix") {
            found = true;
            REQUIRE(a["edit"]["changes"]["file:///tmp/ca.dot"][0]["newText"].template get<std::string>() == "->");
        }
    }
    REQUIRE(found);
}

// ── Call / Type Hierarchy 真实数据 + inlayHint resolve ──────────────────────

TEST_CASE("inlay hint: resolve capability advertised", "[lsp][capability][3.17]") {
    domain::service::Lifecycle lifecycle;
    lsp::InitializeParams      params;
    auto                       result   = lifecycle.Initialize(params);
    auto                       capsJson = result.capabilities.Encode();
    REQUIRE(capsJson["inlayHintProvider"]["resolveProvider"].template get<bool>());
}

TEST_CASE("call hierarchy: incoming and outgoing edges", "[callHierarchy][3.16]") {
    application::App app;
    app.DidOpen(nlohmann::json{{"textDocument",
                                {{"uri", "file:///tmp/ch.dot"},
                                 {"languageId", "dot"},
                                 {"version", 1},
                                 {"text", "digraph G { A -> B -> C }"}}}});
    auto prepared = app.PrepareCallHierarchy(nlohmann::json{{"textDocument", {{"uri", "file:///tmp/ch.dot"}}},
                                                            {"position", {{"line", 0}, {"character", 17}}}});
    REQUIRE(prepared.is_array());
    REQUIRE_FALSE(prepared.empty());
    auto item     = prepared[0];
    auto incoming = app.CallHierarchyIncomingCalls(nlohmann::json{{"item", item}});
    REQUIRE(incoming.is_array());
    REQUIRE_FALSE(incoming.empty());
    REQUIRE(incoming[0]["from"]["name"].template get<std::string>() == "A");
    auto outgoing = app.CallHierarchyOutgoingCalls(nlohmann::json{{"item", item}});
    REQUIRE(outgoing.is_array());
    REQUIRE_FALSE(outgoing.empty());
    REQUIRE(outgoing[0]["to"]["name"].template get<std::string>() == "C");
}

TEST_CASE("type hierarchy: subgraph nesting yields supertypes/subtypes", "[typeHierarchy][3.17]") {
    application::App  app;
    const std::string text = "digraph G {\n"
                             "  subgraph cluster_outer {\n"
                             "    subgraph cluster_inner {\n"
                             "      A\n"
                             "    }\n"
                             "  }\n"
                             "}\n";
    app.DidOpen(nlohmann::json{
        {"textDocument", {{"uri", "file:///tmp/th.dot"}, {"languageId", "dot"}, {"version", 1}, {"text", text}}}});
    auto outer = app.PrepareTypeHierarchy(nlohmann::json{{"textDocument", {{"uri", "file:///tmp/th.dot"}}},
                                                         {"position", {{"line", 1}, {"character", 11}}}});
    REQUIRE(outer.is_array());
    REQUIRE_FALSE(outer.empty());
    auto subtypes = app.TypeHierarchySubtypes(nlohmann::json{{"item", outer[0]}});
    REQUIRE(subtypes.is_array());
    REQUIRE_FALSE(subtypes.empty());
    bool foundInner = false;
    for (auto &s : subtypes) {
        if (s["name"].template get<std::string>() == "cluster_inner")
            foundInner = true;
    }
    REQUIRE(foundInner);

    auto inner = app.PrepareTypeHierarchy(nlohmann::json{{"textDocument", {{"uri", "file:///tmp/th.dot"}}},
                                                         {"position", {{"line", 2}, {"character", 13}}}});
    REQUIRE(inner.is_array());
    REQUIRE_FALSE(inner.empty());
    auto supers = app.TypeHierarchySupertypes(nlohmann::json{{"item", inner[0]}});
    REQUIRE(supers.is_array());
    REQUIRE_FALSE(supers.empty());
    REQUIRE(supers[0]["name"].template get<std::string>() == "cluster_outer");
}

TEST_CASE("completion item resolve: enriches documentation", "[completion][resolve]") {
    application::App app;
    auto             resolved = app.Resolve(nlohmann::json{{"label", "shape"}});
    REQUIRE(resolved.contains("documentation"));
    REQUIRE_FALSE(resolved["documentation"].template get<std::string>().empty());
}

TEST_CASE("workspace file operations: rename and delete update open documents", "[workspace][files]") {
    application::App app;
    app.DidOpen(nlohmann::json{
        {"textDocument",
         {{"uri", "file:///tmp/dot-ls-old.dot"}, {"languageId", "dot"}, {"version", 1}, {"text", "digraph G {}"}}}});
    app.DidRenameFiles(nlohmann::json{{"files",
                                       nlohmann::json::array({{{"oldUri", "file:///tmp/dot-ls-old.dot"},
                                                               {"newUri", "file:///tmp/dot-ls-new.dot"}}})}});
    auto contentNew = app.TextDocumentContent(nlohmann::json{{"uri", "file:///tmp/dot-ls-new.dot"}});
    REQUIRE_FALSE(contentNew.is_null());
    REQUIRE(contentNew["text"].template get<std::string>() == "digraph G {}");

    app.DidDeleteFiles(nlohmann::json{{"files", nlohmann::json::array({{{"uri", "file:///tmp/dot-ls-new.dot"}}})}});
    auto contentDeleted = app.TextDocumentContent(nlohmann::json{{"uri", "file:///tmp/dot-ls-new.dot"}});
    REQUIRE(contentDeleted.is_null());
}

TEST_CASE("lifecycle: diagnosticProvider advertises workDoneProgress", "[lsp][capability][3.17]") {
    domain::service::Lifecycle lifecycle;
    lsp::InitializeParams      params;
    auto                       result   = lifecycle.Initialize(params);
    auto                       capsJson = result.capabilities.Encode();
    REQUIRE(capsJson["diagnosticProvider"]["workDoneProgress"].template get<bool>());
}

TEST_CASE("willSaveWaitUntil: returns formatting edits for open document", "[willSave][3.16]") {
    application::App app;
    app.DidOpen(nlohmann::json{
        {"textDocument",
         {{"uri", "file:///tmp/ws.dot"}, {"languageId", "dot"}, {"version", 1}, {"text", "digraph G { A -> B }"}}}});
    auto edits
        = app.WillSaveWaitUntil(nlohmann::json{{"textDocument", {{"uri", "file:///tmp/ws.dot"}}}, {"reason", 1}});
    REQUIRE(edits.is_array());
    REQUIRE_FALSE(edits.empty());
    REQUIRE(edits[0]["newText"].template get<std::string>().find("digraph") != std::string::npos);
}

TEST_CASE("willRenameFiles: updates image links referencing renamed file", "[workspace][renameFiles]") {
    application::App app;
    app.DidOpen(nlohmann::json{{"textDocument",
                                {{"uri", "file:///tmp/a.dot"},
                                 {"languageId", "dot"},
                                 {"version", 1},
                                 {"text", "digraph G {\n  A [image=\"old.png\"]\n}\n"}}}});
    auto edit = app.WillRenameFiles(nlohmann::json{
        {"files", nlohmann::json::array({{{"oldUri", "file:///tmp/old.png"}, {"newUri", "file:///tmp/new.png"}}})}});
    REQUIRE_FALSE(edit.is_null());
    REQUIRE(edit.contains("changes"));
    REQUIRE(edit["changes"].contains("file:///tmp/a.dot"));
    REQUIRE(edit["changes"]["file:///tmp/a.dot"][0]["newText"].template get<std::string>() == "\"new.png\"");
}

TEST_CASE("client capabilities: decode dynamic registration flag", "[lsp][capability]") {
    lsp::ClientCapabilities caps;
    caps.Decode(nlohmann::json{{"workspace", {{"didChangeWatchedFiles", {{"dynamicRegistration", true}}}}}});
    REQUIRE(caps.didChangeWatchedFilesDynamicRegistration);
}

TEST_CASE("client capabilities: decode workspace configuration flag", "[lsp][capability]") {
    lsp::ClientCapabilities caps;
    caps.Decode(nlohmann::json{{"workspace", {{"configuration", true}}}});
    REQUIRE(caps.workspaceConfiguration);
}

TEST_CASE("lifecycle: advertise workspaceSymbolProvider resolveProvider", "[lsp][capability]") {
    domain::service::Lifecycle lifecycle;
    lsp::InitializeParams      params;
    auto                       result   = lifecycle.Initialize(params);
    auto                       capsJson = result.capabilities.Encode();
    REQUIRE(capsJson["workspaceSymbolProvider"]["resolveProvider"].template get<bool>());
}

TEST_CASE("settings: apply formatting options used by willSaveWaitUntil", "[settings][willSave]") {
    application::App app;
    app.ApplySettings(nlohmann::json{{"formatting", {{"tabSize", 2}, {"insertSpaces", false}}}});
    app.DidOpen(nlohmann::json{
        {"textDocument",
         {{"uri", "file:///tmp/set.dot"}, {"languageId", "dot"}, {"version", 1}, {"text", "digraph G { A -> B }"}}}});
    auto edits
        = app.WillSaveWaitUntil(nlohmann::json{{"textDocument", {{"uri", "file:///tmp/set.dot"}}}, {"reason", 1}});
    REQUIRE(edits.is_array());
    REQUIRE_FALSE(edits.empty());
    REQUIRE(edits[0]["newText"].template get<std::string>().find('\t') != std::string::npos);
}

TEST_CASE("client capabilities: decode workspace refresh support", "[lsp][capability]") {
    lsp::ClientCapabilities caps;
    caps.Decode(nlohmann::json{{"workspace",
                                {{"diagnostics", {{"refreshSupport", true}}},
                                 {"semanticTokens", {{"refreshSupport", true}}},
                                 {"inlayHint", {{"refreshSupport", true}}},
                                 {"codeLens", {{"refreshSupport", true}}},
                                 {"inlineValue", {{"refreshSupport", true}}}}}});
    REQUIRE(caps.diagnosticsRefreshSupport);
    REQUIRE(caps.semanticTokensRefreshSupport);
    REQUIRE(caps.inlayHintRefreshSupport);
    REQUIRE(caps.codeLensRefreshSupport);
    REQUIRE(caps.inlineValueRefreshSupport);
}

TEST_CASE("client capabilities: decode window workDoneProgress flag", "[lsp][capability]") {
    lsp::ClientCapabilities caps;
    caps.Decode(nlohmann::json{{"window", {{"workDoneProgress", true}}}});
    REQUIRE(caps.windowWorkDoneProgress);
}

TEST_CASE("cancel registry: marks current and pending requests", "[cancel]") {
    infra::common::BeginRequest("i:1");
    REQUIRE_FALSE(infra::common::IsCanceled());
    infra::common::CancelRequest("i:1");
    REQUIRE(infra::common::IsCanceled());
    infra::common::EndRequest();
    REQUIRE_FALSE(infra::common::IsCanceled());

    // 取消先于请求开始到达
    infra::common::CancelRequest("s:2");
    infra::common::BeginRequest("s:2");
    REQUIRE(infra::common::IsCanceled());
    infra::common::EndRequest();
    REQUIRE_FALSE(infra::common::IsCanceled());
}
