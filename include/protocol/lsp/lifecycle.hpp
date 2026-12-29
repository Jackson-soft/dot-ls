#pragma once

// lsp lifecycle 相关的数据结构

#include "protocol/lsp/basic.hpp"
#include "protocol/lsp/document.hpp"

#include <any>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace lsp {
struct SignatureHelpOptions : public WorkDoneProgressOptions {
    auto Encode() -> nlohmann::json override {
        nlohmann::json json;
        json["triggerCharacters"]   = triggerCharacters;
        json["retriggerCharacters"] = retriggerCharacters;
        return json;
    }

    std::vector<std::string> triggerCharacters;
    std::vector<std::string> retriggerCharacters;
};

struct DocumentOnTypeFormattingOptions : public Protocol {
    std::string              firstTriggerCharacter;
    std::vector<std::string> moreTriggerCharacter;
};

struct ExecuteCommandOptions : public Protocol {
    std::vector<std::string> commands;
};

struct SemanticTokensLegend : public Protocol {
    auto Encode() -> nlohmann::json override {
        return nlohmann::json{{"tokenTypes", tokenTypes}, {"tokenModifiers", tokenModifiers}};
    }

    std::vector<std::string> tokenTypes;
    std::vector<std::string> tokenModifiers;
};

struct SemanticTokensOptions : public WorkDoneProgressOptions {
    auto Encode() -> nlohmann::json override {
        nlohmann::json json;
        json["legend"] = legend.Encode();
        json["range"]  = range;
        if (full) {
            if (fullDelta)
                json["full"] = nlohmann::json{{"delta", true}};
            else
                json["full"] = true;
        } else {
            json["full"] = false;
        }
        return json;
    }

    SemanticTokensLegend legend;
    bool                 range     = false;
    bool                 full      = false;
    bool                 fullDelta = false;
};

struct DiagnosticOptions : public WorkDoneProgressOptions {
    auto Encode() -> nlohmann::json override {
        nlohmann::json json;
        if (!identifier.empty())
            json["identifier"] = identifier;
        json["interFileDependencies"] = interFileDependencies;
        json["workspaceDiagnostics"]  = workspaceDiagnostics;
        if (workDoneProgress)
            json["workDoneProgress"] = true;
        return json;
    }

    std::string identifier;
    bool        interFileDependencies = false;
    bool        workspaceDiagnostics  = false;
};

struct FileOperationPatternOptions : public Protocol {
    auto Encode() -> nlohmann::json override {
        nlohmann::json json;

        json["ignore"] = ignoreCase;

        return json;
    }

    bool ignoreCase{false};
};

struct FileOperationPattern : public Protocol {
    auto Encode() -> nlohmann::json override {
        nlohmann::json json;

        json["glob"]    = glob;
        json["matches"] = matches;
        json["options"] = options.Encode();

        return json;
    }

    /**
     * The glob pattern to match. Glob patterns can have the following syntax:
     * - `*` to match zero or more characters in a path segment
     * - `?` to match on one character in a path segment
     * - `**` to match any number of path segments, including none
     * - `{}` to group sub patterns into an OR expression.
     * - `[]` to declare a range of characters to match in a path segment
     *   (e.g., `example.[0-9]` to match on `example.0`, `example.1`, …)
     * - `[!...]` to negate a range of characters to match in a path segment
     *   (e.g., `example.[!0-9]` to match on `example.a`, `example.b`, but
     *   not `example.0`)
     */
    std::string                 glob;
    std::string                 matches{"file"};  // 'file' | 'folder'
    FileOperationPatternOptions options;
};

struct FileOperationFilter : public Protocol {
    auto Encode() -> nlohmann::json override {
        nlohmann::json json;

        json["pattern"] = pattern.Encode();
        json["scheme"]  = scheme;

        return json;
    }

    std::string          scheme;
    FileOperationPattern pattern;
};

struct FileOperationRegistrationOptions : public Protocol {
    auto Encode() -> nlohmann::json override {
        nlohmann::json json;

        auto output = nlohmann::json::array();

        for (auto &filter : filters) {
            output.push_back(filter.Encode());
        }

        json["filters"] = output;
        return json;
    }

