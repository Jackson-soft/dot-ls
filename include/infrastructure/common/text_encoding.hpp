#pragma once

// 兼容入口：位置编码转换已移入领域值对象 domain::value_object。

#include "domain/value_object/text_encoding.hpp"

namespace infrastructure::common {

using domain::value_object::ByteToPosition;
using domain::value_object::CodepointToUtf8Byte;
using domain::value_object::LineTextAt;
using domain::value_object::PositionEncoding;
using domain::value_object::PositionToByte;
using domain::value_object::Utf16ToUtf8Byte;
using domain::value_object::Utf8ByteToCodepoint;
using domain::value_object::Utf8ByteToUtf16;
using domain::value_object::Utf8SequenceLength;

}  // namespace infrastructure::common
