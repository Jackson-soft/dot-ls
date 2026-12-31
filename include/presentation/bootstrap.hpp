#pragma once

// 组合根：在表示层装配应用层依赖的基础设施实现。
// 应用层（application）与领域层（domain）不再直接构造基础设施对象。

#include "application/app.hpp"
#include "application/service/position_encoding_state.hpp"
#include "infrastructure/common/cancellation_adapter.hpp"
#include "infrastructure/common/file_uri_adapter.hpp"
#include "infrastructure/formatter/dot_formatter_adapter.hpp"
#include "infrastructure/parser/tree_sitter_port_adapter.hpp"
#include "infrastructure/persistence/memory_document_repository.hpp"
#include "infrastructure/workspace/file_workspace_index.hpp"

#include <memory>
#include <utility>

namespace presentation {

inline auto DefaultContext() -> application::use_case::Context {
    auto positionEncoding = std::make_shared<application::service::PositionEncodingState>();
    auto fileUri          = std::make_shared<infrastructure::common::FileUriAdapter>();
    return application::use_case::Context(
        std::make_unique<infrastructure::persistence::MemoryDocumentRepository>(),
        std::make_unique<infrastructure::workspace::FileWorkspaceIndex>(),
        std::make_unique<domain::service::Language>(std::make_unique<infrastructure::formatter::DotFormatterAdapter>(),
                                                    std::make_unique<infrastructure::parser::TreeSitterAdapter>(),
                                                    positionEncoding,
                                                    fileUri,
                                                    std::make_shared<infrastructure::common::CancellationAdapter>()),
        std::make_unique<application::service::Lifecycle>(positionEncoding),
        positionEncoding,
        fileUri);
}

inline auto CreateApp() -> application::App {
    return application::App(DefaultContext());
}

}  // namespace presentation
