#include "documentio.h"

#include "legacydoc.h"
#include "annotationdata.h"
#include "mediaformat.h"
#include "revisiondata.h"
#include "revisionformat.h"
#include "ziputils.h"

#include <QAbstractTextDocumentLayout>
#include <QBuffer>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDomDocument>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QHash>
#include <QSet>
#include <QImage>
#include <QMap>
#include <QPageLayout>
#include <QPageSize>
#include <QPdfWriter>
#include <QPainter>
#include <QPainterPath>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextDocumentFragment>
#include <QTextFrame>
#include <QTextImageFormat>
#include <QTextList>
#include <QTextTable>
#include <QSet>
#include <algorithm>
#include <functional>
#include <QUrl>
#include <QtMath>

namespace {

using MediaFormat::VideoPathProperty;
using MediaFormat::VideoTitleProperty;

QString xmlEscape(const QString &text) {
    QString escaped = text;
    escaped.replace('&', "&amp;");
    escaped.replace('<', "&lt;");
    escaped.replace('>', "&gt;");
    escaped.replace('"', "&quot;");
    return escaped;
}

QString htmlEscape(const QString &text) {
    QString escaped = text;
    escaped.replace('&', "&amp;");
    escaped.replace('<', "&lt;");
    escaped.replace('>', "&gt;");
    escaped.replace('\"', "&quot;");
    return escaped;
}

QString colorName(const QColor &color) {
    return color.isValid() ? color.name(QColor::HexRgb).mid(1).toUpper() : QString();
}

QImage resourceImage(QTextDocument *document, const QString &name) {
    const QVariant resource = document->resource(QTextDocument::ImageResource, QUrl(name));
    if (resource.canConvert<QImage>())
        return resource.value<QImage>();
    if (resource.canConvert<QPixmap>())
        return resource.value<QPixmap>().toImage();
    return {};
}

QByteArray pngBytes(const QImage &image) {
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return bytes;
}

QString alignmentValue(Qt::Alignment alignment) {
    if (alignment & Qt::AlignHCenter)
        return "center";
    if (alignment & Qt::AlignRight)
        return "right";
    if (alignment & Qt::AlignJustify)
        return "both";
    return {};
}

QString runProperties(const QTextCharFormat &inputFormat) {
    QTextCharFormat format = inputFormat;
    RevisionFormat::restoreVisualProperties(&format);
    QString properties;
    const QString family = format.fontFamilies().toStringList().value(0);
    if (!family.isEmpty())
        properties += "<w:rFonts w:ascii=\"" + xmlEscape(family) + "\" w:hAnsi=\"" + xmlEscape(family) + "\" w:cs=\"" + xmlEscape(family) + "\"/>";
    if (format.fontWeight() >= QFont::Bold)
        properties += "<w:b/><w:bCs/>";
    if (format.fontItalic())
        properties += "<w:i/><w:iCs/>";
    if (format.fontUnderline())
        properties += "<w:u w:val=\"single\"/>";
    if (format.fontStrikeOut())
        properties += "<w:strike/>";
    if (format.fontPointSize() > 0) {
        const int halfPoints = qRound(format.fontPointSize() * 2);
        properties += "<w:sz w:val=\"" + QString::number(halfPoints) + "\"/><w:szCs w:val=\"" + QString::number(halfPoints) + "\"/>";
    }
    if (format.foreground().style() != Qt::NoBrush) {
        const QString color = colorName(format.foreground().color());
        if (!color.isEmpty())
            properties += "<w:color w:val=\"" + color + "\"/>";
    }
    if (format.background().style() != Qt::NoBrush) {
        const QString color = colorName(format.background().color());
        if (!color.isEmpty())
            properties += "<w:shd w:val=\"clear\" w:color=\"auto\" w:fill=\"" + color + "\"/>";
    }
    if (format.verticalAlignment() == QTextCharFormat::AlignSuperScript)
        properties += "<w:vertAlign w:val=\"superscript\"/>";
    else if (format.verticalAlignment() == QTextCharFormat::AlignSubScript)
        properties += "<w:vertAlign w:val=\"subscript\"/>";
    return properties.isEmpty() ? QString() : "<w:rPr>" + properties + "</w:rPr>";
}

int inferredHeadingLevel(const QTextBlock &block) {
    const int explicitLevel = block.blockFormat().headingLevel();
    if (explicitLevel > 0)
        return explicitLevel;
    for (auto it = block.begin(); !it.atEnd(); ++it) {
        const QTextFragment fragment = it.fragment();
        if (!fragment.isValid() || fragment.text().trimmed().isEmpty())
            continue;
        const QTextCharFormat format = fragment.charFormat();
        const double size = format.fontPointSize();
        if (format.fontWeight() >= QFont::Bold && size >= 22)
            return 1;
        if (format.fontWeight() >= QFont::Bold && size >= 16)
            return 2;
        if (format.fontWeight() >= QFont::Bold && size >= 13)
            return 3;
        break;
    }
    return 0;
}

struct DocxWriteContext {
    QHash<QString, QByteArray> files;
    QString relationships;
    QList<MediaFormat::Annotation> comments;
    QList<MediaFormat::Annotation> footnotes;
    QList<MediaFormat::Annotation> endnotes;
    QList<MediaFormat::Annotation> citations;
    QSet<int> commentIds;
    QSet<int> footnoteIds;
    QSet<int> endnoteIds;
    QHash<QString, int> citationIndexes;
    int imageIndex = 1;
    int sdtIndex = 1;
    int videoIndex = 1;
    int relationshipIndex = 10;
    int revisionIndex = 1;
    bool usesNumbering = false;
    bool usesRevisions = false;
    QSet<QString> videoExtensions;
};

QString imageRun(DocxWriteContext *context, QTextDocument *document, const QTextImageFormat &format) {
    const QImage image = resourceImage(document, format.name());
    if (image.isNull())
        return {};
    const QString fileName = "image" + QString::number(context->imageIndex) + ".png";
    const QString relationship = "rId" + QString::number(context->relationshipIndex++);
    context->files.insert("word/media/" + fileName, pngBytes(image));
    context->relationships += "<Relationship Id=\"" + relationship + "\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/image\" Target=\"media/" + fileName + "\"/>";

    double width = format.width() > 0 ? format.width() : image.width();
    double height = format.height() > 0 ? format.height() : image.height();
    if (width <= 0)
        width = 320;
    if (height <= 0)
        height = width * image.height() / qMax(1, image.width());
    const int cx = qRound(width * 9525);
    const int cy = qRound(height * 9525);
    const int id = context->imageIndex + 100;
    ++context->imageIndex;

    return "<w:r><w:drawing><wp:inline distT=\"0\" distB=\"0\" distL=\"0\" distR=\"0\">"
           "<wp:extent cx=\"" + QString::number(cx) + "\" cy=\"" + QString::number(cy) + "\"/>"
           "<wp:effectExtent l=\"0\" t=\"0\" r=\"0\" b=\"0\"/>"
           "<wp:docPr id=\"" + QString::number(id) + "\" name=\"Picture " + QString::number(id) + "\"/>"
           "<wp:cNvGraphicFramePr><a:graphicFrameLocks noChangeAspect=\"1\"/></wp:cNvGraphicFramePr>"
           "<a:graphic><a:graphicData uri=\"http://schemas.openxmlformats.org/drawingml/2006/picture\"><pic:pic>"
           "<pic:nvPicPr><pic:cNvPr id=\"" + QString::number(id) + "\" name=\"" + xmlEscape(fileName) + "\"/><pic:cNvPicPr/></pic:nvPicPr>"
           "<pic:blipFill><a:blip r:embed=\"" + relationship + "\"/><a:stretch><a:fillRect/></a:stretch></pic:blipFill>"
           "<pic:spPr><a:xfrm><a:off x=\"0\" y=\"0\"/><a:ext cx=\"" + QString::number(cx) + "\" cy=\"" + QString::number(cy) + "\"/></a:xfrm>"
           "<a:prstGeom prst=\"rect\"><a:avLst/></a:prstGeom></pic:spPr></pic:pic>"
           "</a:graphicData></a:graphic></wp:inline></w:drawing></w:r>";
}

QString textRun(const QTextCharFormat &format, const QString &text, bool deleted = false);

QByteArray videoPosterBytes(int width, int height, const QString &title) {
    width = qBound(160, width, 960);
    height = qBound(90, height, 540);
    QImage image(width, height, QImage::Format_ARGB32);
    image.fill(QColor("#080b11"));
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, true);
    QLinearGradient gradient(0, 0, width, height);
    gradient.setColorAt(0, QColor("#182231"));
    gradient.setColorAt(1, QColor("#080b11"));
    painter.fillRect(image.rect(), gradient);

    const qreal diameter = qMin(width, height) * 0.27;
    QRectF badge(0, 0, diameter, diameter);
    badge.moveCenter(QPointF(width / 2.0, height / 2.0 - height * 0.06));
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(255, 255, 255, 34));
    painter.drawEllipse(badge);
    painter.setBrush(QColor("#7dd3fc"));
    QPainterPath play;
    const qreal radius = diameter * 0.24;
    play.moveTo(badge.center().x() - radius * 0.45, badge.center().y() - radius);
    play.lineTo(badge.center().x() - radius * 0.45, badge.center().y() + radius);
    play.lineTo(badge.center().x() + radius, badge.center().y());
    play.closeSubpath();
    painter.drawPath(play);

    painter.setPen(QColor("#e5eefc"));
    QFont font = painter.font();
    font.setPointSizeF(qMax(8.0, width / 48.0));
    font.setWeight(QFont::DemiBold);
    painter.setFont(font);
    painter.drawText(QRectF(14, 0, width - 28, height - 12), Qt::AlignLeft | Qt::AlignBottom | Qt::TextSingleLine,
                     painter.fontMetrics().elidedText(title, Qt::ElideMiddle, qMax(40, width - 28)));
    painter.end();
    return pngBytes(image);
}

QString videoContentType(const QString &extension) {
    if (extension == "mp4" || extension == "m4v")
        return QStringLiteral("video/mp4");
    if (extension == "mov")
        return QStringLiteral("video/quicktime");
    if (extension == "webm")
        return QStringLiteral("video/webm");
    if (extension == "mkv")
        return QStringLiteral("video/x-matroska");
    if (extension == "avi")
        return QStringLiteral("video/x-msvideo");
    return QStringLiteral("application/octet-stream");
}