    std::vector<FileOperationFilter> filters;
};

struct FileOperations : public Protocol {
    auto Encode() -> nlohmann::json override {
        nlohmann::json json;

        json["didCreate"]  = didCreate.Encode();
        json["willCreate"] = willCreate.Encode();
        json["didRename"]  = didRename.Encode();
        json["willRename"] = willRename.Encode();
        json["didDelete"]  = didDelete.Encode();
        json["willDelete"] = willDelete.Encode();

        return json;
    }

    FileOperationRegistrationOptions didCreate;
    FileOperationRegistrationOptions willCreate;
    FileOperationRegistrationOptions didRename;
    FileOperationRegistrationOptions willRename;
    FileOperationRegistrationOptions didDelete;
    FileOperationRegistrationOptions willDelete;
};

struct WorkspaceFoldersServerCapabilities : public Protocol {
    auto Encode() -> nlohmann::json override {
        nlohmann::json json;

        json["supported"]           = supported;
        json["changeNotifications"] = changeNotifications;

        return json;
    }

    bool supported           = false;
    bool changeNotifications = false;
};

struct Workspace : public Protocol {
    auto Encode() -> nlohmann::json override {
        nlohmann::json json;
        if (workspaceFolders.supported || workspaceFolders.changeNotifications)
            json["workspaceFolders"] = workspaceFolders.Encode();
        if (!fileOperations.willRename.filters.empty())
            json["fileOperations"] = fileOperations.Encode();
        return json;
    }

    WorkspaceFoldersServerCapabilities workspaceFolders;
    FileOperations                     fileOperations;
};

struct TextDocumentContentOptions : public Protocol {
    auto Encode() -> nlohmann::json override {
        return nlohmann::json{{"schemes", schemes}};
    }

    std::vector<std::string> schemes;
};

