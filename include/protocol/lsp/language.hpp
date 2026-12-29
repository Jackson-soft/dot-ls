#pragma once

#include "protocol/lsp/basic.hpp"

#include <any>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace lsp {
struct CompletionContext : public Protocol {
    CompletionTriggerKind triggerKind;
    std::string           triggerCharacter;
};

// 补全的入参
struct CompletionParams : public TextDocumentPositionParams, WorkDoneProgressParams, PartialResultParams {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("textDocument"))
            textDocument.Decode(input["textDocument"]);
        if (input.contains("position"))
            position.Decode(input["position"]);
    }

    CompletionContext context;
};

struct ItemDefault : public Protocol {
    auto Encode() -> nlohmann::json override {
        nlohmann::json j = nlohmann::json::object();
        if (!commitCharacters.empty())
            j["commitCharacters"] = commitCharacters;
        j["editRange"]        = editRange.Encode();
        j["insertTextFormat"] = static_cast<int>(insertTextFormat);
        j["insertTextMode"]   = static_cast<int>(insertTextMode);
        if (data.has_value()) {
            if (const auto *v = std::any_cast<nlohmann::json>(&*data))
                j["data"] = *v;
            else if (const auto *v = std::any_cast<std::string>(&*data))
                j["data"] = *v;
        }
        return j;
    }

    std::vector<std::string> commitCharacters;
    Range                    editRange;
    InsertTextFormat         insertTextFormat{InsertTextFormat::PlainText};
    InsertTextMode           insertTextMode{InsertTextMode::asIs};
    std::optional<std::any>  data;
};

struct CompletionList : public Protocol {
    auto Encode() -> nlohmann::json override {
        auto output            = nlohmann::json::object();
        output["isIncomplete"] = isIncomplete;
        if (itemDefaults.has_value())
            output["itemDefaults"] = itemDefaults->Encode();
        auto arr = nlohmann::json::array();
        for (auto &item : items) {
            arr.push_back(item.Encode());
        }
        output["items"] = arr;
        return output;
    }

    bool                        isIncomplete{false};
    std::optional<ItemDefault>  itemDefaults;
    std::vector<CompletionItem> items;
};

// ── Hover ────────────────────────────────────────────────────────────────────

struct MarkupContent : public Protocol {
    auto Encode() -> nlohmann::json override {
        return nlohmann::json{{"kind", kind}, {"value", value}};
    }

    std::string kind{"markdown"};
    std::string value;
};

struct HoverParams : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("textDocument"))
            textDocument.Decode(input["textDocument"]);
        if (input.contains("position"))
            position.Decode(input["position"]);
    }

    TextDocumentIdentifier textDocument;
    Position               position;
};

struct Hover : public Protocol {
    auto Encode() -> nlohmann::json override {
        if (contents.value.empty())
            return nullptr;
        return nlohmann::json{{"contents", contents.Encode()}};
    }

    MarkupContent contents;
};

// ── Document Highlight ───────────────────────────────────────────────────────

enum class DocumentHighlightKind { Text = 1, Read = 2, Write = 3 };

struct DocumentHighlight : public Protocol {
    auto Encode() -> nlohmann::json override {
        return nlohmann::json{{"range", range.Encode()}, {"kind", static_cast<int>(kind)}};
    }

    Range                 range;
    DocumentHighlightKind kind{DocumentHighlightKind::Text};
};

struct DocumentHighlightParams : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("textDocument"))
            textDocument.Decode(input["textDocument"]);
        if (input.contains("position"))
            position.Decode(input["position"]);
    }

    TextDocumentIdentifier textDocument;
    Position               position;
};

// ── Semantic Tokens ──────────────────────────────────────────────────────────

struct SemanticTokensParams : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("textDocument"))
            textDocument.Decode(input["textDocument"]);
    }

    TextDocumentIdentifier textDocument;
};

struct SemanticTokens : public Protocol {
    auto Encode() -> nlohmann::json override {
        nlohmann::json json;
        json["data"] = data;
        if (!resultId.empty())
            json["resultId"] = resultId;
        return json;
    }

    std::string           resultId;
    std::vector<uint32_t> data;
};