QString videoRun(DocxWriteContext *context, const QTextCharFormat &format) {
    const QString path = format.property(VideoPathProperty).toString();
    QFile input(path);
    if (path.isEmpty() || !input.open(QIODevice::ReadOnly))
        return textRun(format, QStringLiteral("[Video: missing source]"));

    QString title = format.property(VideoTitleProperty).toString();
    if (title.isEmpty())
        title = QFileInfo(path).fileName();
    QString extension = QFileInfo(path).suffix().toLower();
    if (extension.isEmpty())
        extension = QStringLiteral("mp4");
    const int index = context->videoIndex++;
    const QString videoName = "video" + QString::number(index) + "." + extension;
    const QString posterName = "video-poster" + QString::number(index) + ".png";
    const QString movieRelationship = "rId" + QString::number(context->relationshipIndex++);
    const QString posterRelationship = "rId" + QString::number(context->relationshipIndex++);
    context->files.insert("word/media/" + videoName, input.readAll());
    double width = format.property(MediaFormat::MediaWidthProperty).toDouble();
    double height = format.property(MediaFormat::MediaHeightProperty).toDouble();
    if (width <= 0)
        width = 480;
    if (height <= 0)
        height = width * 9.0 / 16.0;
    context->files.insert("word/media/" + posterName, videoPosterBytes(qRound(width), qRound(height), title));
    context->videoExtensions.insert(extension);
    context->relationships += "<Relationship Id=\"" + movieRelationship + "\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/movie\" Target=\"media/" + videoName + "\"/>";
    context->relationships += "<Relationship Id=\"" + posterRelationship + "\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/image\" Target=\"media/" + posterName + "\"/>";

    const QString shapeId = "_ixel_video_" + QString::number(index);
    return "<w:r><w:pict><v:shape id=\"" + shapeId + "\" type=\"#_x0000_t75\" style=\"width:" + QString::number(width, 'f', 1)
        + "px;height:" + QString::number(height, 'f', 1) + "px\" o:spid=\"" + shapeId + "\">"
        + "<w:movie r:id=\"" + movieRelationship + "\"/>"
        + "<v:imagedata r:id=\"" + posterRelationship + "\" r:pict=\"" + posterRelationship + "\" o:title=\"" + xmlEscape(title) + "\" o:movie=\"1\"/>"
        + "</v:shape></w:pict></w:r>";
}

QString textRun(const QTextCharFormat &format, const QString &text, bool deleted) {
    const QString properties = runProperties(format);
    const QString textElement = deleted ? QStringLiteral("w:delText") : QStringLiteral("w:t");
    QString runContent;
    for (int i = 0; i < text.size(); ++i) {
        const QChar c = text[i];
        if (c == '\t') {
            runContent += "<w:tab/>";
            continue;
        }
        if (c == QChar(0x2028) || c == '\n') {
            runContent += "<w:br/>";
            continue;
        }
        int end = i + 1;
        while (end < text.size() && text[end] != '\t' && text[end] != QChar(0x2028) && text[end] != '\n')
            ++end;
        const QString piece = text.mid(i, end - i);
        runContent += "<" + textElement + " xml:space=\"preserve\">" + xmlEscape(piece) + "</" + textElement + ">";
        i = end - 1;
    }
    if (runContent.isEmpty())
        return {};
    return "<w:r>" + properties + runContent + "</w:r>";
}

QString commentReferenceXml(int id) {
    const QString number = QString::number(id);
    return "<w:commentRangeEnd w:id=\"" + number + "\"/>"
           "<w:r><w:rPr><w:rStyle w:val=\"CommentReference\"/></w:rPr><w:commentReference w:id=\"" + number + "\"/></w:r>";
}

QString footnoteReferenceXml(int id) {
    return "<w:r><w:rPr><w:rStyle w:val=\"FootnoteReference\"/></w:rPr><w:footnoteReference w:id=\"" + QString::number(id) + "\"/></w:r>";
}

QString endnoteReferenceXml(int id) {
    return "<w:r><w:rPr><w:rStyle w:val=\"EndnoteReference\"/></w:rPr><w:endnoteReference w:id=\"" + QString::number(id) + "\"/></w:r>";
}

QString equationMath(const MediaFormat::Annotation &equationAnnotation) {
    const QString equation = equationAnnotation.text.trimmed();
    if (equation.isEmpty())
        return {};
    return "<m:oMath><m:r><m:t xml:space=\"preserve\">" + xmlEscape(equation) + "</m:t></m:r></m:oMath>";
}

QString citationSdt(DocxWriteContext *context, MediaFormat::Annotation citation) {
    if (citation.key.isEmpty())
        citation.key = QStringLiteral("source");
    if (citation.text.isEmpty())
        citation.text = "(" + citation.key + ")";
    if (!context->citationIndexes.contains(citation.key)) {
        context->citationIndexes.insert(citation.key, context->citations.size() + 1);
        context->citations.append(citation);
    }

    const QString id = QString::number(100000 + context->sdtIndex++);
    return "<w:sdt><w:sdtPr><w:id w:val=\"" + id + "\"/><w:citation/></w:sdtPr><w:sdtContent>"
        "<w:r><w:fldChar w:fldCharType=\"begin\"/></w:r>"
        "<w:r><w:instrText xml:space=\"preserve\"> CITATION " + xmlEscape(citation.key) + " \\l 1033 </w:instrText></w:r>"
        "<w:r><w:fldChar w:fldCharType=\"separate\"/></w:r>"
        + textRun(QTextCharFormat(), citation.text) +
        "<w:r><w:fldChar w:fldCharType=\"end\"/></w:r>"
        "</w:sdtContent></w:sdt>";
}

QString sourceGuid(const QString &key) {
    QByteArray hex = QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha256).toHex().left(32).toUpper();
    hex[12] = '4';
    hex[16] = '8';
    return "{" + QString::fromLatin1(hex.left(8)) + "-" + QString::fromLatin1(hex.mid(8, 4))
        + "-" + QString::fromLatin1(hex.mid(12, 4)) + "-" + QString::fromLatin1(hex.mid(16, 4))
        + "-" + QString::fromLatin1(hex.mid(20, 12)) + "}";
}

QString sourcesXml(const QList<MediaFormat::Annotation> &citations) {
    QString xml = QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
        "<b:Sources SelectedStyle=\"\\APA.XSL\" StyleName=\"APA\" xmlns:b=\"http://schemas.openxmlformats.org/officeDocument/2006/bibliography\" xmlns=\"http://schemas.openxmlformats.org/officeDocument/2006/bibliography\">");
    for (int i = 0; i < citations.size(); ++i) {
        const MediaFormat::Annotation &citation = citations.at(i);
        const QStringList names = citation.author.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
        const QString last = names.isEmpty() ? citation.author : names.constLast();
        const QString first = names.size() > 1 ? QStringList(names.mid(0, names.size() - 1)).join(' ') : QString();
        xml += "<b:Source><b:Tag>" + xmlEscape(citation.key) + "</b:Tag><b:SourceType>Book</b:SourceType>"
            "<b:Guid>" + sourceGuid(citation.key) + "</b:Guid>"
            "<b:Author><b:Author><b:NameList><b:Person><b:Last>" + xmlEscape(last) + "</b:Last>";
        if (!first.isEmpty())
            xml += "<b:First>" + xmlEscape(first) + "</b:First>";
        xml += "</b:Person></b:NameList></b:Author></b:Author>"
            "<b:Title>" + xmlEscape(citation.title) + "</b:Title>"
            "<b:Year>" + xmlEscape(citation.date) + "</b:Year>"
            "<b:RefOrder>" + QString::number(i + 1) + "</b:RefOrder><b:LCID>0</b:LCID></b:Source>";
    }
    return xml + "</b:Sources>";
}


QString revisionWrapper(DocxWriteContext *context, const QTextCharFormat &format, const QString &run) {
    const int type = format.property(RevisionFormat::TypeProperty).toInt();
    if (type != RevisionFormat::Insertion && type != RevisionFormat::Deletion)
        return run;
    const QString name = type == RevisionFormat::Insertion ? QStringLiteral("w:ins") : QStringLiteral("w:del");
    const QString id = QString::number(context->revisionIndex++);
    context->usesRevisions = true;
    const QString author = xmlEscape(format.property(RevisionFormat::AuthorProperty).toString());
    const QString date = xmlEscape(format.property(RevisionFormat::DateProperty).toString());
    return "<" + name + " w:id=\"" + id + "\" w:author=\"" + author + "\" w:date=\"" + date + "\">" + run + "</" + name + ">";
}

