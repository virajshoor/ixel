#include "revisiondata.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextFragment>

namespace {

constexpr ushort MarkerBegin = 0xe110;
constexpr ushort MarkerPayloadEnd = 0xe111;
constexpr ushort MarkerRangeEnd = 0xe112;
const QString MarkerPrefix = QStringLiteral("IXELR1.");

void applyRevisionFormat(QTextDocument *document, int position, int length, const RevisionFormat::Info &info,
                         const QString &author, const QString &date) {
    struct Part {
        int position = 0;
        int length = 0;
        QTextCharFormat format;
    };
    QList<Part> parts;
    const int end = position + length;
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
        if (block.position() + block.length() < position)
            continue;
        if (block.position() >= end)
            break;
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid())
                continue;
            const int start = qMax(position, fragment.position());
            const int stop = qMin(end, fragment.position() + fragment.length());
            if (start < stop)
                parts.append({start, stop - start, fragment.charFormat()});
        }
    }
    for (const Part &part : parts) {
        const QTextCharFormat format = RevisionFormat::revisionFormat(
            part.format, info.type, info.id, author, date);
        QTextCursor cursor(document);
        cursor.setPosition(part.position);
        cursor.setPosition(part.position + part.length, QTextCursor::KeepAnchor);
        cursor.setCharFormat(format);
    }
}

} // namespace

namespace RevisionFormat {

QString revisionStartMarker(const Info &info) {
    QJsonObject json;
    json.insert(QStringLiteral("type"), info.type);
    json.insert(QStringLiteral("id"), info.id);
    json.insert(QStringLiteral("author"), info.author);
    json.insert(QStringLiteral("date"), info.date);
    const QByteArray payload = QJsonDocument(json).toJson(QJsonDocument::Compact)
        .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    return QChar(MarkerBegin) + MarkerPrefix + QString::fromLatin1(payload) + QChar(MarkerPayloadEnd);
}

QString revisionEndMarker() {
    return QString(QChar(MarkerRangeEnd));
}

bool revisionFromMarker(const QString &marker, Info *info) {
    if (!marker.startsWith(QChar(MarkerBegin)) || !marker.endsWith(QChar(MarkerPayloadEnd)))
        return false;
    const QString body = marker.mid(1, marker.size() - 2);
    if (!body.startsWith(MarkerPrefix))
        return false;
    QByteArray payload = body.mid(MarkerPrefix.size()).toLatin1();
    while (payload.size() % 4)
        payload += '=';
    const QJsonDocument document = QJsonDocument::fromJson(QByteArray::fromBase64(payload, QByteArray::Base64UrlEncoding));
    if (!document.isObject())
        return false;
    const QJsonObject json = document.object();
    const int type = json.value(QStringLiteral("type")).toInt();
    if (type != Insertion && type != Deletion)
        return false;
    info->type = type;
    info->id = json.value(QStringLiteral("id")).toInt();
    info->author = json.value(QStringLiteral("author")).toString();
    info->date = json.value(QStringLiteral("date")).toString();
    return true;
}

int restoreRevisionRanges(QTextDocument *document) {
    if (!document)
        return 0;

    struct Range {
        int start = 0;
        int markerLength = 0;
        int endMarker = 0;
        int contentLength = 0;
        Info info;
    };

    QList<Range> ranges;
    const QString raw = document->toRawText();
    const QChar begin(MarkerBegin);
    const QChar payloadEnd(MarkerPayloadEnd);
    const QChar rangeEnd(MarkerRangeEnd);
    int from = 0;
    while (true) {
        const int start = raw.indexOf(begin, from);
        if (start < 0)
            break;
        const int payloadFinish = raw.indexOf(payloadEnd, start + 1);
        if (payloadFinish < 0)
            break;
        const QString marker = raw.mid(start, payloadFinish - start + 1);
        Info info;
        if (!revisionFromMarker(marker, &info)) {
            from = payloadFinish + 1;
            continue;
        }
        const int end = raw.indexOf(rangeEnd, payloadFinish + 1);
        if (end < 0)
            break;
        const int contentLength = end - (payloadFinish + 1);
        if (contentLength > 0)
            ranges.append({start, int(marker.size()), end, contentLength, info});
        from = end + 1;
    }

    for (int i = ranges.size() - 1; i >= 0; --i) {
        const Range &range = ranges.at(i);
        QTextCursor cursor(document);
        cursor.setPosition(range.endMarker);
        cursor.setPosition(range.endMarker + 1, QTextCursor::KeepAnchor);
        cursor.removeSelectedText();

        cursor.setPosition(range.start);
        cursor.setPosition(range.start + range.markerLength, QTextCursor::KeepAnchor);
        cursor.removeSelectedText();

        applyRevisionFormat(document, range.start, range.contentLength, range.info,
                            range.info.author.isEmpty() ? revisionAuthor() : range.info.author,
                            range.info.date.isEmpty() ? revisionDate() : range.info.date);
    }
    return ranges.size();
}

} // namespace RevisionFormat