struct SemanticTokensDeltaParams : public WorkDoneProgressParams, PartialResultParams {
    void Decode(const nlohmann::json &input) override {
        WorkDoneProgressParams::Decode(input);
        if (input.contains("textDocument"))
            textDocument.Decode(input["textDocument"]);
        if (input.contains("previousResultId") && input["previousResultId"].is_string())
            previousResultId = input["previousResultId"].template get<std::string>();
    }

    TextDocumentIdentifier textDocument;
    std::string            previousResultId;
};

struct SemanticTokensEdit : public Protocol {
    auto Encode() -> nlohmann::json override {
        nlohmann::json json;
        json["start"]       = start;
        json["deleteCount"] = deleteCount;
        if (data.has_value())
            json["data"] = *data;
        return json;
    }

    uint32_t                             start{0};
    uint32_t                             deleteCount{0};
    std::optional<std::vector<uint32_t>> data;
};

struct SemanticTokensDelta : public Protocol {
    auto Encode() -> nlohmann::json override {
        nlohmann::json json;
        if (!resultId.empty())
            json["resultId"] = resultId;
        auto arr = nlohmann::json::array();
        for (auto &e : edits)
            arr.push_back(e.Encode());
        json["edits"] = arr;
        return json;
    }

    std::string                     resultId;
    std::vector<SemanticTokensEdit> edits;
};

// ── Definition / Declaration ─────────────────────────────────────────────────

struct DefinitionParams : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("textDocument"))
            textDocument.Decode(input["textDocument"]);
        if (input.contains("position"))
            position.Decode(input["position"]);
    }

    TextDocumentIdentifier textDocument;
    Position               position;
};

// ── References ───────────────────────────────────────────────────────────────

struct ReferenceContext : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("includeDeclaration") && input["includeDeclaration"].is_boolean())
            includeDeclaration = input["includeDeclaration"].template get<bool>();
    }

    bool includeDeclaration{true};
};

struct ReferenceParams : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("textDocument"))
            textDocument.Decode(input["textDocument"]);
        if (input.contains("position"))
            position.Decode(input["position"]);
        if (input.contains("context"))
            context.Decode(input["context"]);
    }

    TextDocumentIdentifier textDocument;
    Position               position;
    ReferenceContext       context;
};

// ── Document Symbol ──────────────────────────────────────────────────────────

enum class SymbolKind {
    File          = 1,
    Module        = 2,
    Namespace     = 3,
    Package       = 4,
    Class         = 5,
    Method        = 6,
    Property      = 7,
    Field         = 8,
    Constructor   = 9,
    Enum          = 10,
    Interface     = 11,
    Function      = 12,
    Variable      = 13,
    Constant      = 14,
    String        = 15,
    Number        = 16,
    Boolean       = 17,
    Array         = 18,
    Object        = 19,
    Key           = 20,
    Null          = 21,
    EnumMember    = 22,
    Struct        = 23,
    Event         = 24,
    Operator      = 25,
    TypeParameter = 26,
};

struct DocumentSymbol : public Protocol {
    auto Encode() -> nlohmann::json override {
        nlohmann::json j;
        j["name"]           = name;
        j["kind"]           = static_cast<int>(kind);
        j["range"]          = range.Encode();
        j["selectionRange"] = selectionRange.Encode();
        if (!detail.empty())
            j["detail"] = detail;
        if (!children.empty()) {
            auto arr = nlohmann::json::array();
            for (auto &c : children)
                arr.push_back(c.Encode());
            j["children"] = arr;
        }
        return j;
    }

    std::string                 name;
    std::string                 detail;
    SymbolKind                  kind{SymbolKind::Variable};
    Range                       range;
    Range                       selectionRange;
    std::vector<DocumentSymbol> children;
};

struct DocumentSymbolParams : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("textDocument"))
            textDocument.Decode(input["textDocument"]);
    }

    TextDocumentIdentifier textDocument;
};

// ── Rename ───────────────────────────────────────────────────────────────────

struct WorkspaceEdit : public Protocol {
    auto Encode() -> nlohmann::json override {
        nlohmann::json j;
        nlohmann::json changesObj = nlohmann::json::object();
        for (auto &[uri, edits] : changes) {
            auto arr = nlohmann::json::array();
            for (auto &e : edits)
                arr.push_back(e.Encode());
            changesObj[uri] = arr;
        }
        j["changes"] = changesObj;
        return j;
    }

    std::unordered_map<std::string, std::vector<TextEdit>> changes;
};

