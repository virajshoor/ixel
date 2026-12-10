#pragma once

#include <QTextFormat>

namespace MediaFormat {

constexpr int VideoObjectType = QTextFormat::UserObject + 1;
constexpr int VideoPathProperty = QTextFormat::UserProperty + 1;
constexpr int VideoTitleProperty = QTextFormat::UserProperty + 2;
constexpr int MediaWidthProperty = QTextFormat::UserProperty + 3;
constexpr int MediaHeightProperty = QTextFormat::UserProperty + 4;
constexpr int ObjectReplacement = 0xfffc;

} // namespace MediaFormat