QString paragraphXml(DocxWriteContext *context, QTextDocument *document, const QTextBlock &block) {
    const QTextBlockFormat blockFormat = block.blockFormat();
    QString paragraphProperties;
    const int heading = inferredHeadingLevel(block);
    if (heading > 0)
        paragraphProperties += "<w:pStyle w:val=\"Heading" + QString::number(qMin(heading, 3)) + "\"/>";
    if (QTextList *list = block.textList()) {
        context->usesNumbering = true;
        const QTextListFormat listFormat = list->format();
        const bool ordered = listFormat.style() == QTextListFormat::ListDecimal;
        const int listLevel = qBound(0, listFormat.indent() - 1, 8);
        paragraphProperties += "<w:numPr><w:ilvl w:val=\"" + QString::number(listLevel) + "\"/><w:numId w:val=\"" + QString::number(ordered ? 2 : 1) + "\"/></w:numPr>";
    }
    const QString alignment = alignmentValue(blockFormat.alignment());
    if (!alignment.isEmpty())
        paragraphProperties += "<w:jc w:val=\"" + alignment + "\"/>";
    const int before = qRound(blockFormat.topMargin() * 15);
    const int after = qRound(blockFormat.bottomMargin() * 15);
    const bool proportionalLine = blockFormat.lineHeightType() == QTextBlockFormat::ProportionalHeight && blockFormat.lineHeight() > 0;
    if (before || after || proportionalLine) {
        paragraphProperties += "<w:spacing w:before=\"" + QString::number(qMax(0, before)) + "\" w:after=\"" + QString::number(qMax(0, after)) + "\"";
        if (proportionalLine)
            paragraphProperties += " w:line=\"" + QString::number(qRound(blockFormat.lineHeight() * 2.4)) + "\" w:lineRule=\"auto\"";
        paragraphProperties += "/>";
    }
    if (blockFormat.indent() > 0)
        paragraphProperties += "<w:ind w:left=\"" + QString::number(blockFormat.indent() * 360) + "\"/>";
    if (blockFormat.pageBreakPolicy() & QTextFormat::PageBreak_AlwaysBefore)
        paragraphProperties += "<w:pageBreakBefore/>";

    QMap<int, QStringList> annotationEvents;
    for (auto it = block.begin(); !it.atEnd(); ++it) {
        const QTextFragment fragment = it.fragment();
        if (!fragment.isValid() || fragment.charFormat().objectType() != MediaFormat::AnnotationObjectType)
            continue;
        const MediaFormat::Annotation annotation = MediaFormat::annotationFromFormat(fragment.charFormat());
        const int objectPosition = fragment.position();
        if (annotation.kind == MediaFormat::CommentAnnotation && annotation.id >= 0) {
            if (!context->commentIds.contains(annotation.id)) {
                context->commentIds.insert(annotation.id);
                context->comments.append(annotation);
            }
            const QString rangeStart = "<w:commentRangeStart w:id=\"" + QString::number(annotation.id) + "\"/>";
            int anchorStart = objectPosition;
            const int relativeObject = objectPosition - block.position();
            const int relativeStart = relativeObject - annotation.key.size();
            if (!annotation.key.isEmpty() && relativeStart >= 0
                && block.text().mid(relativeStart, annotation.key.size()) == annotation.key)
                anchorStart = objectPosition - annotation.key.size();
            if (anchorStart < objectPosition) {
                annotationEvents[anchorStart] << rangeStart;
                annotationEvents[objectPosition] << commentReferenceXml(annotation.id);
            } else {
                annotationEvents[objectPosition] << rangeStart + commentReferenceXml(annotation.id);
            }
        } else if (annotation.kind == MediaFormat::FootnoteAnnotation && annotation.id > 0) {
            if (!context->footnoteIds.contains(annotation.id)) {
                context->footnoteIds.insert(annotation.id);
                context->footnotes.append(annotation);
            }
            annotationEvents[objectPosition] << footnoteReferenceXml(annotation.id);
        } else if (annotation.kind == MediaFormat::EndnoteAnnotation && annotation.id > 0) {
            if (!context->endnoteIds.contains(annotation.id)) {
                context->endnoteIds.insert(annotation.id);
                context->endnotes.append(annotation);
            }
            annotationEvents[objectPosition] << endnoteReferenceXml(annotation.id);
        }
    }

    QString runs;
    QString pendingRevisionRuns;
    QTextCharFormat pendingRevisionFormat;
    auto flushPendingRevision = [&] {
        if (pendingRevisionRuns.isEmpty())
            return;
        runs += revisionWrapper(context, pendingRevisionFormat, pendingRevisionRuns);
        pendingRevisionRuns.clear();
        pendingRevisionFormat = QTextCharFormat();
    };
    auto samePendingRevision = [&](const QTextCharFormat &format) {
        return !pendingRevisionRuns.isEmpty()
            && pendingRevisionFormat.property(RevisionFormat::TypeProperty).toInt() == format.property(RevisionFormat::TypeProperty).toInt()
            && pendingRevisionFormat.property(RevisionFormat::IdProperty).toInt() == format.property(RevisionFormat::IdProperty).toInt()
            && pendingRevisionFormat.property(RevisionFormat::AuthorProperty).toString() == format.property(RevisionFormat::AuthorProperty).toString()
            && pendingRevisionFormat.property(RevisionFormat::DateProperty).toString() == format.property(RevisionFormat::DateProperty).toString();
    };
    QSet<int> emittedEvents;
    auto emitEventsAt = [&](int position) {
        if (emittedEvents.contains(position) || !annotationEvents.contains(position))
            return;
        flushPendingRevision();
        emittedEvents.insert(position);
        for (const QString &xml : annotationEvents.value(position))
            runs += xml;
    };
    auto appendTextRun = [&](const QTextCharFormat &format, const QString &text) {
        const int revisionType = format.property(RevisionFormat::TypeProperty).toInt();
        const bool revisioned = revisionType == RevisionFormat::Insertion || revisionType == RevisionFormat::Deletion;
        QString run = textRun(format, text, revisionType == RevisionFormat::Deletion);
        if (run.isEmpty())
            return;
        if (format.isAnchor() && !format.anchorHref().isEmpty()) {
            flushPendingRevision();
            if (revisioned)
                run = revisionWrapper(context, format, run);
            const QString relationship = "rId" + QString::number(context->relationshipIndex++);
            context->relationships += "<Relationship Id=\"" + relationship + "\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/hyperlink\" Target=\"" + xmlEscape(format.anchorHref()) + "\" TargetMode=\"External\"/>";
            runs += "<w:hyperlink r:id=\"" + relationship + "\">" + run + "</w:hyperlink>";
            return;
        }
        if (!revisioned) {
            flushPendingRevision();
            runs += run;
            return;
        }
        if (!samePendingRevision(format)) {
            flushPendingRevision();
            pendingRevisionFormat = format;
        }
        pendingRevisionRuns += run;
    };

    const QList<int> eventPositions = annotationEvents.keys();
    for (auto it = block.begin(); !it.atEnd(); ++it) {
        const QTextFragment fragment = it.fragment();
        if (!fragment.isValid())
            continue;
        const QTextCharFormat format = fragment.charFormat();
        const int fragmentStart = fragment.position();
        const int fragmentEnd = fragmentStart + fragment.length();
        emitEventsAt(fragmentStart);
        if (format.objectType() == MediaFormat::AnnotationObjectType) {
            flushPendingRevision();
            const MediaFormat::Annotation annotation = MediaFormat::annotationFromFormat(format);
            const int objectCount = qMax(1, fragment.text().count(QChar(MediaFormat::ObjectReplacement)));
            for (int copy = 0; copy < objectCount; ++copy) {
                if (annotation.kind == MediaFormat::EquationAnnotation) {
                    runs += equationMath(annotation);
                    continue;
                }
                if (annotation.kind == MediaFormat::CitationAnnotation) {
                    runs += citationSdt(context, annotation);
                    continue;
                }
                const bool serializedReference = (annotation.kind == MediaFormat::CommentAnnotation && annotation.id >= 0)
                    || ((annotation.kind == MediaFormat::FootnoteAnnotation || annotation.kind == MediaFormat::EndnoteAnnotation) && annotation.id > 0);
                if (!serializedReference)
                    runs += textRun(format, annotation.text.isEmpty() ? QStringLiteral("note") : annotation.text);
            }
            continue;
        }
        if (format.isImageFormat()) {
            flushPendingRevision();
            runs += imageRun(context, document, format.toImageFormat());
            continue;
        }
        if (format.objectType() == MediaFormat::VideoObjectType) {
            flushPendingRevision();
            runs += videoRun(context, format);
            continue;
        }
        if (format.objectType() >= QTextFormat::UserObject) {
            flushPendingRevision();
            const QString title = format.property(VideoTitleProperty).toString().isEmpty()
                ? QStringLiteral("embedded object")
                : format.property(VideoTitleProperty).toString();
            runs += textRun(format, QStringLiteral("[%1]").arg(title));
            continue;
        }

        int current = fragmentStart;
        for (const int position : eventPositions) {
            if (emittedEvents.contains(position) || position <= current)
                continue;
            if (position >= fragmentEnd)
                break;
            appendTextRun(format, fragment.text().mid(current - fragmentStart, position - current));
            current = position;
            emitEventsAt(position);
        }
        appendTextRun(format, fragment.text().mid(current - fragmentStart));
    }
    for (const int position : eventPositions)
        emitEventsAt(position);
    flushPendingRevision();

    return "<w:p>" + (paragraphProperties.isEmpty() ? QString() : "<w:pPr>" + paragraphProperties + "</w:pPr>") + runs + "</w:p>";
}

QString tableXml(DocxWriteContext *context, QTextDocument *document, QTextTable *table) {
    const int columns = qMax(1, table->columns());
    QString xml = "<w:tbl><w:tblPr><w:tblW w:w=\"5000\" w:type=\"pct\"/><w:tblBorders>";
    const QString borderColor = colorName(table->format().borderBrush().color());
    const QString color = borderColor.isEmpty() ? QStringLiteral("9CA3AF") : borderColor;
    for (const char *side : {"top", "left", "bottom", "right", "insideH", "insideV"})
        xml += "<w:" + QString::fromLatin1(side) + " w:val=\"single\" w:sz=\"4\" w:space=\"0\" w:color=\"" + color + "\"/>";
    xml += "</w:tblBorders><w:tblCellMar><w:top w:w=\"100\" w:type=\"dxa\"/><w:left w:w=\"100\" w:type=\"dxa\"/><w:bottom w:w=\"100\" w:type=\"dxa\"/><w:right w:w=\"100\" w:type=\"dxa\"/></w:tblCellMar></w:tblPr><w:tblGrid>";
    const int width = 9360 / columns;
    for (int column = 0; column < columns; ++column)
        xml += "<w:gridCol w:w=\"" + QString::number(width) + "\"/>";
    xml += "</w:tblGrid>";

    for (int row = 0; row < table->rows(); ++row) {
        xml += "<w:tr>";
        for (int column = 0; column < columns; ++column) {
            const QTextTableCell cell = table->cellAt(row, column);
            xml += "<w:tc><w:tcPr><w:tcW w:w=\"" + QString::number(width) + "\" w:type=\"dxa\"/>";
            if (cell.columnSpan() > 1)
                xml += "<w:gridSpan w:val=\"" + QString::number(cell.columnSpan()) + "\"/>";
            if (cell.rowSpan() > 1)
                xml += "<w:vMerge w:val=\"restart\"/>";
            xml += "</w:tcPr>";
            bool wroteParagraph = false;
            for (auto it = cell.begin(); !it.atEnd(); ++it) {
                const QTextBlock block = it.currentBlock();
                if (block.isValid()) {
                    xml += paragraphXml(context, document, block);
                    wroteParagraph = true;
                }
            }
            if (!wroteParagraph)
                xml += "<w:p/>";
            xml += "</w:tc>";
        }
        xml += "</w:tr>";
    }
    xml += "</w:tbl>";
    return xml;
}