struct PrepareRenameParams : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("textDocument"))
            textDocument.Decode(input["textDocument"]);
        if (input.contains("position"))
            position.Decode(input["position"]);
    }

    TextDocumentIdentifier textDocument;
    Position               position;
};

// ── Folding Range ─────────────────────────────────────────────────────────────

enum class FoldingRangeKind { Region, Comment };

struct FoldingRange : public Protocol {
    auto Encode() -> nlohmann::json override {
        nlohmann::json j;
        j["startLine"] = startLine;
        j["endLine"]   = endLine;
        j["kind"]      = (kind == FoldingRangeKind::Comment) ? "comment" : "region";
        return j;
    }

    uint32_t         startLine{0};
    uint32_t         endLine{0};
    FoldingRangeKind kind{FoldingRangeKind::Region};
};

struct FoldingRangeParams : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("textDocument"))
            textDocument.Decode(input["textDocument"]);
    }

    TextDocumentIdentifier textDocument;
};

// ── Selection Range ───────────────────────────────────────────────────────────

struct SelectionRange : public Protocol {
    auto Encode() -> nlohmann::json override {
        nlohmann::json j;
        j["range"] = range.Encode();
        if (parent)
            j["parent"] = parent->Encode();
        return j;
    }

    Range                           range;
    std::shared_ptr<SelectionRange> parent;
};

struct SelectionRangeParams : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("textDocument"))
            textDocument.Decode(input["textDocument"]);
        if (input.contains("positions") && input["positions"].is_array()) {
            for (const auto &p : input["positions"]) {
                Position pos;
                pos.Decode(p);
                positions.push_back(pos);
            }
        }
    }

    TextDocumentIdentifier textDocument;
    std::vector<Position>  positions;
};

// ── Semantic Tokens (range) ──────────────────────────────────────────────────

struct SemanticTokensRangeParams : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("textDocument"))
            textDocument.Decode(input["textDocument"]);
        if (input.contains("range"))
            range.Decode(input["range"]);
    }

    TextDocumentIdentifier textDocument;
    Range                  range;
};

// ── Code Action ───────────────────────────────────────────────────────────────

struct CodeActionContext : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("only") && input["only"].is_array()) {
            for (const auto &k : input["only"])
                if (k.is_string())
                    only.push_back(k.template get<std::string>());
        }
    }

    std::vector<std::string> only;  // requested CodeActionKind filter
};

struct CodeActionParams : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("textDocument"))
            textDocument.Decode(input["textDocument"]);
        if (input.contains("range"))
            range.Decode(input["range"]);
        if (input.contains("context"))
            context.Decode(input["context"]);
    }

    TextDocumentIdentifier textDocument;
    Range                  range;
    CodeActionContext      context;
};

// ── Workspace Symbol ──────────────────────────────────────────────────────────

struct WorkspaceSymbolParams : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("query") && input["query"].is_string())
            query = input["query"].template get<std::string>();
    }

    std::string query;
};

struct SymbolInformation : public Protocol {
    auto Encode() -> nlohmann::json override {
        nlohmann::json j;
        j["name"]     = name;
        j["kind"]     = static_cast<int>(kind);
        j["location"] = nlohmann::json{{"uri", location.uri}, {"range", location.range.Encode()}};
        if (!containerName.empty())
            j["containerName"] = containerName;
        return j;
    }

    std::string name;
    SymbolKind  kind{SymbolKind::Variable};
    Location    location;
    std::string containerName;
};

// ── Formatting ───────────────────────────────────────────────────────────────

struct FormattingOptions : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("tabSize") && input["tabSize"].is_number_integer())
            tabSize = input["tabSize"].template get<uint32_t>();
        if (input.contains("insertSpaces") && input["insertSpaces"].is_boolean())
            insertSpaces = input["insertSpaces"].template get<bool>();
        if (input.contains("trimTrailingWhitespace") && input["trimTrailingWhitespace"].is_boolean())
            trimTrailingWhitespace = input["trimTrailingWhitespace"].template get<bool>();
        if (input.contains("insertFinalNewline") && input["insertFinalNewline"].is_boolean())
            insertFinalNewline = input["insertFinalNewline"].template get<bool>();
        if (input.contains("trimFinalNewlines") && input["trimFinalNewlines"].is_boolean())
            trimFinalNewlines = input["trimFinalNewlines"].template get<bool>();
    }

    uint32_t tabSize{4};
    bool     insertSpaces{true};
    bool     trimTrailingWhitespace{true};
    bool     insertFinalNewline{true};
    bool     trimFinalNewlines{true};
};

