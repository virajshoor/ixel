#pragma once

#include <QTextFormat>

namespace MediaFormat {

constexpr int VideoObjectType = QTextFormat::UserObject + 1;
constexpr int AnnotationObjectType = QTextFormat::UserObject + 2;

constexpr int VideoPathProperty = QTextFormat::UserProperty + 1;
constexpr int VideoTitleProperty = QTextFormat::UserProperty + 2;
constexpr int MediaWidthProperty = QTextFormat::UserProperty + 3;
constexpr int MediaHeightProperty = QTextFormat::UserProperty + 4;
constexpr int AnnotationKindProperty = QTextFormat::UserProperty + 5;
constexpr int AnnotationIdProperty = QTextFormat::UserProperty + 6;
constexpr int AnnotationTextProperty = QTextFormat::UserProperty + 7;
constexpr int AnnotationAuthorProperty = QTextFormat::UserProperty + 8;
constexpr int AnnotationDateProperty = QTextFormat::UserProperty + 9;
constexpr int AnnotationKeyProperty = QTextFormat::UserProperty + 10;
constexpr int AnnotationTitleProperty = QTextFormat::UserProperty + 11;

constexpr int CommentAnnotation = 1;
constexpr int FootnoteAnnotation = 2;
constexpr int CitationAnnotation = 3;
constexpr int EquationAnnotation = 4;
constexpr int EndnoteAnnotation = 5;

constexpr int ObjectReplacement = 0xfffc;

} // namespace MediaFormat
