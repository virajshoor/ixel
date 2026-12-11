#include "annotationdata.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QTextBlock>
#include <QTextCursor>

namespace {

constexpr ushort MarkerBegin = 0xe100;
constexpr ushort MarkerEnd = 0xe101;
const QString MarkerPrefix = QStringLiteral("IXELA1.");

} // namespace

namespace MediaFormat {

Annotation annotationFromFormat(const QTextCharFormat &format) {
    Annotation annotation;
    annotation.kind = format.property(AnnotationKindProperty).toInt();
    annotation.id = format.property(AnnotationIdProperty).toInt();
    annotation.text = format.property(AnnotationTextProperty).toString();
    annotation.author = format.property(AnnotationAuthorProperty).toString();
    annotation.date = format.property(AnnotationDateProperty).toString();
    annotation.key = format.property(AnnotationKeyProperty).toString();
    annotation.title = format.property(AnnotationTitleProperty).toString();
    return annotation;
}

QTextCharFormat annotationFormat(const Annotation &annotation) {
    QTextCharFormat format;
    format.setObjectType(AnnotationObjectType);
    format.setProperty(AnnotationKindProperty, annotation.kind);
    format.setProperty(AnnotationIdProperty, annotation.id);
    format.setProperty(AnnotationTextProperty, annotation.text);
    if (!annotation.author.isEmpty())
        format.setProperty(AnnotationAuthorProperty, annotation.author);
    if (!annotation.date.isEmpty())
        format.setProperty(AnnotationDateProperty, annotation.date);
    if (!annotation.key.isEmpty())
        format.setProperty(AnnotationKeyProperty, annotation.key);
    if (!annotation.title.isEmpty())
        format.setProperty(AnnotationTitleProperty, annotation.title);
    return format;
}

QString annotationMarker(const Annotation &annotation) {
    QJsonObject json;
    json.insert(QStringLiteral("kind"), annotation.kind);
    json.insert(QStringLiteral("id"), annotation.id);
    json.insert(QStringLiteral("text"), annotation.text);
    if (!annotation.author.isEmpty())
        json.insert(QStringLiteral("author"), annotation.author);
    if (!annotation.date.isEmpty())
        json.insert(QStringLiteral("date"), annotation.date);
    if (!annotation.key.isEmpty())
        json.insert(QStringLiteral("key"), annotation.key);
    if (!annotation.title.isEmpty())
        json.insert(QStringLiteral("title"), annotation.title);
    const QByteArray payload = QJsonDocument(json).toJson(QJsonDocument::Compact)
        .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    return QChar(MarkerBegin) + MarkerPrefix + QString::fromLatin1(payload) + QChar(MarkerEnd);
}

bool annotationFromMarker(const QString &marker, Annotation *annotation) {
    if (!marker.startsWith(QChar(MarkerBegin)) || !marker.endsWith(QChar(MarkerEnd)))
        return false;
    const QString body = marker.mid(1, marker.size() - 2);
    if (!body.startsWith(MarkerPrefix))
        return false;
    QByteArray payload = body.mid(MarkerPrefix.size()).toLatin1();
    while (payload.size() % 4)
        payload += '=';
    const QByteArray jsonBytes = QByteArray::fromBase64(payload, QByteArray::Base64UrlEncoding);
    const QJsonDocument document = QJsonDocument::fromJson(jsonBytes);
    if (!document.isObject())
        return false;
    const QJsonObject json = document.object();
    const int kind = json.value(QStringLiteral("kind")).toInt();
    const int id = json.value(QStringLiteral("id")).toInt();
    const bool validKind = kind == CommentAnnotation || kind == FootnoteAnnotation || kind == EndnoteAnnotation || kind == CitationAnnotation || kind == EquationAnnotation;
    const bool validId = (kind == FootnoteAnnotation || kind == EndnoteAnnotation) ? id > 0 : id >= 0;
    if (!validKind || !validId)
        return false;
    annotation->kind = kind;
    annotation->id = id;
    annotation->text = json.value(QStringLiteral("text")).toString();
    annotation->author = json.value(QStringLiteral("author")).toString();
    annotation->date = json.value(QStringLiteral("date")).toString();
    annotation->key = json.value(QStringLiteral("key")).toString();
    annotation->title = json.value(QStringLiteral("title")).toString();
    return true;
}

int restoreAnnotationObjects(QTextDocument *document) {
    struct MarkerAt {
        int position = 0;
        int length = 0;
        Annotation annotation;
    };
    QList<MarkerAt> markers;
    const QChar begin(MarkerBegin);
    const QChar end(MarkerEnd);
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
        const QString text = block.text();
        int from = 0;
        while (true) {
            const int start = text.indexOf(begin, from);
            if (start < 0)
                break;
            const int finish = text.indexOf(end, start + 1);
            if (finish < 0)
                break;
            Annotation annotation;
            const QString marker = text.mid(start, finish - start + 1);
            if (annotationFromMarker(marker, &annotation))
                markers.append({block.position() + start, int(marker.size()), annotation});
            from = finish + 1;
        }
    }

    for (int i = markers.size() - 1; i >= 0; --i) {
        const MarkerAt &marker = markers.at(i);
        QTextCursor cursor(document);
        cursor.setPosition(marker.position);
        cursor.setPosition(marker.position + marker.length, QTextCursor::KeepAnchor);
        cursor.insertText(QString(QChar(ObjectReplacement)), annotationFormat(marker.annotation));
    }
    return markers.size();
}

} // namespace MediaFormat
