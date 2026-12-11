#pragma once

#include "mediaformat.h"

#include <QTextCharFormat>
#include <QTextDocument>

namespace MediaFormat {

struct Annotation {
    int kind = 0;
    int id = 0;
    QString text;
    QString author;
    QString date;
    QString key;
    QString title;
};

Annotation annotationFromFormat(const QTextCharFormat &format);
QTextCharFormat annotationFormat(const Annotation &annotation);
QString annotationMarker(const Annotation &annotation);
bool annotationFromMarker(const QString &marker, Annotation *annotation);
int restoreAnnotationObjects(QTextDocument *document);

} // namespace MediaFormat
