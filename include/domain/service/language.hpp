#pragma once

// DOT 语言功能服务门面：由各特性 mixin 组合而成。

#include "domain/port/cancellation.hpp"
#include "domain/port/file_uri.hpp"
#include "domain/port/formatter.hpp"
#include "domain/port/parser.hpp"
#include "domain/port/position_encoding.hpp"
#include "domain/service/color_features.hpp"
#include "domain/service/completion_features.hpp"
#include "domain/service/diagnostic_features.hpp"
#include "domain/service/document_features.hpp"
#include "domain/service/formatting_features.hpp"
#include "domain/service/hierarchy_features.hpp"
#include "domain/service/navigation_features.hpp"
#include "domain/service/semantic_features.hpp"

#include <memory>
#include <utility>

namespace domain::service {

class Language : public CompletionFeatures,
                 public NavigationFeatures,
                 public DocumentFeatures,
                 public DiagnosticFeatures,
                 public FormattingFeatures,
                 public HierarchyFeatures,
                 public SemanticTokenFeatures,
                 public ColorFeatures {
public:
    explicit Language(std::unique_ptr<domain::port::Formatter>                formatter,
                      std::unique_ptr<domain::port::Parser>                   parser,
                      std::shared_ptr<domain::port::PositionEncodingProvider> positionEncoding,
                      std::shared_ptr<domain::port::FileUri>                  fileUri,
                      std::shared_ptr<domain::port::Cancellation>             cancellation = nullptr)
        : LanguageSupport(std::move(formatter),
                          std::move(parser),
                          std::move(positionEncoding),
                          std::move(fileUri),
                          std::move(cancellation)) {}

    ~Language() override = default;
};

}  // namespace domain::service