QString stylesXml() {
    return R"XML(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<w:styles xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main">
  <w:docDefaults><w:rPrDefault><w:rPr><w:rFonts w:ascii="Aptos" w:hAnsi="Aptos" w:cs="Aptos"/><w:sz w:val="23"/><w:szCs w:val="23"/></w:rPr></w:rPrDefault><w:pPrDefault><w:pPr><w:spacing w:after="120" w:line="276" w:lineRule="auto"/></w:pPr></w:pPrDefault></w:docDefaults>
  <w:style w:type="paragraph" w:default="1" w:styleId="Normal"><w:name w:val="Normal"/><w:qFormat/></w:style>
  <w:style w:type="paragraph" w:styleId="Heading1"><w:name w:val="heading 1"/><w:basedOn w:val="Normal"/><w:next w:val="Normal"/><w:qFormat/><w:pPr><w:keepNext/><w:spacing w:before="360" w:after="120"/><w:outlineLvl w:val="0"/></w:pPr><w:rPr><w:b/><w:sz w:val="48"/><w:szCs w:val="48"/></w:rPr></w:style>
  <w:style w:type="paragraph" w:styleId="Heading2"><w:name w:val="heading 2"/><w:basedOn w:val="Normal"/><w:next w:val="Normal"/><w:qFormat/><w:pPr><w:keepNext/><w:spacing w:before="280" w:after="100"/><w:outlineLvl w:val="1"/></w:pPr><w:rPr><w:b/><w:sz w:val="36"/><w:szCs w:val="36"/></w:rPr></w:style>
  <w:style w:type="paragraph" w:styleId="Heading3"><w:name w:val="heading 3"/><w:basedOn w:val="Normal"/><w:next w:val="Normal"/><w:qFormat/><w:pPr><w:keepNext/><w:spacing w:before="220" w:after="80"/><w:outlineLvl w:val="2"/></w:pPr><w:rPr><w:b/><w:sz w:val="29"/><w:szCs w:val="29"/></w:rPr></w:style>
  <w:style w:type="paragraph" w:styleId="CommentText"><w:name w:val="comment text"/><w:basedOn w:val="Normal"/><w:rPr><w:sz w:val="20"/><w:szCs w:val="20"/></w:rPr></w:style>
  <w:style w:type="character" w:styleId="CommentReference"><w:name w:val="comment reference"/><w:rPr><w:vertAlign w:val="superscript"/></w:rPr></w:style>
  <w:style w:type="paragraph" w:styleId="FootnoteText"><w:name w:val="footnote text"/><w:basedOn w:val="Normal"/><w:rPr><w:sz w:val="20"/><w:szCs w:val="20"/></w:rPr></w:style>
  <w:style w:type="character" w:styleId="FootnoteReference"><w:name w:val="footnote reference"/><w:rPr><w:vertAlign w:val="superscript"/></w:rPr></w:style>
  <w:style w:type="paragraph" w:styleId="EndnoteText"><w:name w:val="endnote text"/><w:basedOn w:val="Normal"/><w:rPr><w:sz w:val="20"/><w:szCs w:val="20"/></w:rPr></w:style>
  <w:style w:type="character" w:styleId="EndnoteReference"><w:name w:val="endnote reference"/><w:rPr><w:vertAlign w:val="superscript"/></w:rPr></w:style>
</w:styles>)XML";
}

QString commentInitials(const QString &author) {
    QString initials;
    for (const QString &part : author.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts))
        initials += part.left(1).toUpper();
    return initials.left(4);
}

QString commentsXml(const QList<MediaFormat::Annotation> &comments) {
    QString xml = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
        "<w:comments xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">";
    for (const MediaFormat::Annotation &comment : comments) {
        xml += "<w:comment w:id=\"" + QString::number(comment.id) + "\" w:author=\"" + xmlEscape(comment.author)
            + "\" w:initials=\"" + xmlEscape(commentInitials(comment.author)) + "\"";
        if (!comment.date.isEmpty())
            xml += " w:date=\"" + xmlEscape(comment.date) + "\"";
        xml += "><w:p><w:pPr><w:pStyle w:val=\"CommentText\"/></w:pPr>"
            "<w:r><w:rPr><w:rStyle w:val=\"CommentReference\"/></w:rPr><w:annotationRef/></w:r>"
            + textRun(QTextCharFormat(), comment.text) + "</w:p></w:comment>";
    }
    return xml + "</w:comments>";
}

QString footnotesXml(const QList<MediaFormat::Annotation> &footnotes) {
    QString xml = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
        "<w:footnotes xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
        "<w:footnote w:type=\"separator\" w:id=\"-1\"><w:p><w:r><w:separator/></w:r></w:p></w:footnote>"
        "<w:footnote w:type=\"continuationSeparator\" w:id=\"0\"><w:p><w:r><w:continuationSeparator/></w:r></w:p></w:footnote>";
    for (const MediaFormat::Annotation &footnote : footnotes) {
        xml += "<w:footnote w:id=\"" + QString::number(footnote.id) + "\"><w:p><w:pPr><w:pStyle w:val=\"FootnoteText\"/></w:pPr>"
            "<w:r><w:rPr><w:rStyle w:val=\"FootnoteReference\"/></w:rPr><w:footnoteRef/></w:r>"
            + textRun(QTextCharFormat(), footnote.text) + "</w:p></w:footnote>";
    }
    return xml + "</w:footnotes>";
}

QString endnotesXml(const QList<MediaFormat::Annotation> &endnotes) {
    QString xml = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
        "<w:endnotes xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
        "<w:endnote w:type=\"separator\" w:id=\"-1\"><w:p><w:r><w:separator/></w:r></w:p></w:endnote>"
        "<w:endnote w:type=\"continuationSeparator\" w:id=\"0\"><w:p><w:r><w:continuationSeparator/></w:r></w:p></w:endnote>";
    for (const MediaFormat::Annotation &endnote : endnotes) {
        xml += "<w:endnote w:id=\"" + QString::number(endnote.id) + "\"><w:p><w:pPr><w:pStyle w:val=\"EndnoteText\"/></w:pPr>"
            "<w:r><w:rPr><w:rStyle w:val=\"EndnoteReference\"/></w:rPr><w:endnoteRef/></w:r>"
            + textRun(QTextCharFormat(), endnote.text) + "</w:p></w:endnote>";
    }
    return xml + "</w:endnotes>";
}

QString numberingXml() {
    QString xml;
    const QStringList bullets = {"•", "o", "▪", "•", "o", "▪", "•", "o", "▪"};
    for (int level = 0; level < 9; ++level) {
        const QString n = QString::number(level);
        const int indent = 720 * (level + 1);
        xml += "<w:lvl w:ilvl=\"" + n + "\"><w:start w:val=\"1\"/><w:numFmt w:val=\"bullet\"/><w:lvlText w:val=\"" + xmlEscape(bullets[level]) + "\"/><w:lvlJc w:val=\"left\"/><w:pPr><w:ind w:left=\"" + QString::number(indent) + "\" w:hanging=\"360\"/></w:pPr></w:lvl>";
    }
    const QString bulletLevels = xml;
    xml.clear();
    for (int level = 0; level < 9; ++level) {
        const QString n = QString::number(level);
        const int indent = 720 * (level + 1);
        xml += "<w:lvl w:ilvl=\"" + n + "\"><w:start w:val=\"1\"/><w:numFmt w:val=\"decimal\"/><w:lvlText w:val=\"%" + QString::number(level + 1) + ".\"/><w:lvlJc w:val=\"left\"/><w:pPr><w:ind w:left=\"" + QString::number(indent) + "\" w:hanging=\"360\"/></w:pPr></w:lvl>";
    }
    const QString orderedLevels = xml;
    return "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?><w:numbering xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\">"
        "<w:abstractNum w:abstractNumId=\"1\"><w:multiLevelType w:val=\"multilevel\"/>" + bulletLevels + "</w:abstractNum>"
        "<w:abstractNum w:abstractNumId=\"2\"><w:multiLevelType w:val=\"multilevel\"/>" + orderedLevels + "</w:abstractNum>"
        "<w:num w:numId=\"1\"><w:abstractNumId w:val=\"1\"/></w:num><w:num w:numId=\"2\"><w:abstractNumId w:val=\"2\"/></w:num></w:numbering>";
}

QDomElement firstDescendant(const QDomElement &element, const QString &localName) {
    for (QDomElement child = element.firstChildElement(); !child.isNull(); child = child.nextSiblingElement()) {
        if (child.localName() == localName || child.tagName() == localName)
            return child;
        const QDomElement nested = firstDescendant(child, localName);
        if (!nested.isNull())
            return nested;
    }
    return {};
}

void collectDescendantText(const QDomElement &element, const QString &localName, QString *text) {
    if (element.localName() == localName || element.tagName() == localName)
        *text += element.text();
    for (QDomElement child = element.firstChildElement(); !child.isNull(); child = child.nextSiblingElement())
        collectDescendantText(child, localName, text);
}

QString descendantText(const QDomElement &element, const QString &localName) {
    QString text;
    collectDescendantText(element, localName, &text);
    return text;
}

QHash<QString, MediaFormat::Annotation> bibliographySources(const ZipUtils::Archive &archive) {
    QHash<QString, MediaFormat::Annotation> sources;
    const QList<QString> names = archive.entries.keys();
    for (const QString &name : names) {
        if (!name.startsWith("customXml/item") || !name.endsWith(".xml") || name.contains("itemProps"))
            continue;
        QDomDocument xml;
        if (!xml.setContent(archive.entries.value(name), QDomDocument::ParseOption::UseNamespaceProcessing))
            continue;
        const QDomElement root = xml.documentElement();
        if (root.localName() != "Sources")
            continue;
        for (QDomElement source = root.firstChildElement(); !source.isNull(); source = source.nextSiblingElement()) {
            if (source.localName() != "Source")
                continue;
            MediaFormat::Annotation citation;
            citation.kind = MediaFormat::CitationAnnotation;
            citation.id = 0;
            citation.key = firstDescendant(source, "Tag").text();
            citation.title = firstDescendant(source, "Title").text();
            citation.date = firstDescendant(source, "Year").text();
            const QDomElement person = firstDescendant(source, "Person");
            const QString first = firstDescendant(person, "First").text();
            const QString last = firstDescendant(person, "Last").text();
            citation.author = (first + " " + last).trimmed();
            if (!citation.author.isEmpty() && !citation.date.isEmpty())
                citation.text = "(" + citation.author + ", " + citation.date + ")";
            if (!citation.key.isEmpty())
                sources.insert(citation.key, citation);
        }
    }
    return sources;
}

