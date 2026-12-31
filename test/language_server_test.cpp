#include "application/app.hpp"
#include "application/service/lifecycle.hpp"
#include "application/service/position_encoding_state.hpp"
#include "domain/service/dot_attribute_catalog.hpp"
#include "domain/value_object/formatting_options.hpp"
#include "infrastructure/common/cancel.hpp"
#include "infrastructure/common/cancellation_adapter.hpp"
#include "infrastructure/common/file_uri_adapter.hpp"
#include "infrastructure/common/text_encoding.hpp"
#include "infrastructure/formatter/dot_formatter.hpp"
#include "infrastructure/formatter/dot_formatter_adapter.hpp"
#include "infrastructure/parser/tree_sitter_adapter.hpp"
#include "infrastructure/parser/tree_sitter_port_adapter.hpp"
#include "presentation/bootstrap.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

namespace {

auto MakeLanguage() -> domain::service::Language {
    auto positionEncoding = std::make_shared<application::service::PositionEncodingState>();
    return domain::service::Language(std::make_unique<infrastructure::formatter::DotFormatterAdapter>(),
                                     std::make_unique<infrastructure::parser::TreeSitterAdapter>(),
                                     positionEncoding,
                                     std::make_shared<infrastructure::common::FileUriAdapter>(),
                                     std::make_shared<infrastructure::common::CancellationAdapter>());
}

}  // namespace

// ── DotFormatter 单元测试 ─────────────────────────────────────────────────────

TEST_CASE("formatter: basic digraph", "[formatter]") {
    const std::string                       src = "DIGRAPH G{A->B}";
    domain::value_object::FormattingOptions opts{.tabSize = 4, .insertSpaces = true};
    auto                                    result = infrastructure::formatter::DotFormatter::Format(src, opts);
    REQUIRE_FALSE(result.empty());
    REQUIRE(result.find("digraph") != std::string::npos);
    REQUIRE(result.find("A -> B") != std::string::npos);
    REQUIRE(result.find('\n') != std::string::npos);
}

TEST_CASE("formatter: attr_list normalized", "[formatter]") {
    const std::string                       src = "graph G { node [shape=box;color=red] }";
    domain::value_object::FormattingOptions opts;
    auto                                    result = infrastructure::formatter::DotFormatter::Format(src, opts);
    REQUIRE_FALSE(result.empty());
    REQUIRE(result.find("[shape=box, color=red]") != std::string::npos);
}

TEST_CASE("formatter: strict keyword preserved", "[formatter]") {
    const std::string                       src = "strict digraph G { A -> B }";
    domain::value_object::FormattingOptions opts;
    auto                                    result = infrastructure::formatter::DotFormatter::Format(src, opts);
    REQUIRE_FALSE(result.empty());
    REQUIRE(result.find("strict") != std::string::npos);
    REQUIRE(result.find("digraph") != std::string::npos);
}

TEST_CASE("formatter: subgraph indented", "[formatter]") {
    const std::string                       src = "digraph G{subgraph cluster_0{A B}}";
    domain::value_object::FormattingOptions opts{.tabSize = 4, .insertSpaces = true};
    auto                                    result = infrastructure::formatter::DotFormatter::Format(src, opts);
    REQUIRE_FALSE(result.empty());
    REQUIRE(result.find("subgraph cluster_0") != std::string::npos);
    REQUIRE(result.find("        A") != std::string::npos);
}

TEST_CASE("formatter: comment preserved", "[formatter]") {
    const std::string                       src = "digraph G {\n// hello\nA -> B\n}";
    domain::value_object::FormattingOptions opts;
    auto                                    result = infrastructure::formatter::DotFormatter::Format(src, opts);
    REQUIRE_FALSE(result.empty());
    REQUIRE(result.find("// hello") != std::string::npos);
}

TEST_CASE("formatter: broken source returns empty", "[formatter]") {
    const std::string                       src = "digraph G { A ->  ";
    domain::value_object::FormattingOptions opts;
    REQUIRE(infrastructure::formatter::DotFormatter::Format(src, opts).empty());
}

TEST_CASE("formatter: tab indentation option", "[formatter]") {
    const std::string                       src = "digraph G { A -> B }";
    domain::value_object::FormattingOptions opts{.tabSize = 4, .insertSpaces = false};
    auto                                    result = infrastructure::formatter::DotFormatter::Format(src, opts);
    REQUIRE_FALSE(result.empty());
    REQUIRE(result.find('\t') != std::string::npos);
}

TEST_CASE("formatter: final newline added", "[formatter]") {
    const std::string                       src = "graph G{}";
    domain::value_object::FormattingOptions opts;
    auto                                    result = infrastructure::formatter::DotFormatter::Format(src, opts);
    REQUIRE_FALSE(result.empty());
    REQUIRE(result.back() == '\n');
}

TEST_CASE("lifecycle: advertise typeDefinition capability", "[lsp][capability]") {
    application::service::Lifecycle lifecycle;
    lsp::InitializeParams           params;
    auto                            result = lifecycle.Initialize(params);
    REQUIRE(result.capabilities.typeDefinitionProvider);
}

TEST_CASE("lifecycle: advertise implementation capability", "[lsp][capability]") {
    application::service::Lifecycle lifecycle;
    lsp::InitializeParams           params;
    auto                            result = lifecycle.Initialize(params);
    REQUIRE(result.capabilities.implementationProvider);
}

TEST_CASE("lifecycle: advertise prepareRename capability", "[lsp][capability]") {
    application::service::Lifecycle lifecycle;
    lsp::InitializeParams           params;
    auto                            result   = lifecycle.Initialize(params);
    auto                            capsJson = result.capabilities.Encode();
    REQUIRE(capsJson.contains("renameProvider"));
    REQUIRE(capsJson["renameProvider"].is_object());
    REQUIRE(capsJson["renameProvider"]["prepareProvider"].template get<bool>());
}

TEST_CASE("lifecycle: advertise resolve providers consistently", "[lsp][capability]") {
    application::service::Lifecycle lifecycle;
    lsp::InitializeParams           params;
    auto                            result   = lifecycle.Initialize(params);
    auto                            capsJson = result.capabilities.Encode();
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
    infrastructure::parser::TreeSitter ts;
    auto                      tree = ts.Parse(kSrc);
    auto                      syms = ts.GetDocumentSymbols(tree.get(), kSrc);
    REQUIRE(syms.size() == 1);
    REQUIRE(syms[0].kind == 2);  // Module
    REQUIRE(syms[0].name.find("digraph") != std::string::npos);
}

TEST_CASE("document symbol: node_stmt as Variable child", "[symbol]") {
    infrastructure::parser::TreeSitter ts;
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
    infrastructure::parser::TreeSitter ts;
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
    infrastructure::parser::TreeSitter ts;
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
    infrastructure::parser::TreeSitter ts;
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
    infrastructure::parser::TreeSitter ts;
    auto                      tree = ts.Parse(kSrc);
    // 第 2 行第 4 列（'A' in "    A -> B -> C"）
    auto chain = ts.GetAncestorChain(tree.get(), 2, 4);
    REQUIRE(chain.size() >= 4);
    REQUIRE(chain[0].startChar == 4);
}

TEST_CASE("selection range: root reached at end of chain", "[selection]") {
    infrastructure::parser::TreeSitter ts;
    auto                      tree  = ts.Parse(kSrc);
    auto                      chain = ts.GetAncestorChain(tree.get(), 0, 0);
    REQUIRE_FALSE(chain.empty());
    // 最后一个是 source_file 根节点，起始 (0,0)
    REQUIRE(chain.back().startLine == 0);
    REQUIRE(chain.back().startChar == 0);
}

// ── GetGraphStats 测试 ────────────────────────────────────────────────────────

TEST_CASE("graph stats: type and id detected", "[stats]") {
    infrastructure::parser::TreeSitter ts;
    auto                      tree  = ts.Parse(kSrc);
    auto                      stats = ts.GetGraphStats(tree.get(), kSrc);
    REQUIRE(stats.graphType == "digraph");
    REQUIRE(stats.graphId == "G");
    REQUIRE(stats.headerLine == 0);
}

TEST_CASE("graph stats: node and edge counts", "[stats]") {
    infrastructure::parser::TreeSitter ts;
    // 2 node_stmt: "node [shape=box]" 和 "A [label=...]"
    // 2 edge_stmt: "A -> B -> C" 和 "E -> F"
    auto tree  = ts.Parse(kSrc);
    auto stats = ts.GetGraphStats(tree.get(), kSrc);
    REQUIRE(stats.nodeCount >= 1);
    REQUIRE(stats.edgeCount >= 2);
}

TEST_CASE("graph stats: empty source gives no type", "[stats]") {
    infrastructure::parser::TreeSitter ts;
    const std::string         src   = "";
    auto                      tree  = ts.Parse(src);
    auto                      stats = ts.GetGraphStats(tree.get(), src);
    REQUIRE(stats.graphType.empty());
}

// ── GetAttributeLinks 测试 ────────────────────────────────────────────────────

