#pragma once

#include <QObject>
#include <QTextObjectInterface>

// Draws small semantic document objects such as comments, footnotes,
// citations, and equations. The same painter is used by the editor and PDF
// exporter, so exports keep a visible representation of every object.
class AnnotationObject : public QObject, public QTextObjectInterface {
    Q_OBJECT
    Q_INTERFACES(QTextObjectInterface)

public:
    explicit AnnotationObject(QObject *parent = nullptr) : QObject(parent) {}

    QSizeF intrinsicSize(QTextDocument *doc, int posInDocument, const QTextFormat &format) override;
    void drawObject(QPainter *painter, const QRectF &rect, QTextDocument *doc, int posInDocument, const QTextFormat &format) override;

    static QString displayText(const QTextFormat &format);
    static QString displayText(const QTextFormat &format, QTextDocument *document, int position);
};