bool readCitation(const QDomElement &sdt, const QHash<QString, MediaFormat::Annotation> &sources,
                  MediaFormat::Annotation *citation) {
    const QString instruction = descendantText(sdt, "instrText");
    const QRegularExpression field(QStringLiteral("\\bCITATION\\s+([^\\s\\\\]+)"));
    const QRegularExpressionMatch match = field.match(instruction);
    if (!match.hasMatch() && firstDescendant(sdt, "citation").isNull())
        return false;

    const QString key = match.hasMatch() ? match.captured(1) : QString();
    *citation = sources.value(key);
    citation->kind = MediaFormat::CitationAnnotation;
    citation->id = 0;
    citation->key = key;
    const QString visible = descendantText(sdt, "t").trimmed();
    if (!visible.isEmpty())
        citation->text = visible;
    if (citation->text.isEmpty())
        citation->text = key.isEmpty() ? QStringLiteral("(citation)") : "(" + key + ")";
    return !key.isEmpty() || !visible.isEmpty();
}

QString boolAttribute(const QDomElement &element) {
    const QString value = element.attribute("w:val", element.attribute("val"));
    return (value.isEmpty() || value == "1" || value == "true" || value == "on") ? QStringLiteral("yes") : QString();
}

QString readRun(const QDomElement &run, const QHash<QString, QString> &imageResources, const QHash<QString, QSize> &imageSizes,
                const QHash<QString, QChar> &movieMarkers) {
    QString content;
    QString prefix;
    QString suffix;
    QStringList styles;

    const QDomElement properties = run.firstChildElement();
    for (QDomElement node = properties; !node.isNull(); node = node.nextSiblingElement()) {
        if (node.localName() != "rPr")
            continue;
        for (QDomElement property = node.firstChildElement(); !property.isNull(); property = property.nextSiblingElement()) {
            const QString name = property.localName();
            if (name == "b" && !boolAttribute(property).isEmpty()) {
                prefix += "<b>"; suffix.prepend("</b>");
            } else if (name == "i" && !boolAttribute(property).isEmpty()) {
                prefix += "<i>"; suffix.prepend("</i>");
            } else if (name == "u" && !boolAttribute(property).isEmpty()) {
                prefix += "<u>"; suffix.prepend("</u>");
            } else if (name == "strike" && !boolAttribute(property).isEmpty()) {
                prefix += "<s>"; suffix.prepend("</s>");
            } else if (name == "color") {
                const QString color = property.attribute("w:val", property.attribute("val"));
                if (!color.isEmpty() && color != "auto")
                    styles << "color:#" + color;
            } else if (name == "shd") {
                const QString fill = property.attribute("w:fill", property.attribute("fill"));
                if (!fill.isEmpty() && fill != "auto")
                    styles << "background-color:#" + fill;
            } else if (name == "highlight") {
                const QString fill = property.attribute("w:val", property.attribute("val"));
                if (!fill.isEmpty() && fill != "none")
                    styles << "background-color:" + fill;
            } else if (name == "sz") {
                bool ok = false;
                const double points = property.attribute("w:val", property.attribute("val")).toDouble(&ok) / 2;
                if (ok && points > 0)
                    styles << "font-size:" + QString::number(points) + "pt";
            } else if (name == "rFonts") {
                const QString family = property.attribute("w:ascii", property.attribute("ascii"));
                if (!family.isEmpty())
                    styles << "font-family:'" + QString(family).remove('\'') + "'";
            } else if (name == "vertAlign") {
                const QString alignment = property.attribute("w:val", property.attribute("val"));
                if (alignment == "superscript") {
                    prefix += "<sup>"; suffix.prepend("</sup>");
                } else if (alignment == "subscript") {
                    prefix += "<sub>"; suffix.prepend("</sub>");
                }
            }
        }
    }

    for (QDomNode child = run.firstChild(); !child.isNull(); child = child.nextSibling()) {
        if (!child.isElement())
            continue;
        const QDomElement element = child.toElement();
        const QString name = element.localName();
        if (name == "t" || name == "delText") {
            content += htmlEscape(element.text());
        } else if (name == "tab") {
            content += "&nbsp;&nbsp;&nbsp;&nbsp;";
        } else if (name == "br" || name == "cr") {
            content += "<br/>";
        } else if (name == "pict") {
            const QDomElement movie = firstDescendant(element, "movie");
            const QString id = movie.attribute("r:id", movie.attribute("id"));
            if (!id.isEmpty() && movieMarkers.contains(id))
                content += movieMarkers.value(id);
        } else if (name == "drawing") {
            const QDomElement blip = firstDescendant(element, "blip");
            const QString id = blip.attribute("r:embed", blip.attribute("embed"));
            if (!id.isEmpty() && imageResources.contains(id)) {
                QString attributes;
                const QDomElement extent = firstDescendant(element, "extent");
                QSize size = imageSizes.value(id);
                bool wideEnough = false;
                const int cx = extent.attribute("cx").toInt(&wideEnough);
                bool highEnough = false;
                const int cy = extent.attribute("cy").toInt(&highEnough);
                if (wideEnough && highEnough && cx > 0 && cy > 0)
                    size = QSize(qRound(cx / 9525.0), qRound(cy / 9525.0));
                if (!size.isEmpty())
                    attributes += " width=\"" + QString::number(size.width()) + "\" height=\"" + QString::number(size.height()) + "\"";
                content += "<img src=\"" + imageResources.value(id) + "\"" + attributes + "/>";
            }
        }
    }

    if (!styles.isEmpty())
        return "<span style=\"" + styles.join(";") + "\">" + prefix + content + suffix + "</span>";
    return prefix + content + suffix;
}

void appendPlainText(const QDomNode &node, QString *text) {
    for (QDomNode child = node.firstChild(); !child.isNull(); child = child.nextSibling()) {
        if (!child.isElement())
            continue;
        const QDomElement element = child.toElement();
        if (element.localName() == "t" || element.localName() == "delText")
            *text += element.text();
        else if (element.localName() == "br" || element.localName() == "cr")
            *text += '\n';
        else
            appendPlainText(element, text);
    }
}

QString plainText(const QDomElement &element) {
    QString text;
    appendPlainText(element, &text);
    return text;
}

int referenceId(const QDomElement &run, const QString &name) {
    for (QDomElement child = run.firstChildElement(); !child.isNull(); child = child.nextSiblingElement())
        if (child.localName() == name)
            return child.attribute("w:id", child.attribute("id")).toInt();
    return -1;
}

QString readParagraph(const QDomElement &paragraph, const QHash<QString, QString> &imageResources, const QHash<QString, QSize> &imageSizes,
                      const QHash<QString, QString> &relationshipTargets, const QHash<QString, bool> &orderedByNumLevel,
                      const QHash<QString, QChar> &movieMarkers, const QHash<int, MediaFormat::Annotation> &comments,
                      const QHash<int, MediaFormat::Annotation> &footnotes, const QHash<int, MediaFormat::Annotation> &endnotes, const QHash<QString, MediaFormat::Annotation> &sources,
                      bool *listItem, bool *orderedList, int *listLevel) {
    *listItem = false;
    *orderedList = false;
    *listLevel = 0;
    int heading = 0;
    bool pageBreakBefore = false;
    int lineHeightPercent = 0;
    int blockIndent = 0;
    double marginBefore = 0;
    double marginAfter = 0;
    QString alignment;
    QString content;
    QHash<int, bool> activeCommentRanges;
    QHash<int, QString> commentAnchors;

    auto readInlineRun = [&](const QDomElement &run) -> QString {
        const int commentId = referenceId(run, QStringLiteral("commentReference"));
        if (commentId >= 0 && comments.contains(commentId)) {
            MediaFormat::Annotation annotation = comments.value(commentId);
            annotation.key = commentAnchors.value(commentId);
            return MediaFormat::annotationMarker(annotation);
        }
        const int footnoteId = referenceId(run, QStringLiteral("footnoteReference"));
        if (footnoteId > 0 && footnotes.contains(footnoteId))
            return MediaFormat::annotationMarker(footnotes.value(footnoteId));
        const int endnoteId = referenceId(run, QStringLiteral("endnoteReference"));
        if (endnoteId > 0 && endnotes.contains(endnoteId))
            return MediaFormat::annotationMarker(endnotes.value(endnoteId));
        const QString runText = plainText(run);
        for (auto range = activeCommentRanges.begin(); range != activeCommentRanges.end(); ++range)
            if (range.value())
                commentAnchors[range.key()] += runText;
        return readRun(run, imageResources, imageSizes, movieMarkers);
    };

    std::function<QString(const QDomElement &)> readInlineElement;
    std::function<QString(const QDomElement &)> readInlineChildren;
    readInlineElement = [&](const QDomElement &element) -> QString {
        const QString name = element.localName();
        if (name == "r")
            return readInlineRun(element);
        if (name == "ins" || name == "del") {
            RevisionFormat::Info revision;
            revision.type = name == "ins" ? RevisionFormat::Insertion : RevisionFormat::Deletion;
            revision.id = element.attribute("w:id", element.attribute("id")).toInt();
            revision.author = element.attribute("w:author", element.attribute("author"));
            revision.date = element.attribute("w:date", element.attribute("date"));
            const QString revised = readInlineChildren(element);
            return revised.isEmpty() ? QString()
                : RevisionFormat::revisionStartMarker(revision) + revised + RevisionFormat::revisionEndMarker();
        }
        if (name == "hyperlink") {
            const QString linked = readInlineChildren(element);
            const QString target = relationshipTargets.value(element.attribute("r:id", element.attribute("id")));
            return target.isEmpty() ? linked : "<a href=\"" + htmlEscape(target) + "\">" + linked + "</a>";
        }
        return QString();
    };
    readInlineChildren = [&](const QDomElement &container) -> QString {
        QString result;
        for (QDomElement child = container.firstChildElement(); !child.isNull(); child = child.nextSiblingElement())
            result += readInlineElement(child);
        return result;
    };

    for (QDomElement child = paragraph.firstChildElement(); !child.isNull(); child = child.nextSiblingElement()) {
        if (child.localName() == "pPr") {
            for (QDomElement property = child.firstChildElement(); !property.isNull(); property = property.nextSiblingElement()) {
                if (property.localName() == "pStyle") {
                    const QString style = property.attribute("w:val", property.attribute("val")).toLower();
                    if (style.startsWith("heading"))
                        heading = style.mid(7).toInt();
                } else if (property.localName() == "jc") {
                    const QString value = property.attribute("w:val", property.attribute("val"));
                    alignment = value == "both" ? "justify" : value;
                } else if (property.localName() == "numPr") {
                    *listItem = true;
                    QString numId;
                    for (QDomElement number = property.firstChildElement(); !number.isNull(); number = number.nextSiblingElement()) {
                        if (number.localName() == "numId")
                            numId = number.attribute("w:val", number.attribute("val"));
                        else if (number.localName() == "ilvl")
                            *listLevel = qBound(0, number.attribute("w:val", number.attribute("val")).toInt(), 8);
                    }
                    *orderedList = orderedByNumLevel.value(numId + ":" + QString::number(*listLevel), false);
                } else if (property.localName() == "pageBreakBefore") {
                    pageBreakBefore = true;
                } else if (property.localName() == "spacing") {
                    bool ok = false;
                    const int line = property.attribute("w:line", property.attribute("line")).toInt(&ok);
                    if (ok && line > 0)
                        lineHeightPercent = qBound(40, qRound(line / 2.4), 400);
                    bool beforeOk = false;
                    const int before = property.attribute("w:before", property.attribute("before")).toInt(&beforeOk);
                    if (beforeOk)
                        marginBefore = before / 15.0;
                    bool afterOk = false;
                    const int after = property.attribute("w:after", property.attribute("after")).toInt(&afterOk);
                    if (afterOk)
                        marginAfter = after / 15.0;
                } else if (property.localName() == "ind") {
                    bool ok = false;
                    const int left = property.attribute("w:left", property.attribute("left")).toInt(&ok);
                    if (ok && left > 0)
                        blockIndent = qBound(1, qRound(left / 360.0), 8);
                }
            }
        } else if (child.localName() == "commentRangeStart") {
            const int id = child.attribute("w:id", child.attribute("id")).toInt();
            activeCommentRanges.insert(id, true);
            commentAnchors[id].clear();
        } else if (child.localName() == "commentRangeEnd") {
            const int id = child.attribute("w:id", child.attribute("id")).toInt();
            activeCommentRanges.insert(id, false);
        } else if (child.localName() == "r") {
            content += readInlineElement(child);
        } else if (child.localName() == "oMath" || child.localName() == "oMathPara") {
            const QString equation = descendantText(child, "t").trimmed();
            if (!equation.isEmpty()) {
                MediaFormat::Annotation annotation;
                annotation.kind = MediaFormat::EquationAnnotation;
                annotation.id = 0;
                annotation.text = equation;
                content += MediaFormat::annotationMarker(annotation);
            }
        } else if (child.localName() == "ins" || child.localName() == "del") {
            content += readInlineElement(child);
        } else if (child.localName() == "sdt") {
            MediaFormat::Annotation citation;
            if (readCitation(child, sources, &citation))
                content += MediaFormat::annotationMarker(citation);
        } else if (child.localName() == "hyperlink") {
            content += readInlineElement(child);
        }
    }

    if (*listItem)
        return content;

    QString tag = "p";
    if (heading >= 1 && heading <= 4)
        tag = "h" + QString::number(heading);
    QString attributes = alignment.isEmpty() ? QString() : " align=\"" + alignment + "\"";
    QStringList css;
    if (pageBreakBefore)
        css << "page-break-before:always";
    if (lineHeightPercent > 0)
        css << "line-height:" + QString::number(lineHeightPercent) + "%";
    if (marginBefore > 0)
        css << "margin-top:" + QString::number(marginBefore) + "px";
    if (marginAfter > 0)
        css << "margin-bottom:" + QString::number(marginAfter) + "px";
    if (blockIndent > 0)
        css << "-qt-block-indent:" + QString::number(blockIndent);
    if (!css.isEmpty())
        attributes += " style=\"" + css.join(";") + "\"";
    return "<" + tag + attributes + ">" + content + "</" + tag + ">";
}

