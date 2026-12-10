#pragma once

#include <QObject>
#include <QTextObjectInterface>

// Draws an embedded video as a real document object. The editor and the PDF
// exporter use the same painter, so the page preview and the export agree.
class VideoObject : public QObject, public QTextObjectInterface {
    Q_OBJECT
    Q_INTERFACES(QTextObjectInterface)

public:
    explicit VideoObject(QObject *parent = nullptr) : QObject(parent) {}

    QSizeF intrinsicSize(QTextDocument *doc, int posInDocument, const QTextFormat &format) override;
    void drawObject(QPainter *painter, const QRectF &rect, QTextDocument *doc, int posInDocument, const QTextFormat &format) override;
};
