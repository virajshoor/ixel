#include "annotationobject.h"

#include "mediaformat.h"

#include <QPainter>
#include <QPainterPath>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextFragment>

namespace {

int kindOf(const QTextFormat &format) {
    return format.property(MediaFormat::AnnotationKindProperty).toInt();
}

QString annotationText(const QTextFormat &format) {
    return format.property(MediaFormat::AnnotationTextProperty).toString();
}

int footnoteOrdinal(QTextDocument *document, int position, const QTextFormat &format) {
    if (!document || position < 0)
        return qMax(1, format.property(MediaFormat::AnnotationIdProperty).toInt());
    int ordinal = 0;
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid() || fragment.charFormat().objectType() != MediaFormat::AnnotationObjectType
                || fragment.charFormat().property(MediaFormat::AnnotationKindProperty).toInt() != MediaFormat::FootnoteAnnotation)
                continue;
            if (fragment.position() > position)
                return qMax(1, ordinal);
            ++ordinal;
            if (fragment.position() == position)
                return ordinal;
        }
    }
    return qMax(1, ordinal);
}

} // namespace

QString AnnotationObject::displayText(const QTextFormat &format) {
    switch (kindOf(format)) {
    case MediaFormat::CommentAnnotation:
        return QStringLiteral("comment");
    case MediaFormat::FootnoteAnnotation: {
        const int id = format.property(MediaFormat::AnnotationIdProperty).toInt();
        return QString::number(qMax(1, id));
    }
    case MediaFormat::CitationAnnotation:
        return annotationText(format);
    case MediaFormat::EquationAnnotation:
        return annotationText(format);
    default:
        return QStringLiteral("note");
    }
}

QString AnnotationObject::displayText(const QTextFormat &format, QTextDocument *document, int position) {
    if (kindOf(format) == MediaFormat::FootnoteAnnotation)
        return QString::number(footnoteOrdinal(document, position, format));
    return displayText(format);
}

QSizeF AnnotationObject::intrinsicSize(QTextDocument *document, int position, const QTextFormat &format) {
    const int kind = kindOf(format);
    if (kind == MediaFormat::CommentAnnotation)
        return {24.0, 18.0};
    if (kind == MediaFormat::FootnoteAnnotation)
        return {qMax(10.0, 8.0 + displayText(format, document, position).size() * 5.5), 13.0};
    if (kind == MediaFormat::EquationAnnotation)
        return {qMax(34.0, displayText(format).size() * 7.0 + 14.0), 20.0};
    return {qMax(36.0, displayText(format).size() * 6.2 + 14.0), 19.0};
}

void AnnotationObject::drawObject(QPainter *painter, const QRectF &rect, QTextDocument *document, int position, const QTextFormat &format) {
    if (!painter)
        return;
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    const int kind = kindOf(format);
    const QString text = displayText(format, document, position);

    if (kind == MediaFormat::FootnoteAnnotation) {
        QFont font = painter->font();
        font.setPointSizeF(qMax(7.0, painter->font().pointSizeF() * 0.72));
        painter->setFont(font);
        painter->setPen(QColor("#4f46e5"));
        painter->drawText(rect, Qt::AlignCenter, text);
        painter->restore();
        return;
    }

    if (kind == MediaFormat::EquationAnnotation) {
        painter->setPen(QColor("#20242c"));
        QFont font(QStringLiteral("Serif"));
        font.setItalic(true);
        font.setPointSizeF(10.5);
        painter->setFont(font);
        painter->drawText(rect.adjusted(5, 0, -5, 0), Qt::AlignVCenter | Qt::AlignLeft,
                          painter->fontMetrics().elidedText(text, Qt::ElideRight, qMax<qreal>(20, rect.width() - 10)));
        painter->restore();
        return;
    }

    const QColor fill = kind == MediaFormat::CommentAnnotation ? QColor("#fef3c7") : QColor("#eef2ff");
    const QColor border = kind == MediaFormat::CommentAnnotation ? QColor("#d97706") : QColor("#6366f1");
    const QColor ink = kind == MediaFormat::CommentAnnotation ? QColor("#78350f") : QColor("#312e81");
    painter->setPen(Qt::NoPen);
    painter->setBrush(fill);
    painter->drawRoundedRect(rect.adjusted(0.5, 0.5, -0.5, -0.5), 7, 7);
    painter->setPen(QPen(border, 1));
    painter->setBrush(Qt::NoBrush);
    painter->drawRoundedRect(rect.adjusted(0.5, 0.5, -0.5, -0.5), 7, 7);

    painter->setPen(ink);
    QFont font = painter->font();
    font.setPointSizeF(8.5);
    font.setWeight(QFont::DemiBold);
    painter->setFont(font);
    const QString label = kind == MediaFormat::CommentAnnotation ? QStringLiteral("💬") : text;
    painter->drawText(rect.adjusted(4, 0, -4, -1), Qt::AlignCenter,
                      painter->fontMetrics().elidedText(label, Qt::ElideRight, qMax<qreal>(14, rect.width() - 8)));
    painter->restore();
}