struct DocumentFormattingParams : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("textDocument"))
            textDocument.Decode(input["textDocument"]);
        if (input.contains("options"))
            options.Decode(input["options"]);
    }

    TextDocumentIdentifier textDocument;
    FormattingOptions      options;
};

struct DocumentRangeFormattingParams : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("textDocument"))
            textDocument.Decode(input["textDocument"]);
        if (input.contains("range"))
            range.Decode(input["range"]);
        if (input.contains("options"))
            options.Decode(input["options"]);
    }

    TextDocumentIdentifier textDocument;
    Range                  range;
    FormattingOptions      options;
};

// ── InlayHint ─────────────────────────────────────────────────────────────────

enum class InlayHintKind { Type = 1, Parameter = 2 };

struct InlayHint : public Protocol {
    auto Encode() -> nlohmann::json override {
        nlohmann::json j;
        j["position"]     = position.Encode();
        j["label"]        = label;
        j["kind"]         = static_cast<int>(kind);
        j["paddingLeft"]  = paddingLeft;
        j["paddingRight"] = paddingRight;
        return j;
    }

    Position      position;
    std::string   label;
    InlayHintKind kind{InlayHintKind::Parameter};
    bool          paddingLeft{false};
    bool          paddingRight{false};
};

struct InlayHintParams : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("textDocument"))
            textDocument.Decode(input["textDocument"]);
        if (input.contains("range"))
            range.Decode(input["range"]);
    }

    TextDocumentIdentifier textDocument;
    Range                  range;
};

// ── CodeLens ──────────────────────────────────────────────────────────────────

struct CodeLensCommand : public Protocol {
    auto Encode() -> nlohmann::json override {
        nlohmann::json j;
        j["title"]   = title;
        j["command"] = command;
        if (!arguments.empty())
            j["arguments"] = arguments;
        return j;
    }

    std::string                 title;
    std::string                 command;
    std::vector<nlohmann::json> arguments;
};

struct CodeLens : public Protocol {
    auto Encode() -> nlohmann::json override {
        nlohmann::json j;
        j["range"] = range.Encode();
        if (!command.title.empty())
            j["command"] = command.Encode();
        return j;
    }

    Range           range;
    CodeLensCommand command;
};

struct CodeLensParams : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("textDocument"))
            textDocument.Decode(input["textDocument"]);
    }

    TextDocumentIdentifier textDocument;
};

// ── DocumentLink ──────────────────────────────────────────────────────────────

struct DocumentLink : public Protocol {
    auto Encode() -> nlohmann::json override {
        nlohmann::json j;
        j["range"] = range.Encode();
        if (!target.empty())
            j["target"] = target;
        if (!tooltip.empty())
            j["tooltip"] = tooltip;
        return j;
    }

    Range       range;
    std::string target;
    std::string tooltip;
};

struct DocumentLinkParams : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("textDocument"))
            textDocument.Decode(input["textDocument"]);
    }

    TextDocumentIdentifier textDocument;
};

// ── DocumentColor / ColorPresentation ─────────────────────────────────────────

struct Color : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("red"))
            red = input["red"].template get<double>();
        if (input.contains("green"))
            green = input["green"].template get<double>();
        if (input.contains("blue"))
            blue = input["blue"].template get<double>();
        if (input.contains("alpha"))
            alpha = input["alpha"].template get<double>();
    }

    auto Encode() -> nlohmann::json override {
        return nlohmann::json{{"red", red}, {"green", green}, {"blue", blue}, {"alpha", alpha}};
    }

    double red{0};
    double green{0};
    double blue{0};
    double alpha{1};
};

struct ColorInformation : public Protocol {
    auto Encode() -> nlohmann::json override {
        return nlohmann::json{{"range", range.Encode()}, {"color", color.Encode()}};
    }

    Range range;
    Color color;
};

struct DocumentColorParams : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("textDocument"))
            textDocument.Decode(input["textDocument"]);
    }

    TextDocumentIdentifier textDocument;
};