struct ServerCapabilities : public Protocol {
    auto Encode() -> nlohmann::json override {
        nlohmann::json json;
        json["positionEncoding"] = positionEncoding;
        json["textDocumentSync"] = textDocumentSync.Encode();

        json["completionProvider"] = completionProvider.Encode();

        if (hoverProvider)
            json["hoverProvider"] = true;
        if (declarationProvider)
            json["declarationProvider"] = true;
        if (definitionProvider)
            json["definitionProvider"] = true;
        if (typeDefinitionProvider)
            json["typeDefinitionProvider"] = true;
        if (implementationProvider)
            json["implementationProvider"] = true;
        if (documentHighlightProvider)
            json["documentHighlightProvider"] = true;
        if (referencesProvider)
            json["referencesProvider"] = true;
        if (documentFormattingProvider)
            json["documentFormattingProvider"] = true;
        if (documentRangeFormattingProvider) {
            if (documentRangeFormattingRangesSupport || documentRangeFormattingWorkDoneProgress) {
                nlohmann::json opts = nlohmann::json::object();
                if (documentRangeFormattingRangesSupport)
                    opts["rangesSupport"] = true;
                if (documentRangeFormattingWorkDoneProgress)
                    opts["workDoneProgress"] = true;
                json["documentRangeFormattingProvider"] = std::move(opts);
            } else {
                json["documentRangeFormattingProvider"] = true;
            }
        }
        if (documentSymbolProvider)
            json["documentSymbolProvider"] = true;
        if (renameProvider) {
            if (renamePrepareProvider)
                json["renameProvider"] = nlohmann::json{{"prepareProvider", true}};
            else
                json["renameProvider"] = true;
        }
        if (foldingRangeProvider)
            json["foldingRangeProvider"] = true;
        if (selectionRangeProvider)
            json["selectionRangeProvider"] = true;
        if (codeActionProvider) {
            if (codeActionKinds.empty()) {
                json["codeActionProvider"] = true;
            } else {
                nlohmann::json ca;
                ca["codeActionKinds"] = codeActionKinds;
                if (codeActionResolveProvider)
                    ca["resolveProvider"] = true;
                json["codeActionProvider"] = ca;
            }
        }
        if (workspaceSymbolProvider)
            json["workspaceSymbolProvider"] = nlohmann::json{{"resolveSupport", {{"properties", {"location"}}}}};

        if (inlineCompletionProvider) {
            if (inlineCompletionWorkDoneProgress)
                json["inlineCompletionProvider"] = nlohmann::json{{"workDoneProgress", true}};
            else
                json["inlineCompletionProvider"] = true;
        }

        if (codeLensProvider)
            json["codeLensProvider"] = nlohmann::json{{"resolveProvider", codeLensResolveProvider}};
        if (documentLinkProvider)
            json["documentLinkProvider"] = nlohmann::json{{"resolveProvider", documentLinkResolveProvider}};
        if (inlayHintProvider) {
            if (inlayHintResolveProvider)
                json["inlayHintProvider"] = nlohmann::json{{"resolveProvider", true}};
            else
                json["inlayHintProvider"] = true;
        }
        if (!documentOnTypeFormattingProvider.firstTriggerCharacter.empty()) {
            json["documentOnTypeFormattingProvider"] = nlohmann::json{
                {"firstTriggerCharacter", documentOnTypeFormattingProvider.firstTriggerCharacter},
                {"moreTriggerCharacter", documentOnTypeFormattingProvider.moreTriggerCharacter},
            };
        }
        if (!executeCommandProvider.commands.empty())
            json["executeCommandProvider"] = nlohmann::json{{"commands", executeCommandProvider.commands}};

        if (!semanticTokensProvider.legend.tokenTypes.empty()) {
            json["semanticTokensProvider"] = semanticTokensProvider.Encode();
        }

        if (!signatureHelpProvider.triggerCharacters.empty()) {
            json["signatureHelpProvider"] = signatureHelpProvider.Encode();
        }

        if (linkedEditingRangeProvider)
            json["linkedEditingRangeProvider"] = true;

        if (colorProvider)
            json["colorProvider"] = true;

        if (callHierarchyProvider)
            json["callHierarchyProvider"] = true;
        if (typeHierarchyProvider)
            json["typeHierarchyProvider"] = true;
        if (inlineValueProvider)
            json["inlineValueProvider"] = true;
        if (monikerProvider)
            json["monikerProvider"] = true;
        if (!diagnosticProvider.identifier.empty())
            json["diagnosticProvider"] = diagnosticProvider.Encode();

        {
            nlohmann::json ws = workspace.Encode();
            if (!textDocumentContent.schemes.empty())
                ws["textDocumentContent"] = textDocumentContent.Encode();
            if (!ws.empty())
                json["workspace"] = ws;
        }

        return json;
    }

    std::string                     positionEncoding{"utf-16"};  // utf-8, utf-16, utf-32
    TextDocumentSyncOptions         textDocumentSync;
    NotebookDocumentSyncOptions     notebookDocumentSync;
    CompletionOptions               completionProvider;
    bool                            hoverProvider = false;
    SignatureHelpOptions            signatureHelpProvider;
    bool                            declarationProvider       = false;
    bool                            definitionProvider        = false;
    bool                            typeDefinitionProvider    = false;
    bool                            implementationProvider    = false;
    bool                            referencesProvider        = false;
    bool                            documentHighlightProvider = false;
    bool                            documentSymbolProvider    = false;
    bool                            codeActionProvider        = false;
    bool                            codeActionResolveProvider = false;
    std::vector<std::string>        codeActionKinds;
    bool                            codeLensProvider                        = false;
    bool                            codeLensResolveProvider                 = false;
    bool                            documentLinkProvider                    = false;
    bool                            documentLinkResolveProvider             = false;
    bool                            colorProvider                           = false;
    bool                            documentFormattingProvider              = false;
    bool                            documentRangeFormattingProvider         = false;
    bool                            documentRangeFormattingRangesSupport    = false;
    bool                            documentRangeFormattingWorkDoneProgress = false;
    DocumentOnTypeFormattingOptions documentOnTypeFormattingProvider;
    bool                            renameProvider        = false;
    bool                            renamePrepareProvider = false;
    bool                            foldingRangeProvider  = false;
    ExecuteCommandOptions           executeCommandProvider;
    bool                            selectionRangeProvider     = false;
    bool                            linkedEditingRangeProvider = false;
    bool                            callHierarchyProvider      = false;
    SemanticTokensOptions           semanticTokensProvider;
    bool                            monikerProvider{false};
    bool                            typeHierarchyProvider    = false;
    bool                            inlineValueProvider      = false;
    bool                            inlayHintProvider        = false;
    bool                            inlayHintResolveProvider = false;
    DiagnosticOptions               diagnosticProvider;
    bool                            workspaceSymbolProvider          = false;
    bool                            inlineCompletionProvider         = false;
    bool                            inlineCompletionWorkDoneProgress = false;
    Workspace                       workspace;
    TextDocumentContentOptions      textDocumentContent;
    std::any                        experimental;
};