TEST_CASE("document link: image attribute extracted", "[link]") {
    const std::string         src = "digraph G { A [image=\"/path/to/img.png\"] }";
    infrastructure::parser::TreeSitter ts;
    auto                      tree  = ts.Parse(src);
    auto                      links = ts.GetAttributeLinks(tree.get(), src);
    REQUIRE(links.size() == 1);
    REQUIRE(links[0].attrName == "image");
    REQUIRE(links[0].value == "/path/to/img.png");
}

TEST_CASE("document link: URL attribute extracted", "[link]") {
    const std::string         src = "digraph G { A [URL=\"https://example.com\"] }";
    infrastructure::parser::TreeSitter ts;
    auto                      tree  = ts.Parse(src);
    auto                      links = ts.GetAttributeLinks(tree.get(), src);
    REQUIRE(links.size() == 1);
    REQUIRE(links[0].attrName == "URL");
    REQUIRE(links[0].value == "https://example.com");
}

TEST_CASE("document link: no links in plain graph", "[link]") {
    infrastructure::parser::TreeSitter ts;
    auto                      tree  = ts.Parse(kSrc);
    auto                      links = ts.GetAttributeLinks(tree.get(), kSrc);
    REQUIRE(links.empty());
}

TEST_CASE("document link: relative image path resolves against document uri", "[link][lsp]") {
    auto app = presentation::CreateApp();
    app.DidOpen(nlohmann::json{{"textDocument",
                                {{"uri", "file:///tmp/project/a.dot"},
                                 {"languageId", "dot"},
                                 {"version", 1},
                                 {"text", "digraph G { A [image=\"img/pic.png\", URL=\"https://example.com\"] }"}}}});
    auto links = app.DocumentLink(nlohmann::json{{"textDocument", {{"uri", "file:///tmp/project/a.dot"}}}});
    REQUIRE(links.is_array());
    REQUIRE(links.size() == 2);
    REQUIRE(links[0]["target"].template get<std::string>() == "file:///tmp/project/img/pic.png");
    REQUIRE(links[1]["target"].template get<std::string>() == "https://example.com");
}

// ── 语义诊断测试 ──────────────────────────────────────────────────────────────

TEST_CASE("diagnostics: undirected edge in digraph is error", "[diag]") {
    const std::string         src = "digraph G { A -- B }";
    infrastructure::parser::TreeSitter ts;
    auto                      tree  = ts.Parse(src);
    auto                      diags = ts.GetErrors(tree.get(), src);
    REQUIRE_FALSE(diags.empty());
    REQUIRE(diags[0].severity == lsp::DiagnosticSeverity::Error);
}

TEST_CASE("diagnostics: directed edge in undirected graph is error", "[diag]") {
    const std::string         src = "graph G { A -> B }";
    infrastructure::parser::TreeSitter ts;
    auto                      tree  = ts.Parse(src);
    auto                      diags = ts.GetErrors(tree.get(), src);
    REQUIRE_FALSE(diags.empty());
}

TEST_CASE("diagnostics: valid digraph has no errors", "[diag]") {
    infrastructure::parser::TreeSitter ts;
    auto                      tree  = ts.Parse(kSrc);
    auto                      diags = ts.GetErrors(tree.get(), kSrc);
    REQUIRE(diags.empty());
}

// ── Document Color 测试 ───────────────────────────────────────────────────────

TEST_CASE("lifecycle: advertise colorProvider capability", "[lsp][capability]") {
    application::service::Lifecycle lifecycle;
    auto                            result = lifecycle.Initialize({});
    REQUIRE(result.capabilities.colorProvider);
}

TEST_CASE("document color: hex fillcolor attribute extracted", "[color]") {
    const std::string         src = "digraph G { A [fillcolor=\"#ff0000\"] }";
    infrastructure::parser::TreeSitter ts;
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
    infrastructure::parser::TreeSitter ts;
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
    infrastructure::parser::TreeSitter ts;
    auto                      tree    = ts.Parse(kSrc);
    auto                      entries = ts.GetColorAttributes(tree.get(), kSrc);
    REQUIRE(entries.empty());
}

// ── LSP 3.18 能力与功能测试 ──────────────────────────────────────────────

TEST_CASE("lifecycle: advertise 3.18 inlineCompletion capability", "[lsp][capability][3.18]") {
    application::service::Lifecycle lifecycle;
    lsp::InitializeParams           params;
    auto                            result   = lifecycle.Initialize(params);
    auto                            capsJson = result.capabilities.Encode();
    REQUIRE(result.capabilities.inlineCompletionProvider);
    REQUIRE(result.capabilities.inlineCompletionWorkDoneProgress);
    REQUIRE(capsJson.contains("inlineCompletionProvider"));
    REQUIRE(capsJson["inlineCompletionProvider"].is_object());
    REQUIRE(capsJson["inlineCompletionProvider"]["workDoneProgress"].template get<bool>());
}

TEST_CASE("lifecycle: advertise 3.18 rangesFormatting capability", "[lsp][capability][3.18]") {
    application::service::Lifecycle lifecycle;
    lsp::InitializeParams           params;
    auto                            result   = lifecycle.Initialize(params);
    auto                            capsJson = result.capabilities.Encode();
    REQUIRE(result.capabilities.documentRangeFormattingRangesSupport);
    REQUIRE(result.capabilities.documentRangeFormattingWorkDoneProgress);
    REQUIRE(capsJson["documentRangeFormattingProvider"].is_object());
    REQUIRE(capsJson["documentRangeFormattingProvider"]["rangesSupport"].template get<bool>());
    REQUIRE(capsJson["documentRangeFormattingProvider"]["workDoneProgress"].template get<bool>());
}

TEST_CASE("lifecycle: advertise 3.18 workspace textDocumentContent capability", "[lsp][capability][3.18]") {
    application::service::Lifecycle lifecycle;
    lsp::InitializeParams           params;
    auto                            result   = lifecycle.Initialize(params);
    auto                            capsJson = result.capabilities.Encode();
    REQUIRE(capsJson.contains("workspace"));
    REQUIRE(capsJson["workspace"].contains("textDocumentContent"));
    const auto schemes = capsJson["workspace"]["textDocumentContent"]["schemes"];
    REQUIRE(schemes.is_array());
    REQUIRE(schemes.size() >= 1);
}

TEST_CASE("inline completion: extends typed prefix with attribute value", "[completion][inline][3.18]") {
    auto                        language = MakeLanguage();
    const std::string           src      = "digraph G {\n    A [shape=ci\n}\n";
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
    auto                    language = MakeLanguage();
    const std::string       src      = "digraph G {\nA->B\nC->D\n}\n";
    std::vector<lsp::Range> ranges;
    lsp::Range              r1;
    r1.start = {1, 0};
    r1.end   = {1, 0};
    lsp::Range r2;
    r2.start = {2, 0};
    r2.end   = {2, 0};
    ranges.push_back(r1);
    ranges.push_back(r2);
    domain::value_object::FormattingOptions opts{.tabSize = 4, .insertSpaces = true};
    auto                                    edits = language.RangesFormatting(src, ranges, opts);
    REQUIRE(edits.size() == 2);
    REQUIRE(edits[0].newText.find("A -> B") != std::string::npos);
    REQUIRE(edits[1].newText.find("C -> D") != std::string::npos);
}

TEST_CASE("textDocumentContent: returns open document content", "[lsp][content][3.18]") {
    auto app = presentation::CreateApp();
    app.DidOpen(nlohmann::json{
        {"textDocument",
         {{"uri", "file:///tmp/a.dot"}, {"languageId", "dot"}, {"version", 1}, {"text", "digraph G {}"}}}});
    auto result = app.TextDocumentContent(nlohmann::json{{"uri", "file:///tmp/a.dot"}});
    REQUIRE_FALSE(result.is_null());
    REQUIRE(result["text"].template get<std::string>() == "digraph G {}");
}

// ── LSP 3.16/3.17 能力与功能测试 ──────────────────────────────────────────────

TEST_CASE("lifecycle: advertise hierarchy / inlineValue / moniker capabilities", "[lsp][capability][3.16]") {
    application::service::Lifecycle lifecycle;
    lsp::InitializeParams           params;
    auto                            result   = lifecycle.Initialize(params);
    auto                            capsJson = result.capabilities.Encode();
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
    application::service::Lifecycle lifecycle;
    lsp::InitializeParams           params;
    auto                            result   = lifecycle.Initialize(params);
    auto                            capsJson = result.capabilities.Encode();
    REQUIRE(capsJson.contains("diagnosticProvider"));
    REQUIRE(capsJson["diagnosticProvider"]["workspaceDiagnostics"].template get<bool>());
    REQUIRE(capsJson.contains("workspace"));
    REQUIRE(capsJson["workspace"].contains("workspaceFolders"));
    REQUIRE(capsJson["workspace"]["workspaceFolders"]["supported"].template get<bool>());
    REQUIRE(capsJson["workspace"].contains("fileOperations"));
    REQUIRE(capsJson["workspace"]["fileOperations"]["willRename"].contains("filters"));
}