struct HtmlBodyItem {
    bool listItem = false;
    bool ordered = false;
    int level = 0;
    QString html;
};

QString renderListItems(const QVector<HtmlBodyItem> &items, int *index, int level) {
    const bool ordered = items.at(*index).ordered;
    QString html = ordered ? "<ol>" : "<ul>";
    while (*index < items.size()) {
        const HtmlBodyItem &item = items.at(*index);
        if (!item.listItem || item.level < level || (item.level == level && item.ordered != ordered))
            break;
        if (item.level > level) {
            html += renderListItems(items, index, item.level);
            continue;
        }

        html += "<li>" + item.html;
        ++*index;
        while (*index < items.size() && items.at(*index).listItem && items.at(*index).level > level)
            html += renderListItems(items, index, items.at(*index).level);
        html += "</li>";
    }
    html += ordered ? "</ol>" : "</ul>";
    return html;
}

QString cacheEmbeddedVideo(const QByteArray &bytes, const QString &extension) {
    if (bytes.isEmpty())
        return {};
    const QString hash = QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
    const QString directory = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/ixel/embedded-media";
    if (directory.isEmpty() || !QDir().mkpath(directory))
        return {};
    QString suffix = extension.isEmpty() ? QStringLiteral("mp4") : extension;
    const QString path = directory + "/" + hash + "." + suffix;
    if (QFileInfo::exists(path) && QFileInfo(path).size() == bytes.size())
        return path;
    QFile output(path);
    if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size())
        return {};
    return path;
}

QHash<int, MediaFormat::Annotation> readAnnotations(const QByteArray &bytes, int kind, const QString &elementName) {
    QHash<int, MediaFormat::Annotation> annotations;
    QDomDocument xml;
    if (bytes.isEmpty() || !xml.setContent(bytes, QDomDocument::ParseOption::UseNamespaceProcessing))
        return annotations;
    for (QDomElement child = xml.documentElement().firstChildElement(); !child.isNull(); child = child.nextSiblingElement()) {
        const QString type = child.attribute("w:type", child.attribute("type"));
        if (child.localName() != elementName || type == "separator" || type == "continuationSeparator" || type == "continuationNotice")
            continue;
        MediaFormat::Annotation annotation;
        annotation.kind = kind;
        annotation.id = child.attribute("w:id", child.attribute("id")).toInt();
        if (annotation.id < 0 || ((kind == MediaFormat::FootnoteAnnotation || kind == MediaFormat::EndnoteAnnotation) && annotation.id == 0))
            continue;
        annotation.text = plainText(child);
        annotation.author = child.attribute("w:author", child.attribute("author"));
        annotation.date = child.attribute("w:date", child.attribute("date"));
        annotations.insert(annotation.id, annotation);
    }
    return annotations;
}

bool convertWithLibreOffice(const QString &input, const QString &outputDirectory, const QString &format, QString *error) {
    const QString program = QStandardPaths::findExecutable("lowriter").isEmpty()
        ? QStandardPaths::findExecutable("libreoffice")
        : QStandardPaths::findExecutable("lowriter");
    if (program.isEmpty()) {
        if (error) *error = QStringLiteral("Legacy Office conversion needs LibreOffice installed (the UI is never launched).");
        return false;
    }
    QProcess process;
    process.start(program, {"--headless", "--convert-to", format, "--outdir", outputDirectory, input});
    if (!process.waitForStarted(5000)) {
        if (error) *error = process.errorString();
        return false;
    }
    if (!process.waitForFinished(60000) || process.exitCode() != 0) {
        if (error) *error = QString::fromLocal8Bit(process.readAllStandardError()).trimmed();
        if (error && error->isEmpty()) *error = QStringLiteral("LibreOffice could not convert the document.");
        return false;
    }
    return true;
}

bool writeBytesAtomically(const QString &path, const QByteArray &bytes, QString *error) {
    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        if (error) *error = file.errorString();
        return false;
    }
    return true;
}

} // namespace

