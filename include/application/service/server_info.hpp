#pragma once

// 服务器元信息（应用层常量）

#include <string_view>

namespace application::service {

inline constexpr std::string_view ServerName{"dot-ls"};
inline constexpr std::string_view ServerVersion{"v0.2.4"};

}  // namespace application::service