TEST_CASE("lifecycle: advertise willSave and semantic tokens delta", "[lsp][capability][3.16]") {
    application::service::Lifecycle lifecycle;
    lsp::InitializeParams           params;
    auto                            result   = lifecycle.Initialize(params);
    auto                            capsJson = result.capabilities.Encode();
    REQUIRE(capsJson["textDocumentSync"]["willSave"].template get<bool>());
    REQUIRE(capsJson["textDocumentSync"]["willSaveWaitUntil"].template get<bool>());
    REQUIRE(capsJson["semanticTokensProvider"]["full"]["delta"].template get<bool>());
}

TEST_CASE("semantic tokens: delta returns edits for unchanged document", "[semanticTokens][delta]") {
    auto app = presentation::CreateApp();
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
    auto app = presentation::CreateApp();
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

TEST_CASE("pull diagnostics: document change and reopen invalidate cached result", "[diagnostic][3.17]") {
    auto app = presentation::CreateApp();
    const std::string uri  = "file:///tmp/pull.dot";
    const std::string bad  = "digraph G { A -- B }";
    const std::string good = "digraph G { A -> B }";
    app.DidOpen(nlohmann::json{{"textDocument", {{"uri", uri}, {"languageId", "dot"}, {"version", 1}, {"text", bad}}}});
    auto first = app.Diagnostic(nlohmann::json{{"textDocument", {{"uri", uri}}}});
    REQUIRE(first["kind"].template get<std::string>() == "full");
    const std::string firstId = first["resultId"].template get<std::string>();

    app.DidChange(nlohmann::json{{"textDocument", {{"uri", uri}, {"version", 2}}},
                                 {"contentChanges", nlohmann::json::array({{{"text", good}}})}});
    auto afterChange = app.Diagnostic(nlohmann::json{{"textDocument", {{"uri", uri}}}, {"previousResultId", firstId}});
    REQUIRE(afterChange["kind"].template get<std::string>() == "full");
    REQUIRE(afterChange["items"].empty());
    const std::string afterId = afterChange["resultId"].template get<std::string>();

    app.DidClose(nlohmann::json{{"textDocument", {{"uri", uri}}}});
    app.DidOpen(nlohmann::json{{"textDocument", {{"uri", uri}, {"languageId", "dot"}, {"version", 1}, {"text", bad}}}});
    auto reopened = app.Diagnostic(nlohmann::json{{"textDocument", {{"uri", uri}}}, {"previousResultId", afterId}});
    REQUIRE(reopened["kind"].template get<std::string>() == "full");
    REQUIRE_FALSE(reopened["items"].empty());
}

TEST_CASE("workspace diagnostics: reports open documents", "[diagnostic][workspace]") {
    auto app = presentation::CreateApp();
    app.DidOpen(nlohmann::json{
        {"textDocument",
         {{"uri", "file:///tmp/w.dot"}, {"languageId", "dot"}, {"version", 1}, {"text", "digraph G { A -> B }"}}}});
    auto report = app.WorkspaceDiagnostic(nlohmann::json{{"previousResultIds", nlohmann::json::array()}});
    REQUIRE(report["items"].is_array());
    REQUIRE(report["items"].size() == 1);
    REQUIRE(report["items"][0]["kind"].template get<std::string>() == "full");
}

TEST_CASE("inline value: reports graph stats at header", "[inlineValue][3.17]") {
    auto              language = MakeLanguage();
    const std::string src      = "digraph G { A -> B }";
    lsp::Range        range;
    range.start = {0, 0};
    range.end   = {0, 20};
    auto values = language.InlineValues(src, range);
    REQUIRE_FALSE(values.empty());
    REQUIRE(values[0].text.find("node") != std::string::npos);
}

TEST_CASE("moniker: returns moniker for identifier", "[moniker][3.16]") {
    auto              language = MakeLanguage();
    const std::string src      = "digraph G { A -> B }";
    auto              monikers = language.Monikers(0, 12, src);
    REQUIRE_FALSE(monikers.empty());
    REQUIRE(monikers[0].identifier == "A");
}

TEST_CASE("call hierarchy: prepare returns item for identifier", "[callHierarchy][3.16]") {
    auto              language = MakeLanguage();
    const std::string src      = "digraph G { A -> B }";
    auto              items    = language.PrepareCallHierarchy(0, 12, "file:///tmp/c.dot", src);
    REQUIRE_FALSE(items.empty());
    REQUIRE(items[0].name == "A");
}

TEST_CASE("type hierarchy: prepare returns item for identifier", "[typeHierarchy][3.17]") {
    auto              language = MakeLanguage();
    const std::string src      = "digraph G { A -> B }";
    auto              items    = language.PrepareTypeHierarchy(0, 12, "file:///tmp/t.dot", src);
    REQUIRE_FALSE(items.empty());
    REQUIRE(items[0].name == "A");
}

// ── LSP 3.16/3.17 续：编码协商、跨文档、CodeAction ──────────────────────

TEST_CASE("lifecycle: negotiate position encoding by client preference", "[lsp][encoding][3.17]") {
    auto                            state = std::make_shared<application::service::PositionEncodingState>();
    application::service::Lifecycle lifecycle(state);
    lsp::InitializeParams           params;
    params.capabilities.positionEncodings = {"utf-8", "utf-16"};
    auto result                           = lifecycle.Initialize(params);
    REQUIRE(result.capabilities.positionEncoding == "utf-16");
    REQUIRE(state->Current() == domain::value_object::PositionEncoding::Utf16);

    lsp::InitializeParams params2;
    params2.capabilities.positionEncodings = {"utf-8"};
    auto result2                           = lifecycle.Initialize(params2);
    REQUIRE(result2.capabilities.positionEncoding == "utf-8");
    REQUIRE(state->Current() == domain::value_object::PositionEncoding::Utf8);

    // 恢复默认编码，避免影响其他用例
    lsp::InitializeParams reset;
    lifecycle.Initialize(reset);
    REQUIRE(state->Current() == domain::value_object::PositionEncoding::Utf16);
}

TEST_CASE("references: cross-document search finds same identifier", "[references][workspace]") {
    auto app = presentation::CreateApp();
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

TEST_CASE("references: includeDeclaration filters declaration location", "[references]") {
    auto app = presentation::CreateApp();
    app.DidOpen(nlohmann::json{{"textDocument",
                                {{"uri", "file:///tmp/refs.dot"},
                                 {"languageId", "dot"},
                                 {"version", 1},
                                 {"text", "digraph G { A -> B -> A }"}}}});
    auto withDecl    = app.References(nlohmann::json{{"textDocument", {{"uri", "file:///tmp/refs.dot"}}},
                                                     {"position", {{"line", 0}, {"character", 12}}},
                                                     {"context", {{"includeDeclaration", true}}}});
    auto withoutDecl = app.References(nlohmann::json{{"textDocument", {{"uri", "file:///tmp/refs.dot"}}},
                                                     {"position", {{"line", 0}, {"character", 12}}},
                                                     {"context", {{"includeDeclaration", false}}}});
    REQUIRE(withDecl.size() == 2);
    REQUIRE(withoutDecl.size() == 1);
}

TEST_CASE("rename: cross-document edits target same identifier", "[rename][workspace]") {
    auto app = presentation::CreateApp();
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
    auto app = presentation::CreateApp();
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

TEST_CASE("code action: context.only filters action kinds", "[codeAction][3.16]") {
    auto app = presentation::CreateApp();
    app.DidOpen(nlohmann::json{
        {"textDocument",
         {{"uri", "file:///tmp/ca.dot"}, {"languageId", "dot"}, {"version", 1}, {"text", "digraph G { A -- B }"}}}});
    const auto range
        = nlohmann::json{{"start", {{"line", 0}, {"character", 0}}}, {"end", {{"line", 0}, {"character", 20}}}};
    auto call = [&](std::initializer_list<const char *> only) {
        auto onlyJson = nlohmann::json::array();
        for (const auto *k : only)
            onlyJson.push_back(k);
        return app.CodeAction(nlohmann::json{{"textDocument", {{"uri", "file:///tmp/ca.dot"}}},
                                             {"range", range},
                                             {"context", {{"only", onlyJson}}}});
    };

    auto quickfixes = call({"quickfix"});
    REQUIRE_FALSE(quickfixes.empty());
    for (auto &a : quickfixes)
        REQUIRE(a["kind"].template get<std::string>() == "quickfix");

    auto sources = call({"source"});
    REQUIRE_FALSE(sources.empty());
    for (auto &a : sources)
        REQUIRE(a["kind"].template get<std::string>() == "source");

    REQUIRE(call({"refactor"}).empty());
}

// ── Call / Type Hierarchy 真实数据 + inlayHint resolve ──────────────────────

TEST_CASE("inlay hint: resolve capability advertised", "[lsp][capability][3.17]") {
    application::service::Lifecycle lifecycle;
    lsp::InitializeParams           params;
    auto                            result   = lifecycle.Initialize(params);
    auto                            capsJson = result.capabilities.Encode();
    REQUIRE(capsJson["inlayHintProvider"]["resolveProvider"].template get<bool>());
}

TEST_CASE("call hierarchy: incoming and outgoing edges", "[callHierarchy][3.16]") {
    auto app = presentation::CreateApp();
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
    // fromRanges 应指向调用方（A）在文档中的位置，而不是被调用方（B）
    REQUIRE(incoming[0]["fromRanges"][0]["start"]["character"].template get<std::uint64_t>() == 12);
    auto outgoing = app.CallHierarchyOutgoingCalls(nlohmann::json{{"item", item}});
    REQUIRE(outgoing.is_array());
    REQUIRE_FALSE(outgoing.empty());
    REQUIRE(outgoing[0]["to"]["name"].template get<std::string>() == "C");
}

TEST_CASE("type hierarchy: subgraph nesting yields supertypes/subtypes", "[typeHierarchy][3.17]") {
    auto app = presentation::CreateApp();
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
    auto app = presentation::CreateApp();
    auto             resolved = app.Resolve(nlohmann::json{{"label", "shape"}});
    REQUIRE(resolved.contains("documentation"));
    REQUIRE_FALSE(resolved["documentation"].template get<std::string>().empty());
}

TEST_CASE("workspace file operations: rename and delete update open documents", "[workspace][files]") {
    auto app = presentation::CreateApp();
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
    application::service::Lifecycle lifecycle;
    lsp::InitializeParams           params;
    auto                            result   = lifecycle.Initialize(params);
    auto                            capsJson = result.capabilities.Encode();
    REQUIRE(capsJson["diagnosticProvider"]["workDoneProgress"].template get<bool>());
}

TEST_CASE("willSaveWaitUntil: returns formatting edits for open document", "[willSave][3.16]") {
    auto app = presentation::CreateApp();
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
    auto app = presentation::CreateApp();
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

TEST_CASE("lifecycle: advertise workspaceSymbolProvider resolveSupport", "[lsp][capability]") {
    application::service::Lifecycle lifecycle;
    lsp::InitializeParams           params;
    auto                            result   = lifecycle.Initialize(params);
    auto                            capsJson = result.capabilities.Encode();
    REQUIRE(capsJson["workspaceSymbolProvider"]["resolveSupport"]["properties"].is_array());
    REQUIRE(capsJson["workspaceSymbolProvider"]["resolveSupport"]["properties"][0].template get<std::string>()
            == "location");
}

TEST_CASE("settings: apply formatting options used by willSaveWaitUntil", "[settings][willSave]") {
    auto app = presentation::CreateApp();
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

TEST_CASE("client capabilities: decode document symbol / hover / foldingRange refresh", "[lsp][capability]") {
    lsp::ClientCapabilities caps;
    caps.Decode(nlohmann::json{{"textDocument",
                                {{"documentSymbol", {{"hierarchicalDocumentSymbolSupport", true}}},
                                 {"hover", {{"contentFormat", nlohmann::json::array({"plaintext", "markdown"})}}}}},
                               {"workspace", {{"foldingRange", {{"refreshSupport", true}}}}}});
    REQUIRE(caps.hierarchicalDocumentSymbolSupport);
    REQUIRE(caps.hoverContentFormats.size() == 2);
    REQUIRE(caps.hoverContentFormats[0] == "plaintext");
    REQUIRE(caps.foldingRangeRefreshSupport);
}

TEST_CASE("document symbol: respects hierarchicalDocumentSymbolSupport", "[symbol][lsp]") {
    const std::string uri = "file:///tmp/sym.dot";
    const std::string src = "digraph G { A -> B }";
    {
        auto app = presentation::CreateApp();
        app.Initialize(nlohmann::json{{"capabilities", nlohmann::json::object()}});
        app.DidOpen(
            nlohmann::json{{"textDocument", {{"uri", uri}, {"languageId", "dot"}, {"version", 1}, {"text", src}}}});
        auto syms = app.DocumentSymbol(nlohmann::json{{"textDocument", {{"uri", uri}}}});
        REQUIRE(syms.is_array());
        REQUIRE_FALSE(syms.empty());
        REQUIRE(syms[0].contains("location"));
        REQUIRE_FALSE(syms[0].contains("children"));
        REQUIRE_FALSE(syms[0].contains("selectionRange"));
    }
    {
        auto app = presentation::CreateApp();
        app.Initialize(nlohmann::json{
            {"capabilities", {{"textDocument", {{"documentSymbol", {{"hierarchicalDocumentSymbolSupport", true}}}}}}}});
        app.DidOpen(
            nlohmann::json{{"textDocument", {{"uri", uri}, {"languageId", "dot"}, {"version", 1}, {"text", src}}}});
        auto syms = app.DocumentSymbol(nlohmann::json{{"textDocument", {{"uri", uri}}}});
        REQUIRE(syms.is_array());
        REQUIRE_FALSE(syms.empty());
        REQUIRE(syms[0].contains("selectionRange"));
        REQUIRE_FALSE(syms[0].contains("location"));
    }
}

TEST_CASE("hover: respects client contentFormat", "[hover][lsp]") {
    const std::string uri = "file:///tmp/hover.dot";
    const std::string src = "digraph G { A -> B }";
    {
        auto app = presentation::CreateApp();
        app.Initialize(nlohmann::json{
            {"capabilities",
             {{"textDocument", {{"hover", {{"contentFormat", nlohmann::json::array({"plaintext"})}}}}}}}});
        app.DidOpen(
            nlohmann::json{{"textDocument", {{"uri", uri}, {"languageId", "dot"}, {"version", 1}, {"text", src}}}});
        auto hover = app.Hover(
            nlohmann::json{{"textDocument", {{"uri", uri}}}, {"position", {{"line", 0}, {"character", 2}}}});
        REQUIRE(hover.is_object());
        REQUIRE(hover["contents"]["kind"].template get<std::string>() == "plaintext");
        REQUIRE(hover["contents"]["value"].template get<std::string>().find("**") == std::string::npos);
    }
    {
        auto app = presentation::CreateApp();
        app.Initialize(nlohmann::json{
            {"capabilities",
             {{"textDocument", {{"hover", {{"contentFormat", nlohmann::json::array({"markdown"})}}}}}}}});
        app.DidOpen(
            nlohmann::json{{"textDocument", {{"uri", uri}, {"languageId", "dot"}, {"version", 1}, {"text", src}}}});
        auto hover = app.Hover(
            nlohmann::json{{"textDocument", {{"uri", uri}}}, {"position", {{"line", 0}, {"character", 2}}}});
        REQUIRE(hover.is_object());
        REQUIRE(hover["contents"]["kind"].template get<std::string>() == "markdown");
        REQUIRE(hover["contents"]["value"].template get<std::string>().find("**") != std::string::npos);
    }
}

TEST_CASE("formatter: honors trimTrailingWhitespace and insertFinalNewline", "[formatter]") {
    const std::string                       src = "digraph G {\n// hello   \nA -> B\n}";
    domain::value_object::FormattingOptions opts;
    opts.trimTrailingWhitespace = true;
    opts.insertFinalNewline     = false;
    auto result                 = infrastructure::formatter::DotFormatter::Format(src, opts);
    REQUIRE_FALSE(result.empty());
    REQUIRE(result.find("hello   ") == std::string::npos);
    REQUIRE(result.find("hello") != std::string::npos);
    REQUIRE(result.back() != '\n');
}

TEST_CASE("formatting: applies request formatting options", "[formatting][lsp]") {
    auto app = presentation::CreateApp();
    const std::string uri = "file:///tmp/fmt.dot";
    app.DidOpen(nlohmann::json{
        {"textDocument",
         {{"uri", uri}, {"languageId", "dot"}, {"version", 1}, {"text", "digraph G {\n// hi   \nA -> B\n}\n"}}}});
    auto edits = app.Formatting(nlohmann::json{{"textDocument", {{"uri", uri}}},
                                               {"options",
                                                {{"tabSize", 2},
                                                 {"insertSpaces", true},
                                                 {"trimTrailingWhitespace", true},
                                                 {"insertFinalNewline", false},
                                                 {"trimFinalNewlines", true}}}});
    REQUIRE(edits.is_array());
    REQUIRE_FALSE(edits.empty());
    const auto text = edits[0]["newText"].template get<std::string>();
    REQUIRE(text.find("hi   ") == std::string::npos);
    REQUIRE(text.find("hi") != std::string::npos);
    REQUIRE_FALSE(text.empty());
    REQUIRE(text.back() != '\n');
}

TEST_CASE("settings: apply trim and final newline options", "[settings]") {
    auto app = presentation::CreateApp();
    app.ApplySettings(nlohmann::json{{"formatting", {{"insertFinalNewline", false}}}});
    app.DidOpen(nlohmann::json{
        {"textDocument",
         {{"uri", "file:///tmp/set2.dot"}, {"languageId", "dot"}, {"version", 1}, {"text", "digraph G { A -> B }"}}}});
    auto edits
        = app.WillSaveWaitUntil(nlohmann::json{{"textDocument", {{"uri", "file:///tmp/set2.dot"}}}, {"reason", 1}});
    REQUIRE(edits.is_array());
    REQUIRE_FALSE(edits.empty());
    const auto text = edits[0]["newText"].template get<std::string>();
    REQUIRE_FALSE(text.empty());
    REQUIRE(text.back() != '\n');
}

TEST_CASE("workspace: indexes workspace folder files and handles file events", "[workspace][index]") {
    namespace fs        = std::filesystem;
    const auto      dir = fs::temp_directory_path() / "dot-ls-test-workspace-index";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    {
        std::ofstream out(dir / "a.dot");
        out << "digraph A {\n  X\n  Y\n}\n";
    }
    {
        std::ofstream out(dir / "b.dot");
        out << "digraph B {\n  X\n  Z\n}\n";
    }
    const std::string dirUri = infrastructure::common::PathToFileUri(dir);
    const std::string aUri   = infrastructure::common::PathToFileUri((dir / "a.dot").lexically_normal());
    const std::string bUri   = infrastructure::common::PathToFileUri((dir / "b.dot").lexically_normal());

    auto app = presentation::CreateApp();
    app.Initialize(nlohmann::json{{"capabilities", nlohmann::json::object()},
                                  {"workspaceFolders", nlohmann::json::array({{{"uri", dirUri}, {"name", "ws"}}})}});

    auto countName = [](const nlohmann::json &syms, const std::string &name) {
        int n = 0;
        for (const auto &s : syms) {
            if (s.contains("name") && s["name"].is_string() && s["name"].template get<std::string>() == name)
                ++n;
        }
        return n;
    };
    auto symsX = app.WorkspaceSymbol(nlohmann::json{{"query", "X"}});
    REQUIRE(countName(symsX, "X") >= 2);

    auto wsDiags = app.WorkspaceDiagnostic(nlohmann::json{{"previousResultIds", nlohmann::json::array()}});
    REQUIRE(wsDiags["items"].is_array());
    REQUIRE(wsDiags["items"].size() >= 2);

    // 打开 b.dot 后，跨文档 references 应包含磁盘上的 a.dot
    app.DidOpen(nlohmann::json{
        {"textDocument",
         {{"uri", bUri}, {"languageId", "dot"}, {"version", 1}, {"text", "digraph B {\n  X\n  Z\n}\n"}}}});
    auto refs   = app.References(nlohmann::json{{"textDocument", {{"uri", bUri}}},
                                                {"position", {{"line", 1}, {"character", 2}}},
                                                {"context", {{"includeDeclaration", true}}}});
    bool foundA = false;
    for (const auto &loc : refs) {
        if (loc["uri"].template get<std::string>() == aUri)
            foundA = true;
    }
    REQUIRE(foundA);
    app.DidClose(nlohmann::json{{"textDocument", {{"uri", bUri}}}});
    // 关闭后仍应从磁盘索引到 b.dot
    REQUIRE(countName(app.WorkspaceSymbol(nlohmann::json{{"query", "X"}}), "X") >= 2);

    // watched files 更新 a.dot 内容后索引同步
    {
        std::ofstream out(dir / "a.dot", std::ios::trunc);
        out << "digraph A {\n  Q\n  Y\n}\n";
    }
    app.DidChangeWatchedFiles(nlohmann::json{{"changes", nlohmann::json::array({{{"uri", aUri}, {"type", 2}}})}});
    REQUIRE(countName(app.WorkspaceSymbol(nlohmann::json{{"query", "Q"}}), "Q") == 1);
    REQUIRE(countName(app.WorkspaceSymbol(nlohmann::json{{"query", "X"}}), "X") == 1);

    // didCreateFiles / didDeleteFiles 更新索引
    {
        std::ofstream out(dir / "c.dot");
        out << "digraph C {\n  NEWNODE\n}\n";
    }
    const std::string cUri = infrastructure::common::PathToFileUri((dir / "c.dot").lexically_normal());
    app.DidCreateFiles(nlohmann::json{{"files", nlohmann::json::array({{{"uri", cUri}}})}});
    REQUIRE(countName(app.WorkspaceSymbol(nlohmann::json{{"query", "NEWNODE"}}), "NEWNODE") == 1);
    fs::remove(dir / "c.dot", ec);
    app.DidDeleteFiles(nlohmann::json{{"files", nlohmann::json::array({{{"uri", cUri}}})}});
    REQUIRE(app.WorkspaceSymbol(nlohmann::json{{"query", "NEWNODE"}}).empty());

    fs::remove_all(dir, ec);
}

TEST_CASE("workspace: didChangeWorkspaceFolders adds and removes folders", "[workspace][folders]") {
    namespace fs        = std::filesystem;
    const auto      dir = fs::temp_directory_path() / "dot-ls-test-workspace-folders";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    {
        std::ofstream out(dir / "f.dot");
        out << "digraph F {\n  FOLDER_NODE\n}\n";
    }
    const std::string dirUri = infrastructure::common::PathToFileUri(dir);
    auto app = presentation::CreateApp();
    app.Initialize(nlohmann::json{{"capabilities", nlohmann::json::object()}});
    REQUIRE(app.WorkspaceSymbol(nlohmann::json{{"query", "FOLDER_NODE"}}).empty());

    app.DidChangeWorkspaceFolders(
        nlohmann::json{{"event",
                        {{"added", nlohmann::json::array({{{"uri", dirUri}, {"name", "ws"}}})},
                         {"removed", nlohmann::json::array()}}}});
    REQUIRE_FALSE(app.WorkspaceSymbol(nlohmann::json{{"query", "FOLDER_NODE"}}).empty());

    app.DidChangeWorkspaceFolders(
        nlohmann::json{{"event",
                        {{"added", nlohmann::json::array()},
                         {"removed", nlohmann::json::array({{{"uri", dirUri}, {"name", "ws"}}})}}}});
    REQUIRE(app.WorkspaceSymbol(nlohmann::json{{"query", "FOLDER_NODE"}}).empty());

    fs::remove_all(dir, ec);
}

TEST_CASE("client capabilities: decode workspaceFolders support", "[lsp][capability]") {
    lsp::ClientCapabilities caps;
    caps.Decode(nlohmann::json{{"workspace", {{"workspaceFolders", true}}}});
    REQUIRE(caps.workspaceFoldersSupport);
}

TEST_CASE("diagnostics: push notification includes document version", "[diagnostic][lsp]") {
    auto app = presentation::CreateApp();
    app.DidOpen(nlohmann::json{
        {"textDocument",
         {{"uri", "file:///tmp/ver.dot"}, {"languageId", "dot"}, {"version", 7}, {"text", "digraph G { A -- B }"}}}});
    auto diag = app.Diagnose(nlohmann::json{{"textDocument", {{"uri", "file:///tmp/ver.dot"}}}});
    REQUIRE(diag.is_object());
    REQUIRE(diag["version"].template get<std::int64_t>() == 7);
}

TEST_CASE("diagnostic: encodes optional fields", "[diagnostic]") {
    lsp::Diagnostic d;
    d.range.start.line     = 0;
    d.range.end.line       = 1;
    d.severity             = lsp::DiagnosticSeverity::Error;
    d.source               = "dot-ls";
    d.message              = "boom";
    d.code                 = "E001";
    d.codeDescription.href = "https://example.com/E001";
    d.tags                 = {lsp::DiagnosticTag::Unnecessary, lsp::DiagnosticTag::Deprecated};
    lsp::DiagnosticRelatedInformation rel;
    rel.location.uri   = "file:///tmp/a.dot";
    rel.location.range = d.range;
    rel.message        = "related";
    d.relatedInformation.push_back(rel);
    d.data = "payload";
    auto j = d.Encode();
    REQUIRE(j["code"].template get<std::string>() == "E001");
    REQUIRE(j["codeDescription"]["href"].template get<std::string>() == "https://example.com/E001");
    REQUIRE(j["tags"].size() == 2);
    REQUIRE(j["tags"][0].template get<int>() == static_cast<int>(lsp::DiagnosticTag::Unnecessary));
    REQUIRE(j["relatedInformation"].size() == 1);
    REQUIRE(j["relatedInformation"][0]["message"].template get<std::string>() == "related");
    REQUIRE(j["data"].template get<std::string>() == "payload");
}

TEST_CASE("client capabilities: decode pull diagnostics and applyEdit", "[lsp][capability]") {
    lsp::ClientCapabilities caps;
    caps.Decode(nlohmann::json{{"textDocument", {{"diagnostic", nlohmann::json::object()}}},
                               {"workspace", {{"applyEdit", true}}}});
    REQUIRE(caps.pullDiagnosticsSupport);
    REQUIRE(caps.applyEditSupport);
}

TEST_CASE("willSave: notification handler accepts params", "[willSave][3.16]") {
    auto app = presentation::CreateApp();
    auto result = app.WillSave(nlohmann::json{{"textDocument", {{"uri", "file:///tmp/ws.dot"}}}, {"reason", 1}});
    REQUIRE(result.is_object());
}

TEST_CASE("workspace symbol resolve: fills missing location range from data", "[workspace][symbol]") {
    auto app = presentation::CreateApp();
    auto             resolved = app.WorkspaceSymbolResolve(nlohmann::json{
                    {"name", "X"},
                    {"kind", 13},
                    {"location", {{"uri", "file:///tmp/a.dot"}}},
                    {"data", {{"range", {{"start", {{"line", 0}, {"character", 0}}}, {"end", {{"line", 0}, {"character", 1}}}}}}}});
    REQUIRE(resolved["location"].contains("range"));
    REQUIRE(resolved["location"]["range"]["start"]["line"].template get<int>() == 0);
}

TEST_CASE("client capabilities: decode completion snippet support", "[lsp][capability]") {
    lsp::ClientCapabilities caps;
    caps.Decode(nlohmann::json{{"textDocument", {{"completion", {{"completionItem", {{"snippetSupport", true}}}}}}}});
    REQUIRE(caps.completionSnippetSupport);
}

TEST_CASE("completion: downgrades snippets when client does not support them", "[completion][lsp]") {
    auto app = presentation::CreateApp();
    app.Initialize(nlohmann::json{
        {"capabilities", {{"textDocument", {{"completion", {{"completionItem", {{"snippetSupport", false}}}}}}}}}});
    auto list = app.Completion(nlohmann::json{{"textDocument", {{"uri", "file:///tmp/c.dot"}}},
                                              {"position", {{"line", 0}, {"character", 0}}}});
    REQUIRE(list["items"].is_array());
    REQUIRE_FALSE(list["items"].empty());
    bool foundSubgraph = false;
    for (const auto &item : list["items"]) {
        if (item.contains("insertTextFormat"))
            REQUIRE(item["insertTextFormat"].template get<int>() != static_cast<int>(lsp::InsertTextFormat::Snippet));
        if (item["label"].template get<std::string>() == "subgraph") {
            foundSubgraph = true;
            if (item.contains("insertText"))
                REQUIRE(item["insertText"].template get<std::string>().find("${") == std::string::npos);
        }
    }
    REQUIRE(foundSubgraph);
}

TEST_CASE("completion: keeps snippets when client supports them", "[completion][lsp]") {
    auto app = presentation::CreateApp();
    app.Initialize(nlohmann::json{
        {"capabilities", {{"textDocument", {{"completion", {{"completionItem", {{"snippetSupport", true}}}}}}}}}});
    auto list = app.Completion(nlohmann::json{{"textDocument", {{"uri", "file:///tmp/c.dot"}}},
                                              {"position", {{"line", 0}, {"character", 0}}}});
    REQUIRE(list["items"].is_array());
    bool foundSnippet = false;
    for (const auto &item : list["items"]) {
        if (item.contains("insertTextFormat")
            && item["insertTextFormat"].template get<int>() == static_cast<int>(lsp::InsertTextFormat::Snippet))
            foundSnippet = true;
    }
    REQUIRE(foundSnippet);
}

TEST_CASE("signature help: decodes context", "[signatureHelp][lsp]") {
    lsp::SignatureHelpParams params;
    params.Decode(nlohmann::json{{"textDocument", {{"uri", "file:///tmp/a.dot"}}},
                                 {"position", {{"line", 1}, {"character", 2}}},
                                 {"context",
                                  {{"triggerKind", 2},
                                   {"triggerCharacter", "="},
                                   {"isRetrigger", true},
                                   {"activeSignatureHelp", nlohmann::json::object()}}}});
    REQUIRE(params.textDocument.uri == "file:///tmp/a.dot");
    REQUIRE(params.position.line == 1);
    REQUIRE(params.context.triggerKind == 2);
    REQUIRE(params.context.triggerCharacter == "=");
    REQUIRE(params.context.isRetrigger);
    REQUIRE(params.context.activeSignatureHelp.is_object());
}

TEST_CASE("completion item: encodes extended fields", "[completion]") {
    lsp::CompletionItem item;
    item.label         = "label";
    item.kind          = lsp::CompletionItemKind::Property;
    item.detail        = "detail";
    item.documentation = "doc";
    item.tags          = {lsp::CompletionItemTag::Deprecated};
    item.deprecated    = true;
    item.preselect     = true;
    item.sortText      = "s";
    item.filterText    = "f";
    lsp::CompletionItemLabelDetails ld;
    ld.detail                      = "ld";
    ld.description                 = "desc";
    item.labelDetails              = ld;
    item.insertText                = "ins";
    item.insertTextFormat          = lsp::InsertTextFormat::PlainText;
    item.textEdit.range.start.line = 0;
    item.textEdit.range.end.line   = 1;
    item.textEdit.newText          = "rep";
    lsp::TextEdit add;
    add.newText = "add";
    item.additionalTextEdits.push_back(add);
    item.commitCharacters = {";"};
    lsp::Command cmd;
    cmd.title     = "t";
    cmd.command   = "c";
    cmd.arguments = {nlohmann::json("arg")};
    item.command  = cmd;
    item.data     = std::any(nlohmann::json{{"k", 1}});

    auto j = item.Encode();
    REQUIRE(j["tags"].size() == 1);
    REQUIRE(j["deprecated"].template get<bool>());
    REQUIRE(j["preselect"].template get<bool>());
    REQUIRE(j["sortText"].template get<std::string>() == "s");
    REQUIRE(j["filterText"].template get<std::string>() == "f");
    REQUIRE(j["labelDetails"]["detail"].template get<std::string>() == "ld");
    REQUIRE(j["labelDetails"]["description"].template get<std::string>() == "desc");
    REQUIRE(j["textEdit"]["newText"].template get<std::string>() == "rep");
    REQUIRE(j["additionalTextEdits"].size() == 1);
    REQUIRE(j["commitCharacters"].size() == 1);
    REQUIRE(j["command"]["title"].template get<std::string>() == "t");
    REQUIRE(j["command"]["arguments"].size() == 1);
    REQUIRE(j["data"]["k"].template get<int>() == 1);
}

TEST_CASE("workspace file operations: willCreateFiles / willDeleteFiles decode params", "[workspace][files]") {
    auto app = presentation::CreateApp();
    auto             created
        = app.WillCreateFiles(nlohmann::json{{"files", nlohmann::json::array({{{"uri", "file:///tmp/new.dot"}}})}});
    REQUIRE(created.is_null());
    auto deleted
        = app.WillDeleteFiles(nlohmann::json{{"files", nlohmann::json::array({{{"uri", "file:///tmp/old.dot"}}})}});
    REQUIRE(deleted.is_null());
}

TEST_CASE("client capabilities: decode codeActionLiteralSupport", "[lsp][capability]") {
    lsp::ClientCapabilities caps;
    caps.Decode(
        nlohmann::json{{"textDocument", {{"codeAction", {{"codeActionLiteralSupport", nlohmann::json::object()}}}}}});
    REQUIRE(caps.codeActionLiteralSupport);
}

TEST_CASE("code action: falls back to commands for legacy clients", "[codeAction][lsp]") {
    auto app = presentation::CreateApp();
    app.Initialize(nlohmann::json{{"capabilities", nlohmann::json::object()}});
    app.DidOpen(nlohmann::json{{"textDocument",
                                {{"uri", "file:///tmp/ca-legacy.dot"},
                                 {"languageId", "dot"},
                                 {"version", 1},
                                 {"text", "digraph G { A -- B }"}}}});
    auto actions = app.CodeAction(nlohmann::json{
        {"textDocument", {{"uri", "file:///tmp/ca-legacy.dot"}}},
        {"range", {{"start", {{"line", 0}, {"character", 0}}}, {"end", {{"line", 0}, {"character", 20}}}}},
        {"context", {{"diagnostics", nlohmann::json::array()}}}});
    REQUIRE(actions.is_array());
    REQUIRE_FALSE(actions.empty());
    for (const auto &a : actions) {
        REQUIRE(a.contains("title"));
        REQUIRE(a["command"].template get<std::string>() == "dot-ls.applyEdit");
        REQUIRE(a.contains("arguments"));
        REQUIRE(a["arguments"].size() == 1);
        REQUIRE(a["arguments"][0].contains("changes"));
    }
}

TEST_CASE("code action: returns literals when client supports them", "[codeAction][lsp]") {
    auto app = presentation::CreateApp();
    app.Initialize(nlohmann::json{
        {"capabilities",
         {{"textDocument", {{"codeAction", {{"codeActionLiteralSupport", nlohmann::json::object()}}}}}}}});
    app.DidOpen(nlohmann::json{{"textDocument",
                                {{"uri", "file:///tmp/ca-lit.dot"},
                                 {"languageId", "dot"},
                                 {"version", 1},
                                 {"text", "digraph G { A -- B }"}}}});
    auto actions = app.CodeAction(nlohmann::json{
        {"textDocument", {{"uri", "file:///tmp/ca-lit.dot"}}},
        {"range", {{"start", {{"line", 0}, {"character", 0}}}, {"end", {{"line", 0}, {"character", 20}}}}},
        {"context", {{"diagnostics", nlohmann::json::array()}}}});
    REQUIRE(actions.is_array());
    REQUIRE_FALSE(actions.empty());
    for (const auto &a : actions) {
        REQUIRE(a.contains("kind"));
        REQUIRE(a.contains("edit"));
        REQUIRE_FALSE(a.contains("command"));
    }
}

TEST_CASE("executeCommand: dot-ls.applyEdit returns workspace edit payload", "[executeCommand][lsp]") {
    auto app = presentation::CreateApp();
    auto             result = app.ExecuteCommand(
        nlohmann::json{{"command", "dot-ls.applyEdit"},
                                   {"arguments", nlohmann::json::array({nlohmann::json{{"changes", nlohmann::json::object()}}})}});
    REQUIRE(result.is_object());
    REQUIRE(result.contains("edit"));
    REQUIRE(result["edit"].contains("changes"));
}

TEST_CASE("lifecycle: advertise completion labelDetailsSupport", "[lsp][capability]") {
    application::service::Lifecycle lifecycle;
    lsp::InitializeParams           params;
    auto                            result   = lifecycle.Initialize(params);
    auto                            capsJson = result.capabilities.Encode();
    REQUIRE(result.capabilities.completionProvider.labelDetailsSupport);
    REQUIRE(capsJson["completionProvider"]["completionItem"]["labelDetailsSupport"].template get<bool>());
}

TEST_CASE("workspace/willDeleteFiles removes image attributes referencing deleted file", "[workspace][deleteFiles]") {
    auto app = presentation::CreateApp();
    const std::string uri = "file:///tmp/proj/a.dot";
    app.DidOpen(nlohmann::json{{"textDocument",
                                {{"uri", uri},
                                 {"languageId", "dot"},
                                 {"version", 1},
                                 {"text",
                                  "digraph G {\n"
                                  "  A [shape=box, image=\"img/pic.png\"]\n"
                                  "  B [image=\"img/pic.png\", shape=ellipse]\n"
                                  "  C [image=\"img/other.png\"]\n"
                                  "  D [URL=\"img/pic.png\"]\n"
                                  "}\n"}}}});
    auto edit = app.WillDeleteFiles(
        nlohmann::json{{"files", nlohmann::json::array({{{"uri", "file:///tmp/proj/img/pic.png"}}})}});
    REQUIRE(edit.is_object());
    REQUIRE(edit.contains("changes"));
    REQUIRE(edit["changes"].contains(uri));
    const auto &edits = edit["changes"][uri];
    REQUIRE(edits.size() == 2);
    for (const auto &e : edits)
        REQUIRE(e["newText"].template get<std::string>().empty());
}

TEST_CASE("client capabilities: decode workspace symbol resolveSupport", "[lsp][capability]") {
    lsp::ClientCapabilities caps;
    caps.Decode(nlohmann::json{
        {"workspace", {{"symbol", {{"resolveSupport", {{"properties", nlohmann::json::array({"location"})}}}}}}}});
    REQUIRE(caps.workspaceSymbolResolveLocationSupport);
}

TEST_CASE("workspace symbol: lazily resolves location when supported", "[workspace][symbol][lsp]") {
    auto app = presentation::CreateApp();
    app.Initialize(nlohmann::json{
        {"capabilities",
         {{"workspace", {{"symbol", {{"resolveSupport", {{"properties", nlohmann::json::array({"location"})}}}}}}}}}});
    app.DidOpen(nlohmann::json{{"textDocument",
                                {{"uri", "file:///tmp/wsym.dot"},
                                 {"languageId", "dot"},
                                 {"version", 1},
                                 {"text", "digraph G {\n  A\n  B\n}\n"}}}});
    auto syms = app.WorkspaceSymbol(nlohmann::json{{"query", "A"}});
    REQUIRE(syms.is_array());
    REQUIRE_FALSE(syms.empty());
    bool found = false;
    for (const auto &s : syms) {
        if (s["name"].template get<std::string>() != "A")
            continue;
        found = true;
        REQUIRE_FALSE(s["location"].contains("range"));
        REQUIRE(s["data"].contains("range"));
        auto resolved = app.WorkspaceSymbolResolve(s);
        REQUIRE(resolved["location"].contains("range"));
    }
    REQUIRE(found);
}

TEST_CASE("call hierarchy: incoming calls aggregate across workspace documents", "[callHierarchy][workspace]") {
    auto app = presentation::CreateApp();
    const std::string uriA = "file:///tmp/ch-a.dot";
    const std::string uriB = "file:///tmp/ch-b.dot";
    app.DidOpen(nlohmann::json{
        {"textDocument", {{"uri", uriA}, {"languageId", "dot"}, {"version", 1}, {"text", "digraph A { A -> B }"}}}});
    app.DidOpen(nlohmann::json{
        {"textDocument", {{"uri", uriB}, {"languageId", "dot"}, {"version", 1}, {"text", "digraph B { C -> B }"}}}});
    auto prepared = app.PrepareCallHierarchy(
        nlohmann::json{{"textDocument", {{"uri", uriA}}}, {"position", {{"line", 0}, {"character", 17}}}});
    REQUIRE(prepared.is_array());
    REQUIRE_FALSE(prepared.empty());
    auto incoming = app.CallHierarchyIncomingCalls(nlohmann::json{{"item", prepared[0]}});
    REQUIRE(incoming.is_array());
    REQUIRE(incoming.size() == 2);
    std::set<std::string> callers;
    for (const auto &c : incoming)
        callers.insert(c["from"]["name"].template get<std::string>());
    REQUIRE(callers.contains("A"));
    REQUIRE(callers.contains("C"));
}

TEST_CASE("workspace: rootPath fallback indexes files", "[workspace][index]") {
    namespace fs        = std::filesystem;
    const auto      dir = fs::temp_directory_path() / "dot-ls-test-rootpath";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    {
        std::ofstream out(dir / "root.dot");
        out << "digraph R {\n  ROOT_NODE\n}\n";
    }
    auto app = presentation::CreateApp();
    app.Initialize(nlohmann::json{{"capabilities", nlohmann::json::object()}, {"rootPath", dir.string()}});
    bool found = false;
    for (const auto &s : app.WorkspaceSymbol(nlohmann::json{{"query", "ROOT_NODE"}})) {
        if (s["name"].template get<std::string>() == "ROOT_NODE")
            found = true;
    }
    REQUIRE(found);
    fs::remove_all(dir, ec);
}

TEST_CASE("call hierarchy: outgoing calls aggregate across workspace documents", "[callHierarchy][workspace]") {
    auto app = presentation::CreateApp();
    const std::string uriA = "file:///tmp/cho-a.dot";
    const std::string uriB = "file:///tmp/cho-b.dot";
    app.DidOpen(nlohmann::json{
        {"textDocument", {{"uri", uriA}, {"languageId", "dot"}, {"version", 1}, {"text", "digraph A { A -> B }"}}}});
    app.DidOpen(nlohmann::json{
        {"textDocument", {{"uri", uriB}, {"languageId", "dot"}, {"version", 1}, {"text", "digraph B { B -> C }"}}}});
    auto prepared = app.PrepareCallHierarchy(
        nlohmann::json{{"textDocument", {{"uri", uriA}}}, {"position", {{"line", 0}, {"character", 17}}}});
    REQUIRE(prepared.is_array());
    REQUIRE_FALSE(prepared.empty());
    auto outgoing = app.CallHierarchyOutgoingCalls(nlohmann::json{{"item", prepared[0]}});
    REQUIRE(outgoing.is_array());
    REQUIRE(outgoing.size() == 1);
    REQUIRE(outgoing[0]["to"]["name"].template get<std::string>() == "C");
    // 跨文档 outgoing 的 fromRanges 应与原 item 文档坐标一致
    REQUIRE(outgoing[0]["fromRanges"].is_array());
    REQUIRE(outgoing[0]["fromRanges"][0]["start"]["character"].template get<std::uint64_t>()
            == prepared[0]["selectionRange"]["start"]["character"].template get<std::uint64_t>());
}

TEST_CASE("workspace: incremental folder updates preserve other folders", "[workspace][folders]") {
    namespace fs         = std::filesystem;
    const auto      dir1 = fs::temp_directory_path() / "dot-ls-test-folders-1";
    const auto      dir2 = fs::temp_directory_path() / "dot-ls-test-folders-2";
    std::error_code ec;
    fs::remove_all(dir1, ec);
    fs::remove_all(dir2, ec);
    fs::create_directories(dir1, ec);
    fs::create_directories(dir2, ec);
    {
        std::ofstream out(dir1 / "one.dot");
        out << "digraph One {\n  ONE_NODE\n}\n";
    }
    {
        std::ofstream out(dir2 / "two.dot");
        out << "digraph Two {\n  TWO_NODE\n}\n";
    }
    const std::string uri1 = infrastructure::common::PathToFileUri(dir1);
    const std::string uri2 = infrastructure::common::PathToFileUri(dir2);
    auto app = presentation::CreateApp();
    app.Initialize(nlohmann::json{{"capabilities", nlohmann::json::object()},
                                  {"workspaceFolders", nlohmann::json::array({{{"uri", uri1}, {"name", "one"}}})}});
    auto hasName = [&](const std::string &name) {
        for (const auto &s : app.WorkspaceSymbol(nlohmann::json{{"query", name}}))
            if (s["name"].template get<std::string>() == name)
                return true;
        return false;
    };
    REQUIRE(hasName("ONE_NODE"));
    REQUIRE_FALSE(hasName("TWO_NODE"));

    app.DidChangeWorkspaceFolders(nlohmann::json{{"event",
                                                  {{"added", nlohmann::json::array({{{"uri", uri2}, {"name", "two"}}})},
                                                   {"removed", nlohmann::json::array()}}}});
    REQUIRE(hasName("ONE_NODE"));
    REQUIRE(hasName("TWO_NODE"));

    app.DidChangeWorkspaceFolders(
        nlohmann::json{{"event",
                        {{"added", nlohmann::json::array()},
                         {"removed", nlohmann::json::array({{{"uri", uri1}, {"name", "one"}}})}}}});
    REQUIRE_FALSE(hasName("ONE_NODE"));
    REQUIRE(hasName("TWO_NODE"));

    fs::remove_all(dir1, ec);
    fs::remove_all(dir2, ec);
}

TEST_CASE("completion item: encodes textEditText and insertTextMode", "[completion]") {
    lsp::CompletionItem item;
    item.label          = "label";
    item.textEditText   = "tt";
    item.insertTextMode = lsp::InsertTextMode::adjustIndentation;
    auto j              = item.Encode();
    REQUIRE(j["textEditText"].template get<std::string>() == "tt");
    REQUIRE(j["insertTextMode"].template get<int>() == static_cast<int>(lsp::InsertTextMode::adjustIndentation));
}

TEST_CASE("completion list: encodes itemDefaults", "[completion]") {
    lsp::CompletionList list;
    lsp::ItemDefault    def;
    def.commitCharacters     = {";"};
    def.editRange.start.line = 0;
    def.editRange.end.line   = 1;
    def.insertTextFormat     = lsp::InsertTextFormat::PlainText;
    def.insertTextMode       = lsp::InsertTextMode::asIs;
    list.itemDefaults        = def;
    list.items.emplace_back();
    list.items.back().label = "x";
    auto j                  = list.Encode();
    REQUIRE(j.contains("itemDefaults"));
    REQUIRE(j["itemDefaults"]["commitCharacters"].size() == 1);
    REQUIRE(j["itemDefaults"]["editRange"].is_object());
    REQUIRE(j["itemDefaults"]["insertTextFormat"].template get<int>()
            == static_cast<int>(lsp::InsertTextFormat::PlainText));
}

TEST_CASE("workspace/willDeleteFiles removes image links under deleted directory", "[workspace][deleteFiles]") {
    namespace fs        = std::filesystem;
    const auto      dir = fs::temp_directory_path() / "dot-ls-test-delete-dir";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir / "img", ec);
    {
        std::ofstream out(dir / "img" / "pic.png");
        out << "x";
    }
    const std::string docUri    = infrastructure::common::PathToFileUri((dir / "a.dot").lexically_normal());
    const std::string imgDirUri = infrastructure::common::PathToFileUri((dir / "img").lexically_normal());
    auto app = presentation::CreateApp();
    app.DidOpen(nlohmann::json{{"textDocument",
                                {{"uri", docUri},
                                 {"languageId", "dot"},
                                 {"version", 1},
                                 {"text", "digraph G {\n  A [image=\"img/pic.png\"]\n}\n"}}}});
    auto edit = app.WillDeleteFiles(nlohmann::json{{"files", nlohmann::json::array({{{"uri", imgDirUri}}})}});
    REQUIRE(edit.is_object());
    REQUIRE(edit["changes"].contains(docUri));
    REQUIRE(edit["changes"][docUri].size() == 1);
    fs::remove_all(dir, ec);
}

TEST_CASE("workspace: refresh detects changed file content", "[workspace][index]") {
    namespace fs        = std::filesystem;
    const auto      dir = fs::temp_directory_path() / "dot-ls-test-refresh-cache";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    {
        std::ofstream out(dir / "cache.dot");
        out << "digraph C {\n  OLD_NODE\n}\n";
    }
    const std::string dirUri = infrastructure::common::PathToFileUri(dir);
    auto app = presentation::CreateApp();
    app.Initialize(nlohmann::json{{"capabilities", nlohmann::json::object()},
                                  {"workspaceFolders", nlohmann::json::array({{{"uri", dirUri}, {"name", "ws"}}})}});
    auto hasName = [&](const std::string &name) {
        for (const auto &s : app.WorkspaceSymbol(nlohmann::json{{"query", name}}))
            if (s["name"].template get<std::string>() == name)
                return true;
        return false;
    };
    REQUIRE(hasName("OLD_NODE"));
    {
        std::ofstream out(dir / "cache.dot", std::ios::trunc);
        out << "digraph C {\n  NEW_NODE_LONGER\n}\n";
    }
    app.SetWorkspaceFolders(nlohmann::json::array({{{"uri", dirUri}, {"name", "ws"}}}));
    REQUIRE_FALSE(hasName("OLD_NODE"));
    REQUIRE(hasName("NEW_NODE_LONGER"));
    fs::remove_all(dir, ec);
}

TEST_CASE("semantic tokens: range filters tokens before start column", "[semanticTokens]") {
    auto       language = MakeLanguage();
    lsp::Range range;
    range.start.line      = 0;
    range.start.character = 12;
    range.end.line        = 0;
    range.end.character   = 20;
    auto tokens           = language.SemanticTokensRange("digraph G { A -> B }", range);
    REQUIRE_FALSE(tokens.data.empty());
    REQUIRE(tokens.data[1] >= 12);  // 首个 token 的字符偏移应不小于 range 起点
}

TEST_CASE("initialize params: decode optional clientInfo version and workspace folder fields", "[lsp][decode]") {
    lsp::InitializeParams params;
    params.Decode(nlohmann::json{{"clientInfo", {{"name", "client"}}},
                                 {"workspaceFolders", nlohmann::json::array({{{"uri", "file:///tmp/a"}}})}});
    REQUIRE(params.clientInfo.name == "client");
    REQUIRE(params.clientInfo.version.empty());
    REQUIRE(params.workspaceFolders.size() == 1);
    REQUIRE(params.workspaceFolders[0].uri == "file:///tmp/a");
    REQUIRE(params.workspaceFolders[0].name.empty());
}

TEST_CASE("client capabilities: decode 3.18 inlineCompletion / textDocumentContent", "[lsp][capability][3.18]") {
    lsp::ClientCapabilities caps;
    caps.Decode(nlohmann::json{{"textDocument", {{"inlineCompletion", {{"dynamicRegistration", true}}}}},
                               {"workspace", {{"textDocumentContent", {{"dynamicRegistration", true}}}}}});
    REQUIRE(caps.inlineCompletionSupport);
    REQUIRE(caps.inlineCompletionDynamicRegistration);
    REQUIRE(caps.textDocumentContentSupport);
    REQUIRE(caps.textDocumentContentDynamicRegistration);
}

TEST_CASE("textDocumentContent: respects supported uri schemes", "[lsp][content][3.18]") {
    auto app = presentation::CreateApp();
    app.DidOpen(nlohmann::json{
        {"textDocument",
         {{"uri", "untitled:Untitled-1"}, {"languageId", "dot"}, {"version", 1}, {"text", "digraph G {}"}}}});
    auto untitled = app.TextDocumentContent(nlohmann::json{{"uri", "untitled:Untitled-1"}});
    REQUIRE_FALSE(untitled.is_null());
    REQUIRE(untitled["text"].template get<std::string>() == "digraph G {}");

    auto unsupported = app.TextDocumentContent(nlohmann::json{{"uri", "ftp://example.com/a.dot"}});
    REQUIRE(unsupported.is_null());
}

TEST_CASE("workspace symbol: query is case-insensitive", "[workspace][symbol]") {
    auto app = presentation::CreateApp();
    app.DidOpen(nlohmann::json{{"textDocument",
                                {{"uri", "file:///tmp/ws-case.dot"},
                                 {"languageId", "dot"},
                                 {"version", 1},
                                 {"text", "digraph G {\n  CAMEL_NODE\n}\n"}}}});
    auto syms  = app.WorkspaceSymbol(nlohmann::json{{"query", "camel_node"}});
    bool found = false;
    for (const auto &s : syms) {
        if (s["name"].template get<std::string>() == "CAMEL_NODE")
            found = true;
    }
    REQUIRE(found);
}

TEST_CASE("cancel registry: marks current and pending requests", "[cancel]") {
    infrastructure::common::BeginRequest("i:1");
    REQUIRE_FALSE(infrastructure::common::IsCanceled());
    infrastructure::common::CancelRequest("i:1");
    REQUIRE(infrastructure::common::IsCanceled());
    infrastructure::common::EndRequest();
    REQUIRE_FALSE(infrastructure::common::IsCanceled());

    // 取消先于请求开始到达
    infrastructure::common::CancelRequest("s:2");
    infrastructure::common::BeginRequest("s:2");
    REQUIRE(infrastructure::common::IsCanceled());
    infrastructure::common::EndRequest();
    REQUIRE_FALSE(infrastructure::common::IsCanceled());
}
