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

void useFittingFont(QPainter *painter, QFont font, const QString &text, qreal width) {
    painter->setFont(font);
    for (int step = 0; step < 8 && painter->fontMetrics().horizontalAdvance(text) > width; ++step) {
        const qreal size = font.pointSizeF();
        if (size <= 6.0)
            break;
        font.setPointSizeF(qMax(6.0, size * 0.88));
        painter->setFont(font);
    }
}

bool isNoteKind(int kind) {
    return kind == MediaFormat::FootnoteAnnotation || kind == MediaFormat::EndnoteAnnotation;
}

int noteOrdinal(QTextDocument *document, int position, const QTextFormat &format) {
    const int kind = kindOf(format);
    if (!document || position < 0)
        return qMax(1, format.property(MediaFormat::AnnotationIdProperty).toInt());
    int ordinal = 0;
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid() || fragment.charFormat().objectType() != MediaFormat::AnnotationObjectType
                || fragment.charFormat().property(MediaFormat::AnnotationKindProperty).toInt() != kind)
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

QString romanNumeral(int value) {
    static const QVector<QPair<int, QString>> parts{
        {1000, QStringLiteral("m")}, {900, QStringLiteral("cm")}, {500, QStringLiteral("d")}, {400, QStringLiteral("cd")},
        {100, QStringLiteral("c")}, {90, QStringLiteral("xc")}, {50, QStringLiteral("l")}, {40, QStringLiteral("xl")},
        {10, QStringLiteral("x")}, {9, QStringLiteral("ix")}, {5, QStringLiteral("v")}, {4, QStringLiteral("iv")},
        {1, QStringLiteral("i")},
    };
    QString result;
    value = qMax(1, value);
    for (const auto &part : parts) {
        while (value >= part.first) {
            result += part.second;
            value -= part.first;
        }
    }
    return result;
}

} // namespace

QString AnnotationObject::displayText(const QTextFormat &format) {
    switch (kindOf(format)) {
    case MediaFormat::CommentAnnotation:
        return QStringLiteral("comment");
    case MediaFormat::FootnoteAnnotation:
    case MediaFormat::EndnoteAnnotation: {
        const int id = format.property(MediaFormat::AnnotationIdProperty).toInt();
        const int number = qMax(1, id);
        return kindOf(format) == MediaFormat::EndnoteAnnotation ? romanNumeral(number) : QString::number(number);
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
    const int kind = kindOf(format);
    if (kind == MediaFormat::FootnoteAnnotation)
        return QString::number(noteOrdinal(document, position, format));
    if (kind == MediaFormat::EndnoteAnnotation)
        return romanNumeral(noteOrdinal(document, position, format));
    return displayText(format);
}

QSizeF AnnotationObject::intrinsicSize(QTextDocument *document, int position, const QTextFormat &format) {
    const int kind = kindOf(format);
    if (kind == MediaFormat::CommentAnnotation)
        return {24.0, 18.0};
    if (isNoteKind(kind))
        return {qMax(10.0, 8.0 + displayText(format, document, position).size() * 5.5), 13.0};
    if (kind == MediaFormat::EquationAnnotation) {
        QFont font(QStringLiteral("Serif"));
        font.setItalic(true);
        font.setPointSizeF(10.5);
        return {qMax(34.0, QFontMetricsF(font).horizontalAdvance(displayText(format)) + 16.0), 20.0};
    }
    QFont font;
    font.setPointSizeF(8.5);
    font.setWeight(QFont::DemiBold);
    return {qMax(36.0, QFontMetricsF(font).horizontalAdvance(displayText(format)) + 16.0), 19.0};
}

void AnnotationObject::drawObject(QPainter *painter, const QRectF &rect, QTextDocument *document, int position, const QTextFormat &format) {
    if (!painter)
        return;
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    const int kind = kindOf(format);
    const QString text = displayText(format, document, position);

    if (isNoteKind(kind)) {
        QFont font = painter->font();
        font.setPointSizeF(qMax(7.0, painter->font().pointSizeF() * 0.72));
        painter->setFont(font);
        painter->setPen(QColor(kind == MediaFormat::EndnoteAnnotation ? "#0f766e" : "#4f46e5"));
        painter->drawText(rect, Qt::AlignCenter, text);
        painter->restore();
        return;
    }

    if (kind == MediaFormat::EquationAnnotation) {
        painter->setPen(QColor("#20242c"));
        QFont font(QStringLiteral("Serif"));
        font.setItalic(true);
        font.setPointSizeF(10.5);
        useFittingFont(painter, font, text, qMax<qreal>(20, rect.width() - 10));
        painter->drawText(rect.adjusted(5, 0, -5, 0), Qt::AlignVCenter | Qt::AlignLeft, text);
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
    const QString label = kind == MediaFormat::CommentAnnotation ? QStringLiteral("💬") : text;
    useFittingFont(painter, font, label, qMax<qreal>(14, rect.width() - 8));
    painter->drawText(rect.adjusted(4, 0, -4, -1), Qt::AlignCenter, label);
    painter->restore();
}