struct ClientCapabilities : public Protocol {
    void Decode(const nlohmann::json &json) override {
        // general.positionEncodings（LSP 3.17）
        if (json.contains("general") && json["general"].is_object()) {
            const auto &general = json["general"];
            if (general.contains("positionEncodings") && general["positionEncodings"].is_array()) {
                for (const auto &e : general["positionEncodings"]) {
                    if (e.is_string())
                        positionEncodings.push_back(e.template get<std::string>());
                }
            }
        }
        // window.workDoneProgress
        if (json.contains("window") && json["window"].is_object()) {
            const auto &win = json["window"];
            if (win.contains("workDoneProgress") && win["workDoneProgress"].is_boolean())
                windowWorkDoneProgress = win["workDoneProgress"].template get<bool>();
        }
        // textDocument.documentSymbol.hierarchicalDocumentSymbolSupport / textDocument.hover.contentFormat /
        // textDocument.diagnostic
        if (json.contains("textDocument") && json["textDocument"].is_object()) {
            const auto &td = json["textDocument"];
            if (td.contains("diagnostic") && td["diagnostic"].is_object())
                pullDiagnosticsSupport = true;
            if (td.contains("documentSymbol") && td["documentSymbol"].is_object()) {
                const auto &ds = td["documentSymbol"];
                if (ds.contains("hierarchicalDocumentSymbolSupport")
                    && ds["hierarchicalDocumentSymbolSupport"].is_boolean())
                    hierarchicalDocumentSymbolSupport = ds["hierarchicalDocumentSymbolSupport"].template get<bool>();
            }
            if (td.contains("hover") && td["hover"].is_object()) {
                const auto &h = td["hover"];
                if (h.contains("contentFormat") && h["contentFormat"].is_array()) {
                    for (const auto &fmt : h["contentFormat"]) {
                        if (fmt.is_string())
                            hoverContentFormats.push_back(fmt.template get<std::string>());
                    }
                }
            }
            if (td.contains("completion") && td["completion"].is_object()) {
                const auto &comp = td["completion"];
                if (comp.contains("completionItem") && comp["completionItem"].is_object()) {
                    const auto &ci = comp["completionItem"];
                    if (ci.contains("snippetSupport") && ci["snippetSupport"].is_boolean())
                        completionSnippetSupport = ci["snippetSupport"].template get<bool>();
                }
            }
            if (td.contains("codeAction") && td["codeAction"].is_object()) {
                const auto &ca = td["codeAction"];
                if (ca.contains("codeActionLiteralSupport") && ca["codeActionLiteralSupport"].is_object())
                    codeActionLiteralSupport = true;
            }
            if (td.contains("inlineCompletion")
                && (td["inlineCompletion"].is_object() || td["inlineCompletion"].is_boolean())) {
                if (td["inlineCompletion"].is_boolean()) {
                    inlineCompletionSupport = td["inlineCompletion"].template get<bool>();
                } else {
                    inlineCompletionSupport = true;
                    const auto &ic          = td["inlineCompletion"];
                    if (ic.contains("dynamicRegistration") && ic["dynamicRegistration"].is_boolean())
                        inlineCompletionDynamicRegistration = ic["dynamicRegistration"].template get<bool>();
                }
            }
        }
        // workspace.didChangeWatchedFiles.dynamicRegistration
        if (json.contains("workspace") && json["workspace"].is_object()) {
            const auto &ws = json["workspace"];
            if (ws.contains("didChangeWatchedFiles") && ws["didChangeWatchedFiles"].is_object()) {
                const auto &w = ws["didChangeWatchedFiles"];
                if (w.contains("dynamicRegistration") && w["dynamicRegistration"].is_boolean())
                    didChangeWatchedFilesDynamicRegistration = w["dynamicRegistration"].template get<bool>();
            }
            if (ws.contains("configuration") && ws["configuration"].is_boolean())
                workspaceConfiguration = ws["configuration"].template get<bool>();
            if (ws.contains("workspaceFolders") && ws["workspaceFolders"].is_boolean())
                workspaceFoldersSupport = ws["workspaceFolders"].template get<bool>();
            if (ws.contains("applyEdit") && ws["applyEdit"].is_boolean())
                applyEditSupport = ws["applyEdit"].template get<bool>();
            if (ws.contains("textDocumentContent")
                && (ws["textDocumentContent"].is_object() || ws["textDocumentContent"].is_boolean())) {
                if (ws["textDocumentContent"].is_boolean()) {
                    textDocumentContentSupport = ws["textDocumentContent"].template get<bool>();
                } else {
                    textDocumentContentSupport = true;
                    const auto &tdc            = ws["textDocumentContent"];
                    if (tdc.contains("dynamicRegistration") && tdc["dynamicRegistration"].is_boolean())
                        textDocumentContentDynamicRegistration = tdc["dynamicRegistration"].template get<bool>();
                }
            }
            if (ws.contains("symbol") && ws["symbol"].is_object()) {
                const auto &sym = ws["symbol"];
                if (sym.contains("resolveSupport") && sym["resolveSupport"].is_object()) {
                    const auto &rs = sym["resolveSupport"];
                    if (rs.contains("properties") && rs["properties"].is_array()) {
                        for (const auto &prop : rs["properties"]) {
                            if (prop.is_string() && prop.template get<std::string>() == "location") {
                                workspaceSymbolResolveLocationSupport = true;
                                break;
                            }
                        }
                    }
                }
            }
            const auto wsFlag = [&](const char *key, bool &out) {
                if (ws.contains(key) && ws[key].is_object() && ws[key].contains("refreshSupport")
                    && ws[key]["refreshSupport"].is_boolean())
                    out = ws[key]["refreshSupport"].template get<bool>();
            };
            wsFlag("diagnostics", diagnosticsRefreshSupport);
            wsFlag("semanticTokens", semanticTokensRefreshSupport);
            wsFlag("inlayHint", inlayHintRefreshSupport);
            wsFlag("codeLens", codeLensRefreshSupport);
            wsFlag("inlineValue", inlineValueRefreshSupport);
            wsFlag("foldingRange", foldingRangeRefreshSupport);
        }
    }