struct ColorPresentationParams : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("textDocument"))
            textDocument.Decode(input["textDocument"]);
        if (input.contains("color"))
            color.Decode(input["color"]);
        if (input.contains("range"))
            range.Decode(input["range"]);
    }

    TextDocumentIdentifier textDocument;
    Color                  color;
    Range                  range;
};

struct ColorPresentation : public Protocol {
    auto Encode() -> nlohmann::json override {
        nlohmann::json j;
        j["label"] = label;
        if (hasTextEdit)
            j["textEdit"] = textEdit.Encode();
        return j;
    }

    std::string label;
    bool        hasTextEdit{false};
    TextEdit    textEdit;
};

// ── OnTypeFormatting ──────────────────────────────────────────────────────────

struct DocumentOnTypeFormattingParams : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("textDocument"))
            textDocument.Decode(input["textDocument"]);
        if (input.contains("position"))
            position.Decode(input["position"]);
        if (input.contains("ch") && input["ch"].is_string())
            ch = input["ch"].template get<std::string>();
        if (input.contains("options"))
            options.Decode(input["options"]);
    }

    TextDocumentIdentifier textDocument;
    Position               position;
    std::string            ch;
    FormattingOptions      options;
};

// ── ExecuteCommand ────────────────────────────────────────────────────────────

struct ExecuteCommandParams : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("command") && input["command"].is_string())
            command = input["command"].template get<std::string>();
        if (input.contains("arguments") && input["arguments"].is_array()) {
            for (const auto &arg : input["arguments"])
                arguments.push_back(arg);
        }
    }

    std::string                 command;
    std::vector<nlohmann::json> arguments;
};

// ── SignatureHelp ─────────────────────────────────────────────────────────────

struct SignatureHelpContext : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("triggerKind") && input["triggerKind"].is_number_integer())
            triggerKind = input["triggerKind"].template get<int>();
        if (input.contains("triggerCharacter") && input["triggerCharacter"].is_string())
            triggerCharacter = input["triggerCharacter"].template get<std::string>();
        if (input.contains("isRetrigger") && input["isRetrigger"].is_boolean())
            isRetrigger = input["isRetrigger"].template get<bool>();
        if (input.contains("activeSignatureHelp") && input["activeSignatureHelp"].is_object())
            activeSignatureHelp = input["activeSignatureHelp"];
    }

    int            triggerKind{1};  // 1=Invoked, 2=TriggerCharacter, 3=ContentChange
    std::string    triggerCharacter;
    bool           isRetrigger{false};
    nlohmann::json activeSignatureHelp;
};

struct SignatureHelpParams : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("textDocument"))
            textDocument.Decode(input["textDocument"]);
        if (input.contains("position"))
            position.Decode(input["position"]);
        if (input.contains("context") && input["context"].is_object())
            context.Decode(input["context"]);
    }

    TextDocumentIdentifier textDocument;
    Position               position;
    SignatureHelpContext   context;
};

struct ParameterInformation : public Protocol {
    auto Encode() -> nlohmann::json override {
        nlohmann::json j;
        j["label"] = label;
        if (!documentation.empty())
            j["documentation"] = documentation;
        return j;
    }

    std::string label;
    std::string documentation;
};

struct SignatureInformation : public Protocol {
    auto Encode() -> nlohmann::json override {
        nlohmann::json j;
        j["label"] = label;
        if (!documentation.empty())
            j["documentation"] = documentation;
        if (!parameters.empty()) {
            auto arr = nlohmann::json::array();
            for (auto &p : parameters)
                arr.push_back(p.Encode());
            j["parameters"] = arr;
        }
        if (activeParameter.has_value())
            j["activeParameter"] = *activeParameter;
        return j;
    }

    std::string                       label;
    std::string                       documentation;
    std::vector<ParameterInformation> parameters;
    std::optional<uint32_t>           activeParameter;
};

struct SignatureHelp : public Protocol {
    auto Encode() -> nlohmann::json override {
        if (signatures.empty())
            return nullptr;
        nlohmann::json j;
        auto           arr = nlohmann::json::array();
        for (auto &s : signatures)
            arr.push_back(s.Encode());
        j["signatures"] = arr;
        if (activeSignature.has_value())
            j["activeSignature"] = *activeSignature;
        if (activeParameter.has_value())
            j["activeParameter"] = *activeParameter;
        return j;
    }