bool DocumentIO::readDocx(const QString &path, LoadedDocument *loaded, QString *error) {
    ZipUtils::Archive archive;
    if (!ZipUtils::readArchive(path, &archive, error))
        return false;
    const QByteArray documentXml = archive.entries.value("word/document.xml");
    if (documentXml.isEmpty()) {
        if (error) *error = QStringLiteral("This DOCX has no word/document.xml.");
        return false;
    }

    QDomDocument relationshipsDocument;
    QHash<QString, QString> relationshipTargets;
    QHash<QString, QString> relationshipTypes;
    if (archive.entries.contains("word/_rels/document.xml.rels")
        && relationshipsDocument.setContent(archive.entries.value("word/_rels/document.xml.rels"))) {
        for (QDomElement rel = relationshipsDocument.documentElement().firstChildElement(); !rel.isNull(); rel = rel.nextSiblingElement()) {
            if (rel.tagName() == "Relationship") {
                relationshipTargets.insert(rel.attribute("Id"), rel.attribute("Target"));
                relationshipTypes.insert(rel.attribute("Id"), rel.attribute("Type"));
            }
        }
    }

    QHash<QString, QChar> movieMarkers;
    int embeddedVideoIndex = 0;
    for (auto it = relationshipTargets.constBegin(); it != relationshipTargets.constEnd(); ++it) {
        if (!relationshipTypes.value(it.key()).endsWith("/movie"))
            continue;
        const QString target = it.value();
        const QByteArray bytes = archive.entries.value("word/" + target);
        const QString extension = QFileInfo(target).suffix().toLower();
        const QString path = cacheEmbeddedVideo(bytes, extension);
        if (path.isEmpty())
            continue;
        EmbeddedVideo video;
        video.marker = QChar(0xe000 + embeddedVideoIndex++);
        video.path = path;
        video.title = QFileInfo(target).fileName();
        loaded->videos.append(video);
        movieMarkers.insert(it.key(), video.marker);
    }

    const QHash<int, MediaFormat::Annotation> comments = readAnnotations(
        archive.entries.value("word/comments.xml"), MediaFormat::CommentAnnotation, QStringLiteral("comment"));
    const QHash<int, MediaFormat::Annotation> footnotes = readAnnotations(
        archive.entries.value("word/footnotes.xml"), MediaFormat::FootnoteAnnotation, QStringLiteral("footnote"));
    const QHash<int, MediaFormat::Annotation> endnotes = readAnnotations(
        archive.entries.value("word/endnotes.xml"), MediaFormat::EndnoteAnnotation, QStringLiteral("endnote"));
    const QHash<QString, MediaFormat::Annotation> sources = bibliographySources(archive);

    QHash<QString, QString> imageResources;
    QHash<QString, QSize> imageSizes;
    int imageIndex = 1;
    for (auto it = relationshipTargets.constBegin(); it != relationshipTargets.constEnd(); ++it) {
        QString target = it.value();
        if (!target.startsWith("media/"))
            continue;
        const QByteArray bytes = archive.entries.value("word/" + target);
        const QImage image = QImage::fromData(bytes);
        if (image.isNull())
            continue;
        const QString resource = "ixel-image://" + QString::number(imageIndex++);
        loaded->images.insert(resource, image);
        imageResources.insert(it.key(), resource);
        imageSizes.insert(it.key(), image.size());
    }

    QHash<QString, bool> orderedByNumLevel;
    if (archive.entries.contains("word/numbering.xml")) {
        QDomDocument numbering;
        if (numbering.setContent(archive.entries.value("word/numbering.xml"), QDomDocument::ParseOption::UseNamespaceProcessing)) {
            const QString wordNamespace = "http://schemas.openxmlformats.org/wordprocessingml/2006/main";
            QHash<QString, bool> abstractOrdered;
            const QDomNodeList abstractNums = numbering.elementsByTagNameNS(wordNamespace, "abstractNum");
            for (int i = 0; i < abstractNums.size(); ++i) {
                const QDomElement abstractNum = abstractNums.item(i).toElement();
                const QString id = abstractNum.attribute("w:abstractNumId", abstractNum.attribute("abstractNumId"));
                const QDomNodeList levels = abstractNum.elementsByTagNameNS(wordNamespace, "lvl");
                for (int levelIndex = 0; levelIndex < levels.size(); ++levelIndex) {
                    const QDomElement level = levels.item(levelIndex).toElement();
                    const QString levelId = level.attribute("w:ilvl", level.attribute("ilvl"));
                    const QDomElement format = firstDescendant(level, "numFmt");
                    abstractOrdered.insert(id + ":" + levelId, format.attribute("w:val", format.attribute("val")) == "decimal");
                }
            }
            const QDomNodeList nums = numbering.elementsByTagNameNS(wordNamespace, "num");
            for (int i = 0; i < nums.size(); ++i) {
                const QDomElement num = nums.item(i).toElement();
                const QString id = num.attribute("w:numId", num.attribute("numId"));
                const QDomElement abstract = firstDescendant(num, "abstractNumId");
                const QString abstractId = abstract.attribute("w:val", abstract.attribute("val"));
                for (int level = 0; level < 9; ++level)
                    orderedByNumLevel.insert(id + ":" + QString::number(level), abstractOrdered.value(abstractId + ":" + QString::number(level), false));
            }
        }
    }

    QDomDocument xml;
    const QDomDocument::ParseResult parseResult = xml.setContent(documentXml, QDomDocument::ParseOption::UseNamespaceProcessing);
    if (!parseResult) {
        if (error) *error = QStringLiteral("The DOCX XML is invalid at line %1: %2").arg(parseResult.errorLine).arg(parseResult.errorMessage);
        return false;
    }

    QVector<HtmlBodyItem> items;
    const QDomElement documentElement = xml.documentElement();
    const QDomElement body = firstDescendant(documentElement, "body");
    if (body.isNull()) {
        if (error) *error = QStringLiteral("This DOCX has no document body.");
        return false;
    }

    for (QDomElement child = body.firstChildElement(); !child.isNull(); child = child.nextSiblingElement()) {
        if (child.localName() == "p") {
            HtmlBodyItem item;
            item.html = readParagraph(child, imageResources, imageSizes, relationshipTargets, orderedByNumLevel, movieMarkers, comments, footnotes, endnotes, sources,
                                      &item.listItem, &item.ordered, &item.level);
            items.append(item);
        } else if (child.localName() == "tbl") {
            QString tableHtml = "<table border=\"0\" cellspacing=\"0\" cellpadding=\"8\">";
            for (QDomElement row = child.firstChildElement(); !row.isNull(); row = row.nextSiblingElement()) {
                if (row.localName() != "tr")
                    continue;
                tableHtml += "<tr>";
                for (QDomElement cell = row.firstChildElement(); !cell.isNull(); cell = cell.nextSiblingElement()) {
                    if (cell.localName() != "tc")
                        continue;
                    tableHtml += "<td>";
                    for (QDomElement paragraph = cell.firstChildElement(); !paragraph.isNull(); paragraph = paragraph.nextSiblingElement()) {
                        if (paragraph.localName() == "p") {
                            bool listItem = false, ordered = false;
                            int listLevel = 0;
                            tableHtml += readParagraph(paragraph, imageResources, imageSizes, relationshipTargets, orderedByNumLevel, movieMarkers, comments, footnotes, endnotes, sources,
                                                       &listItem, &ordered, &listLevel);
                        }
                    }
                    tableHtml += "</td>";
                }
                tableHtml += "</tr>";
            }
            tableHtml += "</table>";
            HtmlBodyItem item;
            item.html = tableHtml;
            items.append(item);
        }
    }

    QString html;
    for (int index = 0; index < items.size();) {
        if (items.at(index).listItem)
            html += renderListItems(items, &index, items.at(index).level);
        else
            html += items.at(index++).html;
    }

    loaded->html = html;
    loaded->plain = false;
    return true;
}

void DocumentIO::materializeEmbeddedVideos(QTextDocument *document, const LoadedDocument &loaded) {
    if (!document || loaded.videos.isEmpty())
        return;
    struct Placement {
        int position = 0;
        EmbeddedVideo video;
    };
    QVector<Placement> placements;
    const QString raw = document->toRawText();
    for (const EmbeddedVideo &video : loaded.videos) {
        int from = 0;
        while (true) {
            const int position = raw.indexOf(video.marker, from);
            if (position < 0)
                break;
            placements.append({position, video});
            from = position + 1;
        }
    }
    std::sort(placements.begin(), placements.end(), [](const Placement &a, const Placement &b) { return a.position > b.position; });
    for (const Placement &placement : placements) {
        QTextCursor cursor(document);
        cursor.setPosition(placement.position);
        cursor.setPosition(placement.position + 1, QTextCursor::KeepAnchor);
        QTextCharFormat format;
        format.setObjectType(MediaFormat::VideoObjectType);
        format.setProperty(MediaFormat::VideoPathProperty, placement.video.path);
        format.setProperty(MediaFormat::VideoTitleProperty, placement.video.title);
        format.setProperty(MediaFormat::MediaWidthProperty, placement.video.width);
        format.setProperty(MediaFormat::MediaHeightProperty, placement.video.height);
        cursor.insertText(QString(QChar(MediaFormat::ObjectReplacement)), format);
    }
}