    std::vector<std::string> positionEncodings;
    bool                     didChangeWatchedFilesDynamicRegistration{false};
    bool                     workspaceConfiguration{false};
    bool                     workspaceFoldersSupport{false};
    bool                     windowWorkDoneProgress{false};
    bool                     diagnosticsRefreshSupport{false};
    bool                     semanticTokensRefreshSupport{false};
    bool                     inlayHintRefreshSupport{false};
    bool                     codeLensRefreshSupport{false};
    bool                     inlineValueRefreshSupport{false};
    bool                     foldingRangeRefreshSupport{false};
    bool                     hierarchicalDocumentSymbolSupport{false};
    std::vector<std::string> hoverContentFormats;
    bool                     pullDiagnosticsSupport{false};
    bool                     applyEditSupport{false};
    bool                     completionSnippetSupport{false};
    bool                     codeActionLiteralSupport{false};
    bool                     workspaceSymbolResolveLocationSupport{false};
    bool                     inlineCompletionSupport{false};
    bool                     inlineCompletionDynamicRegistration{false};
    bool                     textDocumentContentSupport{false};
    bool                     textDocumentContentDynamicRegistration{false};
};

struct WorkspaceFolder : public Protocol {
    void Decode(const nlohmann::json &json) override {
        if (json.contains("uri") && json["uri"].is_string())
            uri = json["uri"].template get<std::string>();
        if (json.contains("name") && json["name"].is_string())
            name = json["name"].template get<std::string>();
    }