    std::vector<SignatureInformation> signatures;
    std::optional<uint32_t>           activeSignature;
    std::optional<uint32_t>           activeParameter;
};

// ── LinkedEditingRange ────────────────────────────────────────────────────────

struct LinkedEditingRangeParams : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("textDocument"))
            textDocument.Decode(input["textDocument"]);
        if (input.contains("position"))
            position.Decode(input["position"]);
    }

    TextDocumentIdentifier textDocument;
    Position               position;
};

struct LinkedEditingRanges : public Protocol {
    auto Encode() -> nlohmann::json override {
        if (ranges.empty())
            return nullptr;
        nlohmann::json j;
        auto           arr = nlohmann::json::array();
        for (auto &r : ranges)
            arr.push_back(r.Encode());
        j["ranges"] = arr;
        return j;
    }

    std::vector<Range> ranges;
};

// ── LSP 3.18: Inline Completion ──────────────────────────────────────────────

enum class InlineCompletionTriggerKind : int {
    Invoked   = 1,  // 用户显式触发，可返回多个候选项供循环切换
    Automatic = 2,  // 编辑时自动触发，返回一个候选项即可
};

struct SelectedCompletionInfo : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("range"))
            range.Decode(input["range"]);
        if (input.contains("text") && input["text"].is_string())
            text = input["text"].template get<std::string>();
    }

    Range       range;
    std::string text;
};

struct InlineCompletionContext : public Protocol {
    InlineCompletionTriggerKind           triggerKind{InlineCompletionTriggerKind::Invoked};
    std::optional<SelectedCompletionInfo> selectedCompletionInfo;
};

struct InlineCompletionParams : public TextDocumentPositionParams, WorkDoneProgressParams {
    void Decode(const nlohmann::json &input) override {
        WorkDoneProgressParams::Decode(input);
        if (input.contains("textDocument"))
            textDocument.Decode(input["textDocument"]);
        if (input.contains("position"))
            position.Decode(input["position"]);
        if (input.contains("context") && input["context"].is_object()) {
            const auto &ctx = input["context"];
            if (ctx.contains("triggerKind") && ctx["triggerKind"].is_number_integer())
                context.triggerKind = static_cast<InlineCompletionTriggerKind>(ctx["triggerKind"].template get<int>());
            if (ctx.contains("selectedCompletionInfo") && ctx["selectedCompletionInfo"].is_object()) {
                SelectedCompletionInfo info;
                info.Decode(ctx["selectedCompletionInfo"]);
                context.selectedCompletionInfo = std::move(info);
            }
        }
    }

    InlineCompletionContext context;
};

struct InlineCompletionItem : public Protocol {
    auto Encode() -> nlohmann::json override {
        nlohmann::json j;
        j["insertText"] = insertText;
        if (!filterText.empty())
            j["filterText"] = filterText;
        if (range.has_value())
            j["range"] = range->Encode();
        if (command.has_value())
            j["command"] = nlohmann::json{{"title", command->title}, {"command", command->command}};
        return j;
    }

    std::string            insertText;
    std::string            filterText;
    std::optional<Range>   range;
    std::optional<Command> command;
};

struct InlineCompletionList : public Protocol {
    auto Encode() -> nlohmann::json override {
        auto arr = nlohmann::json::array();
        for (auto &item : items)
            arr.push_back(item.Encode());
        return nlohmann::json{{"items", arr}};
    }

    std::vector<InlineCompletionItem> items;
};

// ── LSP 3.18: Ranges Formatting ──────────────────────────────────────────────

struct DocumentRangesFormattingParams : public WorkDoneProgressParams {
    void Decode(const nlohmann::json &input) override {
        WorkDoneProgressParams::Decode(input);
        if (input.contains("textDocument"))
            textDocument.Decode(input["textDocument"]);
        if (input.contains("ranges") && input["ranges"].is_array()) {
            for (const auto &r : input["ranges"]) {
                Range range;
                range.Decode(r);
                ranges.push_back(std::move(range));
            }
        }
        if (input.contains("options"))
            options.Decode(input["options"]);
    }

    TextDocumentIdentifier textDocument;
    std::vector<Range>     ranges;
    FormattingOptions      options;
};

// ── LSP 3.17: Pull Diagnostics ────────────────────────────────────────────