bool DocumentIO::writeDocx(QTextDocument *document, const QString &path, QString *error) {
    DocxWriteContext context;
    QString body;
    QTextFrame *root = document->rootFrame();
    for (auto it = root->begin(); !it.atEnd(); ++it) {
        if (QTextFrame *frame = it.currentFrame()) {
            if (QTextTable *table = qobject_cast<QTextTable *>(frame))
                body += tableXml(&context, document, table);
        } else if (it.currentBlock().isValid()) {
            body += paragraphXml(&context, document, it.currentBlock());
        }
    }

    const QString documentXml = QStringLiteral(
        "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
        "<w:document xmlns:wpc=\"http://schemas.microsoft.com/office/word/2010/wordprocessingCanvas\" "
        "xmlns:mc=\"http://schemas.openxmlformats.org/markup-compatibility/2006\" "
        "xmlns:o=\"urn:schemas-microsoft-com:office:office\" "
        "xmlns:v=\"urn:schemas-microsoft-com:vml\" "
        "xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\" "
        "xmlns:m=\"http://schemas.openxmlformats.org/officeDocument/2006/math\" "
        "xmlns:wp14=\"http://schemas.microsoft.com/office/word/2010/wordprocessingDrawing\" "
        "xmlns:wp=\"http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing\" "
        "xmlns:w10=\"urn:schemas-microsoft-com:office:word\" "
        "xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\" "
        "xmlns:w14=\"http://schemas.microsoft.com/office/word/2010/wordml\" "
        "xmlns:wpg=\"http://schemas.microsoft.com/office/word/2010/wordprocessingGroup\" "
        "xmlns:wpi=\"http://schemas.microsoft.com/office/word/2010/wordprocessingInk\" "
        "xmlns:wne=\"http://schemas.microsoft.com/office/word/2006/wordml\" "
        "xmlns:wps=\"http://schemas.microsoft.com/office/word/2010/wordprocessingShape\" "
        "xmlns:a=\"http://schemas.openxmlformats.org/drawingml/2006/main\" "
        "xmlns:pic=\"http://schemas.openxmlformats.org/drawingml/2006/picture\" mc:Ignorable=\"w14 wp14\">"
        "<w:body>") + body + QStringLiteral(
        "<w:sectPr><w:pgSz w:w=\"11906\" w:h=\"16838\"/><w:pgMar w:top=\"1134\" w:right=\"1134\" w:bottom=\"1134\" w:left=\"1134\" w:header=\"708\" w:footer=\"708\" w:gutter=\"0\"/></w:sectPr>"
        "</w:body></w:document>");

    context.files.insert("word/document.xml", documentXml.toUtf8());
    context.files.insert("word/styles.xml", stylesXml().toUtf8());
    if (context.usesNumbering)
        context.files.insert("word/numbering.xml", numberingXml().toUtf8());
    if (!context.comments.isEmpty())
        context.files.insert("word/comments.xml", commentsXml(context.comments).toUtf8());
    if (!context.footnotes.isEmpty())
        context.files.insert("word/footnotes.xml", footnotesXml(context.footnotes).toUtf8());
    if (!context.endnotes.isEmpty())
        context.files.insert("word/endnotes.xml", endnotesXml(context.endnotes).toUtf8());
    if (context.usesRevisions)
        context.files.insert("word/settings.xml", QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?><w:settings xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\"><w:trackRevisions/></w:settings>").toUtf8());
    if (!context.citations.isEmpty()) {
        context.files.insert("customXml/item1.xml", sourcesXml(context.citations).toUtf8());
        context.files.insert("customXml/itemProps1.xml", R"XML(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<ds:datastoreItem ds:itemID="{6C3C8F83-6B69-4C93-8D8B-88E5D5C31801}" xmlns:ds="http://schemas.openxmlformats.org/officeDocument/2006/customXml"><ds:schemaRefs><ds:schemaRef ds:uri="http://schemas.openxmlformats.org/officeDocument/2006/bibliography"/></ds:schemaRefs></ds:datastoreItem>)XML");
        context.files.insert("customXml/_rels/item1.xml.rels", R"XML(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/customXmlProps" Target="itemProps1.xml"/></Relationships>)XML");
    }

    QString overrides =
        "<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
        "<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
        "<Default Extension=\"png\" ContentType=\"image/png\"/>"
        "<Default Extension=\"jpeg\" ContentType=\"image/jpeg\"/>"
        "<Default Extension=\"jpg\" ContentType=\"image/jpeg\"/>"
        "<Default Extension=\"gif\" ContentType=\"image/gif\"/>";
    for (const QString &extension : context.videoExtensions)
        overrides += "<Default Extension=\"" + extension + "\" ContentType=\"" + videoContentType(extension) + "\"/>";
    overrides += "<Override PartName=\"/word/document.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml\"/>"
        "<Override PartName=\"/word/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.styles+xml\"/>"
        "<Override PartName=\"/docProps/core.xml\" ContentType=\"application/vnd.openxmlformats-package.core-properties+xml\"/>"
        "<Override PartName=\"/docProps/app.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.extended-properties+xml\"/>";
    if (context.usesNumbering)
        overrides += "<Override PartName=\"/word/numbering.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.numbering+xml\"/>";
    if (!context.comments.isEmpty())
        overrides += "<Override PartName=\"/word/comments.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.comments+xml\"/>";
    if (!context.footnotes.isEmpty())
        overrides += "<Override PartName=\"/word/footnotes.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.footnotes+xml\"/>";
    if (!context.endnotes.isEmpty())
        overrides += "<Override PartName=\"/word/endnotes.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.endnotes+xml\"/>";
    if (!context.citations.isEmpty())
        overrides += "<Override PartName=\"/customXml/itemProps1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.customXmlProperties+xml\"/>";
    if (context.usesRevisions)
        overrides += "<Override PartName=\"/word/settings.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.wordprocessingml.settings+xml\"/>";
    context.files.insert("[Content_Types].xml", ("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?><Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">" + overrides + "</Types>").toUtf8());

    context.files.insert("_rels/.rels", R"XML(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships"><Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" Target="word/document.xml"/><Relationship Id="rId2" Type="http://schemas.openxmlformats.org/package/2006/relationships/metadata/core-properties" Target="docProps/core.xml"/><Relationship Id="rId3" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/extended-properties" Target="docProps/app.xml"/></Relationships>)XML");

    QString documentRelationships = "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\"/>";
    if (context.usesNumbering)
        documentRelationships += "<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/numbering\" Target=\"numbering.xml\"/>";
    if (!context.comments.isEmpty())
        documentRelationships += "<Relationship Id=\"rId3\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/comments\" Target=\"comments.xml\"/>";
    if (!context.footnotes.isEmpty())
        documentRelationships += "<Relationship Id=\"rId4\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/footnotes\" Target=\"footnotes.xml\"/>";
    if (!context.endnotes.isEmpty())
        documentRelationships += "<Relationship Id=\"rId7\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/endnotes\" Target=\"endnotes.xml\"/>";
    if (!context.citations.isEmpty())
        documentRelationships += "<Relationship Id=\"rId5\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/customXml\" Target=\"../customXml/item1.xml\"/>";
    if (context.usesRevisions)
        documentRelationships += "<Relationship Id=\"rId6\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/settings\" Target=\"settings.xml\"/>";
    documentRelationships += context.relationships;
    context.files.insert("word/_rels/document.xml.rels", ("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?><Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">" + documentRelationships + "</Relationships>").toUtf8());

    const QString now = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    QString title = document->metaInformation(QTextDocument::DocumentTitle);
    if (title.isEmpty())
        title = QFileInfo(path).completeBaseName();
    context.files.insert("docProps/core.xml", ("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?><cp:coreProperties xmlns:cp=\"http://schemas.openxmlformats.org/package/2006/metadata/core-properties\" xmlns:dc=\"http://purl.org/dc/elements/1.1/\" xmlns:dcterms=\"http://purl.org/dc/terms/\" xmlns:dcmitype=\"http://purl.org/dc/dcmitype/\" xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\"><dc:title>" + xmlEscape(title) + "</dc:title><dcterms:created xsi:type=\"dcterms:W3CDTF\">" + now + "</dcterms:created><dcterms:modified xsi:type=\"dcterms:W3CDTF\">" + now + "</dcterms:modified></cp:coreProperties>").toUtf8());
    context.files.insert("docProps/app.xml", R"XML(<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<Properties xmlns="http://schemas.openxmlformats.org/officeDocument/2006/extended-properties" xmlns:vt="http://schemas.openxmlformats.org/officeDocument/2006/docPropsVTypes"><Application>Ixel</Application></Properties>)XML");

    return writeBytesAtomically(path, ZipUtils::writeArchive(context.files), error);
}

bool DocumentIO::readDocument(const QString &path, LoadedDocument *loaded, QString *error) {
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix == "docx")
        return readDocx(path, loaded, error);

    if (suffix == "doc") {
        QTemporaryDir temporary;
        if (!temporary.isValid()) {
            if (error) *error = QStringLiteral("Could not create a temporary conversion directory.");
            return false;
        }
        QString conversionError;
        const bool converted = convertWithLibreOffice(path, temporary.path(), "docx", &conversionError);
        const QString convertedPath = temporary.filePath(QFileInfo(path).completeBaseName() + ".docx");
        if (converted && QFileInfo::exists(convertedPath))
            return readDocx(convertedPath, loaded, error);

        QString nativeError;
        if (LegacyDoc::readText(path, &loaded->plainText, &nativeError)) {
            loaded->plain = true;
            loaded->markdown = false;
            return true;
        }
        if (error) {
            *error = conversionError;
            if (!nativeError.isEmpty())
                *error += QStringLiteral(" Native DOC extraction also failed: ") + nativeError;
        }
        return false;
    }

    if (suffix == "rtf" || suffix == "odt") {
        QTemporaryDir temporary;
        if (!temporary.isValid()) {
            if (error) *error = QStringLiteral("Could not create a temporary conversion directory.");
            return false;
        }
        if (!convertWithLibreOffice(path, temporary.path(), "docx", error))
            return false;
        const QString converted = temporary.filePath(QFileInfo(path).completeBaseName() + ".docx");
        if (!QFileInfo::exists(converted)) {
            if (error) *error = QStringLiteral("The converter did not produce a DOCX file.");
            return false;
        }
        return readDocx(converted, loaded, error);
    }

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) *error = file.errorString();
        return false;
    }
    const QByteArray bytes = file.readAll();
    if (suffix == "html" || suffix == "htm") {
        loaded->html = QString::fromUtf8(bytes);
        loaded->plain = false;
        return true;
    }
    loaded->plainText = QString::fromUtf8(bytes);
    loaded->plain = suffix != "md";
    loaded->markdown = suffix == "md";
    return true;
}

bool DocumentIO::writeDocument(QTextDocument *document, const QString &path, QString *error) {
    const QString suffix = QFileInfo(path).suffix().toLower();
    if (suffix == "docx")
        return writeDocx(document, path, error);
    if (suffix == "txt")
        return writeBytesAtomically(path, document->toRawText().replace(QChar(0x2029), '\n').toUtf8(), error);
    if (suffix == "md")
        return writeBytesAtomically(path, document->toMarkdown().toUtf8(), error);
    if (suffix == "html" || suffix == "htm") {
        QString html = document->toHtml();
        // Standalone HTML embeds raster resources instead of referring to Qt's in-memory names.
        for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
            for (auto it = block.begin(); !it.atEnd(); ++it) {
                const QTextFragment fragment = it.fragment();
                if (!fragment.isValid() || !fragment.charFormat().isImageFormat())
                    continue;
                const QString name = fragment.charFormat().toImageFormat().name();
                const QImage image = resourceImage(document, name);
                if (image.isNull())
                    continue;
                const QString data = "data:image/png;base64," + QString::fromLatin1(pngBytes(image).toBase64());
                html.replace("src=\"" + name + "\"", "src=\"" + data + "\"");
            }
        }
        return writeBytesAtomically(path, html.toUtf8(), error);
    }
    if (suffix == "doc" || suffix == "rtf" || suffix == "odt") {
        QTemporaryDir temporary;
        if (!temporary.isValid()) {
            if (error) *error = QStringLiteral("Could not create a temporary conversion directory.");
            return false;
        }
        const QString docx = temporary.filePath("document.docx");
        if (!writeDocx(document, docx, error))
            return false;
        if (!convertWithLibreOffice(docx, temporary.path(), suffix, error))
            return false;
        const QString converted = temporary.filePath("document." + suffix);
        QFile input(converted);
        if (!input.open(QIODevice::ReadOnly)) {
            if (error) *error = QStringLiteral("The converter did not produce the requested file.");
            return false;
        }
        return writeBytesAtomically(path, input.readAll(), error);
    }
    if (error) *error = QStringLiteral("Unsupported file type. Save as DOCX, HTML, TXT, DOC, RTF, or ODT.");
    return false;
}

bool DocumentIO::exportPdf(QTextDocument *document, const QString &path, int videoObjectType, QObject *videoHandler, QString *error) {
    return exportPdf(document, path, videoObjectType, videoHandler, 0, nullptr, error);
}

bool DocumentIO::exportPdf(QTextDocument *document, const QString &path, int videoObjectType, QObject *videoHandler,
                           int annotationObjectType, QObject *annotationHandler, QString *error) {
    QPdfWriter writer(path);
    writer.setPdfVersion(QPagedPaintDevice::PdfVersion_1_6);
    writer.setPageSize(QPageSize(QPageSize::A4));
    writer.setPageMargins(QMarginsF(18, 18, 18, 18), QPageLayout::Millimeter);
    writer.setResolution(144);

    std::unique_ptr<QTextDocument> copy(document->clone());
    if (videoHandler)
        copy->documentLayout()->registerHandler(videoObjectType, videoHandler);
    if (annotationHandler)
        copy->documentLayout()->registerHandler(annotationObjectType, annotationHandler);
    const QRectF paint = writer.pageLayout().paintRectPixels(writer.resolution());
    copy->setPageSize(paint.size());
    copy->print(&writer);

    QFile output(path);
    if (!output.exists() || output.size() == 0) {
        if (error) *error = QStringLiteral("The PDF could not be written.");
        return false;
    }
    return true;
}
