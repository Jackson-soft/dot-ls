#pragma once

// 生命周期初始化用例

#include "application/use_case/context.hpp"

namespace application::use_case::lifecycle {

class InitializeUseCase {
public:
    explicit InitializeUseCase(Context &ctx) : ctx_(ctx) {}

    auto Initialize(const nlohmann::json &params) -> nlohmann::json {
        auto input = lsp::InitializeParams();
        input.Decode(params);
        ctx_.clientCapabilities_                   = input.capabilities;
        ctx_.clientHierarchicalSymbols_            = input.capabilities.hierarchicalDocumentSymbolSupport;
        ctx_.clientCompletionSnippetSupport_       = input.capabilities.completionSnippetSupport;
        ctx_.clientCodeActionLiteralSupport_       = input.capabilities.codeActionLiteralSupport;
        ctx_.clientWorkspaceSymbolResolveLocation_ = input.capabilities.workspaceSymbolResolveLocationSupport;
        ctx_.clientHoverMarkupKind_                = "markdown";
        for (const auto &fmt : input.capabilities.hoverContentFormats) {
            if (fmt == "markdown" || fmt == "plaintext") {
                ctx_.clientHoverMarkupKind_ = fmt;
                break;
            }
        }
        std::vector<domain::repository::WorkspaceFolder> folders;
        for (const auto &folder : input.workspaceFolders)
            folders.push_back(domain::repository::WorkspaceFolder{folder.uri, folder.name});
        if (folders.empty() && !input.rootUri.empty()) {
            folders.push_back(domain::repository::WorkspaceFolder{input.rootUri, {}});
        } else if (folders.empty() && !input.rootPath.empty()) {
            // 兼容旧客户端：没有 workspaceFolders / rootUri 时退回 rootPath
            std::error_code ec;
            const auto      abs = std::filesystem::absolute(input.rootPath, ec);
            if (!ec)
                folders.push_back(domain::repository::WorkspaceFolder{ctx_.pathToUri(abs.lexically_normal()), {}});
        }
        // 工作区文件索引进后台线程扫描，避免 initialize / 配置变更阻塞请求线程
        ctx_.workspaceIndex_->SetFolders(std::move(folders));
        return ctx_.lifecycle_->Initialize(input).Encode();
    }

private:
    Context &ctx_;
};

}  // namespace application::use_case::lifecycle