struct PreviousResultId : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("uri") && input["uri"].is_string())
            uri = input["uri"].template get<std::string>();
        if (input.contains("value") && input["value"].is_string())
            value = input["value"].template get<std::string>();
    }

    std::string uri;
    std::string value;
};

struct DocumentDiagnosticParams : public WorkDoneProgressParams, PartialResultParams {
    void Decode(const nlohmann::json &input) override {
        WorkDoneProgressParams::Decode(input);
        if (input.contains("textDocument"))
            textDocument.Decode(input["textDocument"]);
        if (input.contains("identifier") && input["identifier"].is_string())
            identifier = input["identifier"].template get<std::string>();
        if (input.contains("previousResultId") && input["previousResultId"].is_string())
            previousResultId = input["previousResultId"].template get<std::string>();
    }

    TextDocumentIdentifier textDocument;
    std::string            identifier;
    std::string            previousResultId;
};

struct WorkspaceDiagnosticParams : public WorkDoneProgressParams, PartialResultParams {
    void Decode(const nlohmann::json &input) override {
        WorkDoneProgressParams::Decode(input);
        if (input.contains("identifier") && input["identifier"].is_string())
            identifier = input["identifier"].template get<std::string>();
        if (input.contains("previousResultIds") && input["previousResultIds"].is_array()) {
            for (const auto &item : input["previousResultIds"]) {
                PreviousResultId id;
                id.Decode(item);
                previousResultIds.push_back(std::move(id));
            }
        }
    }

    std::string                   identifier;
    std::vector<PreviousResultId> previousResultIds;
};

// ── LSP 3.17: Inline Value ─────────────────────────────────────────────────

struct InlineValueContext : public Protocol {
    void Decode(const nlohmann::json &input) override {
        if (input.contains("frameId") && input["frameId"].is_number_integer())
            frameId = input["frameId"].template get<std::int64_t>();
        if (input.contains("stoppedLocation"))
            stoppedLocation.Decode(input["stoppedLocation"]);
    }

    std::int64_t frameId{0};
    Range        stoppedLocation;
};

struct InlineValueParams : public WorkDoneProgressParams {
    void Decode(const nlohmann::json &input) override {
        WorkDoneProgressParams::Decode(input);
        if (input.contains("textDocument"))
            textDocument.Decode(input["textDocument"]);
        if (input.contains("range"))
            range.Decode(input["range"]);
        if (input.contains("context") && input["context"].is_object())
            context.Decode(input["context"]);
    }

    TextDocumentIdentifier textDocument;
    Range                  range;
    InlineValueContext     context;
};

struct InlineValueText : public Protocol {
    auto Encode() -> nlohmann::json override {
        return nlohmann::json{{"range", range.Encode()}, {"text", text}};
    }

    Range       range;
    std::string text;
};

// ── LSP 3.16: Moniker ──────────────────────────────────────────────────────

struct MonikerParams : public TextDocumentPositionParams, WorkDoneProgressParams, PartialResultParams {
    void Decode(const nlohmann::json &input) override {
        WorkDoneProgressParams::Decode(input);
        if (input.contains("textDocument"))
            textDocument.Decode(input["textDocument"]);
        if (input.contains("position"))
            position.Decode(input["position"]);
    }
};

struct Moniker : public Protocol {
    auto Encode() -> nlohmann::json override {
        nlohmann::json json;
        json["scheme"]     = scheme;
        json["identifier"] = identifier;
        json["unique"]     = unique;
        if (!kind.empty())
            json["kind"] = kind;
        return json;
    }

    std::string scheme;
    std::string identifier;
    std::string unique;  // document | project | group | scheme | global
    std::string kind;    // import | export | local
};

// ── LSP 3.16: Call Hierarchy ──────────────────────────────────────────

struct CallHierarchyItem : public Protocol {
    auto Encode() -> nlohmann::json override {
        nlohmann::json json;
        json["name"] = name;
        json["kind"] = static_cast<int>(kind);
        if (!detail.empty())
            json["detail"] = detail;
        json["uri"]            = uri;
        json["range"]          = range.Encode();
        json["selectionRange"] = selectionRange.Encode();
        if (!data.is_null())
            json["data"] = data;
        return json;
    }

