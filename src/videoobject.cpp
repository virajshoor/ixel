#include "videoobject.h"

#include "mediaformat.h"

#include <QFileInfo>
#include <QPainter>
#include <QPainterPath>
#include <QTextDocument>

namespace {
QSizeF requestedSize(const QTextFormat &format) {
    const double width = format.property(MediaFormat::MediaWidthProperty).toDouble();
    const double height = format.property(MediaFormat::MediaHeightProperty).toDouble();
    if (width > 0 && height > 0)
        return {width, height};
    if (width > 0)
        return {width, width * 9.0 / 16.0};
    return {480.0, 270.0};
}
} // namespace

QSizeF VideoObject::intrinsicSize(QTextDocument *, int, const QTextFormat &format) {
    return requestedSize(format);
}

void VideoObject::drawObject(QPainter *painter, const QRectF &rect, QTextDocument *, int, const QTextFormat &format) {
    if (!painter)
        return;
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);

    QPainterPath clip;
    clip.addRoundedRect(rect.adjusted(0.5, 0.5, -0.5, -0.5), 10, 10);
    painter->setClipPath(clip);

    QLinearGradient gradient(rect.topLeft(), rect.bottomRight());
    gradient.setColorAt(0, QColor("#182231"));
    gradient.setColorAt(1, QColor("#080b11"));
    painter->fillRect(rect, gradient);

    // Fine vertical scan lines make the object unmistakably media rather than
    // a black image, without depending on an icon theme or bundled assets.
    painter->setPen(QPen(QColor(255, 255, 255, 9), 1));
    for (qreal y = rect.top() + 7; y < rect.bottom(); y += 7)
        painter->drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));

    const qreal diameter = qMin(rect.width(), rect.height()) * 0.27;
    QRectF badge(0, 0, diameter, diameter);
    badge.moveCenter(rect.center() - QPointF(0, rect.height() * 0.06));
    painter->setPen(Qt::NoPen);
    painter->setBrush(QColor(255, 255, 255, 34));
    painter->drawEllipse(badge);
    painter->setBrush(QColor("#7dd3fc"));
    QPainterPath play;
    const qreal radius = diameter * 0.24;
    play.moveTo(badge.center().x() - radius * 0.45, badge.center().y() - radius);
    play.lineTo(badge.center().x() - radius * 0.45, badge.center().y() + radius);
    play.lineTo(badge.center().x() + radius, badge.center().y());
    play.closeSubpath();
    painter->drawPath(play);

    QString title = format.property(MediaFormat::VideoTitleProperty).toString();
    if (title.isEmpty())
        title = QFileInfo(format.property(MediaFormat::VideoPathProperty).toString()).fileName();
    if (title.isEmpty())
        title = QStringLiteral("Video");

    QFont font = painter->font();
    font.setPointSizeF(10);
    font.setWeight(QFont::DemiBold);
    painter->setFont(font);
    painter->setPen(QColor("#e5eefc"));
    const QRectF labelRect = rect.adjusted(14, 0, -14, -12);
    painter->drawText(labelRect, Qt::AlignLeft | Qt::AlignBottom | Qt::TextSingleLine,
                      painter->fontMetrics().elidedText(title, Qt::ElideMiddle, qMax<qreal>(40, labelRect.width())));

    painter->setClipping(false);
    painter->setPen(QPen(QColor(255, 255, 255, 60), 1));
    painter->setBrush(Qt::NoBrush);
    painter->drawRoundedRect(rect.adjusted(0.5, 0.5, -0.5, -0.5), 10, 10);
    painter->restore();
}