    auto Encode() -> nlohmann::json override {
        nlohmann::json json;
        json["uri"]  = uri;
        json["name"] = name;

        return json;
    }

    std::string uri;
    std::string name;
};

struct BaseInfo : public Protocol {
    BaseInfo(std::string_view name = "", std::string_view version = "") : name(name), version(version) {}

    void Decode(const nlohmann::json &json) override {
        if (json.contains("name") && json["name"].is_string())
            name = json["name"].template get<std::string>();
        if (json.contains("version") && json["version"].is_string())
            version = json["version"].template get<std::string>();
    }

    auto Encode() -> nlohmann::json override {
        nlohmann::json json;
        json["name"]    = name;
        json["version"] = version;

        return json;
    }

    std::string name;
    std::string version;
};

struct InitializationOptions : public Protocol {};

struct InitializeParams : public WorkDoneProgressParams {
    void Decode(const nlohmann::json &json) override {
        // processId 可为 null（无进程客户端）
        if (json.contains("processId") && !json["processId"].is_null()) {
            processId = json["processId"].template get<std::int64_t>();
        }

        // clientInfo 是可选字段
        if (json.contains("clientInfo") && !json["clientInfo"].is_null()) {
            clientInfo.Decode(json["clientInfo"]);
        }

        // locale 是可选字段
        if (json.contains("locale") && json["locale"].is_string()) {
            locale = json["locale"].template get<std::string>();
        }

        // rootPath 已废弃且可为 null
        if (json.contains("rootPath") && json["rootPath"].is_string()) {
            rootPath = json["rootPath"].template get<std::string>();
        }

        // rootUri 可为 null（LSP 3.17 已用 workspaceFolders 替代）
        if (json.contains("rootUri") && json["rootUri"].is_string()) {
            rootUri = json["rootUri"].template get<std::string>();
        }

        // capabilities 是必填项，但防御性检查
        if (json.contains("capabilities") && !json["capabilities"].is_null()) {
            capabilities.Decode(json["capabilities"]);
        }

        // trace 是可选字段
        if (json.contains("trace") && json["trace"].is_string()) {
            trace = json["trace"].template get<std::string>();
        }

        // workspaceFolders 是可选字段
        if (json.contains("workspaceFolders") && json["workspaceFolders"].is_array()) {
            for (const auto &wf : json["workspaceFolders"]) {
                WorkspaceFolder folder;
                folder.Decode(wf);
                workspaceFolders.push_back(std::move(folder));
            }
        }
    }

    auto Encode() -> nlohmann::json override {
        nlohmann::json json;

        json["processId"]  = processId;
        json["clientInfo"] = clientInfo.Encode();
        json["locale"]     = locale;
        json["rootPath"]   = rootPath;
        json["rootUri"]    = rootUri;

        return json;
    }

    std::int64_t                 processId;
    BaseInfo                     clientInfo;
    std::string                  locale{"zh"};
    std::string                  rootPath;
    std::string                  rootUri;
    InitializationOptions        initializationOptions;
    ClientCapabilities           capabilities;
    std::string                  trace{"off"};  // 'off' | 'messages' | 'verbose'
    std::vector<WorkspaceFolder> workspaceFolders;
};

struct InitializeResult : public Protocol {
    auto Encode() -> nlohmann::json override {
        nlohmann::json json;
        json["capabilities"] = capabilities.Encode();
        json["serverInfo"]   = serverInfo.Encode();

        return json;
    }

    ServerCapabilities capabilities;
    BaseInfo           serverInfo;
};

struct Registration : public Protocol {
    std::string id;
    std::string method;
    std::any    registerOptions;
};

struct RegistrationParams : public Protocol {
    std::vector<Registration> registrations;
};

struct Unregistration : public Protocol {
    std::string id;
    std::string method;
};

struct UnregistrationParams : public Protocol {
    std::vector<Unregistration> unregisterations;
};

struct SetTraceParams : public Protocol {
    std::string value;  // 'off' | 'messages' | 'verbose'
};

struct LogTraceParams : public Protocol {
    std::string message;
    std::string verbose;
};
}  // namespace lsp