    void Decode(const nlohmann::json &input) override {
        if (input.contains("name") && input["name"].is_string())
            name = input["name"].template get<std::string>();
        if (input.contains("kind") && input["kind"].is_number_integer())
            kind = static_cast<SymbolKind>(input["kind"].template get<int>());
        if (input.contains("detail") && input["detail"].is_string())
            detail = input["detail"].template get<std::string>();
        if (input.contains("uri") && input["uri"].is_string())
            uri = input["uri"].template get<std::string>();
        if (input.contains("range"))
            range.Decode(input["range"]);
        if (input.contains("selectionRange"))
            selectionRange.Decode(input["selectionRange"]);
        if (input.contains("data"))
            data = input["data"];
    }

    std::string    name;
    SymbolKind     kind{SymbolKind::Variable};
    std::string    detail;
    std::string    uri;
    Range          range;
    Range          selectionRange;
    nlohmann::json data;
};

struct CallHierarchyPrepareParams : public TextDocumentPositionParams, WorkDoneProgressParams {
    void Decode(const nlohmann::json &input) override {
        WorkDoneProgressParams::Decode(input);
        if (input.contains("textDocument"))
            textDocument.Decode(input["textDocument"]);
        if (input.contains("position"))
            position.Decode(input["position"]);
    }
};

struct CallHierarchyIncomingCallsParams : public WorkDoneProgressParams, PartialResultParams {
    void Decode(const nlohmann::json &input) override {
        WorkDoneProgressParams::Decode(input);
        if (input.contains("item") && input["item"].is_object())
            item.Decode(input["item"]);
    }

    CallHierarchyItem item;
};

struct CallHierarchyOutgoingCallsParams : public WorkDoneProgressParams, PartialResultParams {
    void Decode(const nlohmann::json &input) override {
        WorkDoneProgressParams::Decode(input);
        if (input.contains("item") && input["item"].is_object())
            item.Decode(input["item"]);
    }

    CallHierarchyItem item;
};

// ── LSP 3.17: Type Hierarchy ──────────────────────────────────────────

struct TypeHierarchyItem : public Protocol {
    auto Encode() -> nlohmann::json override {
        nlohmann::json json;
        json["name"] = name;
        json["kind"] = static_cast<int>(kind);
        if (!detail.empty())
            json["detail"] = detail;
        json["uri"]            = uri;
        json["range"]          = range.Encode();
        json["selectionRange"] = selectionRange.Encode();
        if (!data.is_null())
            json["data"] = data;
        return json;
    }

    void Decode(const nlohmann::json &input) override {
        if (input.contains("name") && input["name"].is_string())
            name = input["name"].template get<std::string>();
        if (input.contains("kind") && input["kind"].is_number_integer())
            kind = static_cast<SymbolKind>(input["kind"].template get<int>());
        if (input.contains("detail") && input["detail"].is_string())
            detail = input["detail"].template get<std::string>();
        if (input.contains("uri") && input["uri"].is_string())
            uri = input["uri"].template get<std::string>();
        if (input.contains("range"))
            range.Decode(input["range"]);
        if (input.contains("selectionRange"))
            selectionRange.Decode(input["selectionRange"]);
        if (input.contains("data"))
            data = input["data"];
    }

    std::string    name;
    SymbolKind     kind{SymbolKind::Class};
    std::string    detail;
    std::string    uri;
    Range          range;
    Range          selectionRange;
    nlohmann::json data;
};

struct TypeHierarchyPrepareParams : public TextDocumentPositionParams, WorkDoneProgressParams {
    void Decode(const nlohmann::json &input) override {
        WorkDoneProgressParams::Decode(input);
        if (input.contains("textDocument"))
            textDocument.Decode(input["textDocument"]);
        if (input.contains("position"))
            position.Decode(input["position"]);
    }
};

struct TypeHierarchySupertypesParams : public WorkDoneProgressParams, PartialResultParams {
    void Decode(const nlohmann::json &input) override {
        WorkDoneProgressParams::Decode(input);
        if (input.contains("item") && input["item"].is_object())
            item.Decode(input["item"]);
    }

    TypeHierarchyItem item;
};

struct TypeHierarchySubtypesParams : public WorkDoneProgressParams, PartialResultParams {
    void Decode(const nlohmann::json &input) override {
        WorkDoneProgressParams::Decode(input);
        if (input.contains("item") && input["item"].is_object())
            item.Decode(input["item"]);
    }

    TypeHierarchyItem item;
};

}  // namespace lsp
