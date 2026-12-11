#include <QDateTime>
#include <QDir>
#include <QDomDocument>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextList>
#include <QTextTable>
#include <QtTest>

#include "annotationdata.h"
#include "annotationobject.h"
#include "backend.h"
#include "documentio.h"
#include "legacydoc.h"
#include "mailmerge.h"
#include "mediaformat.h"
#include "revisiondata.h"
#include "revisionformat.h"
#include "theme.h"
#include "translator.h"
#include "ziputils.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

QVector<QTextCharFormat> annotationFormats(QTextDocument *document) {
    QVector<QTextCharFormat> formats;
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (fragment.isValid() && fragment.charFormat().objectType() == MediaFormat::AnnotationObjectType) {
                const int objectCount = qMax(1, fragment.text().count(QChar(MediaFormat::ObjectReplacement)));
                for (int copy = 0; copy < objectCount; ++copy)
                    formats.append(fragment.charFormat());
            }
        }
    }
    return formats;
}

QVector<int> semanticObjectOrder(QTextDocument *document) {
    QVector<int> order;
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid())
                continue;
            const QTextCharFormat format = fragment.charFormat();
            int objectKind = 0;
            if (format.isImageFormat())
                objectKind = 1;
            else if (format.objectType() == MediaFormat::AnnotationObjectType)
                objectKind = format.property(MediaFormat::AnnotationKindProperty).toInt() + 1;
            if (objectKind == 0)
                continue;
            const int objectCount = qMax(1, fragment.text().count(QChar(MediaFormat::ObjectReplacement)));
            for (int copy = 0; copy < objectCount; ++copy)
                order.append(objectKind);
        }
    }
    return order;
}

int imageObjectCount(QTextDocument *document) {
    int count = 0;
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (fragment.isValid() && fragment.charFormat().isImageFormat())
                ++count;
        }
    }
    return count;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

QList<MediaFormat::Annotation> annotationsInDocument(QTextDocument *document, int kind = 0) {
    QList<MediaFormat::Annotation> annotations;
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid() || fragment.charFormat().objectType() != MediaFormat::AnnotationObjectType)
                continue;
            const MediaFormat::Annotation annotation = MediaFormat::annotationFromFormat(fragment.charFormat());
            if (!kind || annotation.kind == kind)
                annotations.append(annotation);
        }
    }
    return annotations;
}

QTextCharFormat formatAt(QTextDocument *document, int position) {
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (fragment.isValid() && position >= fragment.position() && position < fragment.position() + fragment.length())
                return fragment.charFormat();
        }
    }
    return {};
}

void replaceRange(QTextDocument *document, int position, int length, const QString &replacement) {
    QTextCursor cursor(document);
    cursor.setPosition(position);
    cursor.setPosition(position + length, QTextCursor::KeepAnchor);
    cursor.insertText(replacement);
}

void deleteRange(QTextDocument *document, int position, int length) {
    QTextCursor cursor(document);
    cursor.setPosition(position);
    cursor.setPosition(position + length, QTextCursor::KeepAnchor);
    cursor.removeSelectedText();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

} // namespace

class IxelTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() { QQuickStyle::setStyle("Material"); }

    void docxRoundTripsTextFormattingAndImages() {
        QTemporaryDir dir;
        QTextDocument document;
        document.setHtml("<h1>Heading</h1><p>Plain <b>bold</b> <i>italic</i> text.</p>");
        QImage image(24, 18, QImage::Format_ARGB32);
        image.fill(QColor("#d40000"));
        document.addResource(QTextDocument::ImageResource, QUrl("test-image"), image);
        QTextCursor cursor(&document);
        cursor.movePosition(QTextCursor::End);
        QTextImageFormat imageFormat;
        imageFormat.setName("test-image");
        imageFormat.setWidth(12);
        imageFormat.setHeight(9);
        cursor.insertImage(imageFormat);

        const QString path = dir.filePath("roundtrip.docx");
        QString error;
        QVERIFY2(DocumentIO::writeDocx(&document, path, &error), qPrintable(error));
        QVERIFY(QFileInfo::exists(path));

        DocumentIO::LoadedDocument loaded;
        QVERIFY2(DocumentIO::readDocx(path, &loaded, &error), qPrintable(error));
        QVERIFY(loaded.html.contains("Heading"));
        QVERIFY(loaded.html.contains("bold"));
        QCOMPARE(loaded.images.size(), 1);
        QVERIFY(loaded.html.contains("src=\"ixel-image://"));
        QVERIFY(loaded.images.contains("ixel-image://1"));
        QVERIFY(loaded.html.contains("width=\"12\""));
        QVERIFY(loaded.html.contains("height=\"9\""));
    }

    void backendInsertsCitationsAndEquations() {
        Backend backend;
        backend.document()->setPlainText("Evidence ");
        const int end = backend.document()->characterCount() - 1;
        backend.updateCursor(end, end, end);

        QVERIFY2(backend.insertCitation("Ada Lovelace", "Notes on the Analytical Engine", "1843", ""), qPrintable(backend.statusMessage()));
        QVERIFY2(backend.insertCitation("Ada Lovelace", "More notes", "1843", ""), qPrintable(backend.statusMessage()));
        QVERIFY2(backend.insertCitation("Ada Lovelace", "Duplicate key source", "1843", "lovelace1843"), qPrintable(backend.statusMessage()));
        QVERIFY2(backend.insertEquation("E = mc² & α < β"), qPrintable(backend.statusMessage()));
        QVERIFY(!backend.insertCitation("Ada Lovelace", "", "1843", ""));
        QVERIFY(!backend.insertEquation("  "));
        QCOMPARE(backend.document()->toRawText().count(QChar(MediaFormat::ObjectReplacement)), 4);

        const QVector<QTextCharFormat> formats = annotationFormats(backend.document());
        QCOMPARE(formats.size(), 4);
        const QTextCharFormat citation = formats.at(0);
        QCOMPARE(citation.property(MediaFormat::AnnotationKindProperty).toInt(), MediaFormat::CitationAnnotation);
        QCOMPARE(citation.property(MediaFormat::AnnotationAuthorProperty).toString(), QString("Ada Lovelace"));
        QCOMPARE(citation.property(MediaFormat::AnnotationTitleProperty).toString(), QString("Notes on the Analytical Engine"));
        QCOMPARE(citation.property(MediaFormat::AnnotationDateProperty).toString(), QString("1843"));
        QCOMPARE(citation.property(MediaFormat::AnnotationKeyProperty).toString(), QString("lovelace1843"));
        QCOMPARE(citation.property(MediaFormat::AnnotationTextProperty).toString(), QString("(Ada Lovelace, 1843)"));
        QCOMPARE(AnnotationObject::displayText(citation), QString("(Ada Lovelace, 1843)"));

        const QTextCharFormat secondCitation = formats.at(1);
        QCOMPARE(secondCitation.property(MediaFormat::AnnotationTitleProperty).toString(), QString("More notes"));
        QCOMPARE(secondCitation.property(MediaFormat::AnnotationKeyProperty).toString(), QString("lovelace1843-more"));

        const QTextCharFormat explicitCollision = formats.at(2);
        QCOMPARE(explicitCollision.property(MediaFormat::AnnotationTitleProperty).toString(), QString("Duplicate key source"));
        QCOMPARE(explicitCollision.property(MediaFormat::AnnotationKeyProperty).toString(), QString("lovelace1843-duplicate"));

        const QTextCharFormat equation = formats.at(3);
        QCOMPARE(equation.property(MediaFormat::AnnotationKindProperty).toInt(), MediaFormat::EquationAnnotation);
        QCOMPARE(equation.property(MediaFormat::AnnotationTextProperty).toString(), QString("E = mc² & α < β"));
        QCOMPARE(AnnotationObject::displayText(equation), QString("E = mc² & α < β"));
    }

    void docxWritesAndReadsCitationsAndEquations() {
        QTemporaryDir dir;
        Backend backend;
        backend.document()->setPlainText("Evidence ");
        const int end = backend.document()->characterCount() - 1;
        backend.updateCursor(end, end, end);
        const QString author = QString::fromUtf8("Åsa & \"Borg\"");
        const QString title = QString::fromUtf8("Unicode <Science> & \"π\"");
        const QString equationText = QString::fromUtf8("α² + β² = γ² & x < 3");
        const QString imagePath = dir.filePath("pixel.png");
        QImage image(12, 8, QImage::Format_ARGB32);
        image.fill(QColor("#2277cc"));
        QVERIFY(image.save(imagePath));
        QVERIFY2(backend.insertImage(imagePath), qPrintable(backend.statusMessage()));
        const int afterImage = backend.document()->characterCount() - 1;
        backend.updateCursor(afterImage, afterImage, afterImage);
        QVERIFY(backend.insertCitation(author, title, "2024", "Key 42"));
        QVERIFY(backend.insertCitation(author, title, "2024", "Key 42"));
        QVERIFY(backend.insertEquation(equationText));
        QVERIFY(backend.insertEquation(equationText));
        const QVector<int> expectedOrder{1, MediaFormat::CitationAnnotation + 1, MediaFormat::CitationAnnotation + 1, MediaFormat::EquationAnnotation + 1, MediaFormat::EquationAnnotation + 1};
        QCOMPARE(semanticObjectOrder(backend.document()), expectedOrder);

        const QString path = dir.filePath("semantic.docx");
        QString error;
        QVERIFY2(DocumentIO::writeDocx(backend.document(), path, &error), qPrintable(error));
        ZipUtils::Archive archive;
        QVERIFY2(ZipUtils::readArchive(path, &archive, &error), qPrintable(error));
        const QString documentXml = QString::fromUtf8(archive.entries.value("word/document.xml"));
        QCOMPARE(documentXml.count("<m:oMath>"), 2);
        QVERIFY(documentXml.contains("<m:t xml:space=\"preserve\">α² + β² = γ² &amp; x &lt; 3</m:t>"));
        QCOMPARE(documentXml.count("<w:citation/>"), 2);
        QCOMPARE(documentXml.count(" CITATION Key-42 \\l 1033 "), 2);
        QVERIFY(documentXml.contains("<w:fldChar w:fldCharType=\"begin\"/>"));
        QVERIFY(documentXml.contains("<w:drawing>"));
        QVERIFY(!documentXml.contains("[Video:"));

        const QString sourcesXml = QString::fromUtf8(archive.entries.value("customXml/item1.xml"));
        QCOMPARE(sourcesXml.count("<b:Tag>Key-42</b:Tag>"), 1);
        QVERIFY(sourcesXml.contains("<b:Title>Unicode &lt;Science&gt; &amp; &quot;π&quot;</b:Title>"));
        QVERIFY(sourcesXml.contains("<b:Year>2024</b:Year>"));
        QVERIFY(archive.entries.contains("customXml/itemProps1.xml"));
        QVERIFY(archive.entries.contains("customXml/_rels/item1.xml.rels"));
        QVERIFY(QString::fromUtf8(archive.entries.value("[Content_Types].xml")).contains("customXmlProperties"));
        QVERIFY(QString::fromUtf8(archive.entries.value("word/_rels/document.xml.rels")).contains("relationships/customXml"));

        DocumentIO::LoadedDocument loaded;
        QVERIFY2(DocumentIO::readDocx(path, &loaded, &error), qPrintable(error));
        QTextDocument materialized;
        materialized.setHtml(loaded.html);
        QCOMPARE(MediaFormat::restoreAnnotationObjects(&materialized), 4);
        QCOMPARE(imageObjectCount(&materialized), 1);
        QCOMPARE(semanticObjectOrder(&materialized), expectedOrder);
        const QVector<QTextCharFormat> materializedFormats = annotationFormats(&materialized);
        QCOMPARE(materializedFormats.size(), 4);
        QCOMPARE(materializedFormats.at(0).property(MediaFormat::AnnotationKindProperty).toInt(), MediaFormat::CitationAnnotation);
        QCOMPARE(materializedFormats.at(0).property(MediaFormat::AnnotationKeyProperty).toString(), QString("Key-42"));
        QCOMPARE(materializedFormats.at(0).property(MediaFormat::AnnotationAuthorProperty).toString(), author);
        QCOMPARE(materializedFormats.at(0).property(MediaFormat::AnnotationTitleProperty).toString(), title);
        QCOMPARE(materializedFormats.at(0).property(MediaFormat::AnnotationDateProperty).toString(), QString("2024"));
        QCOMPARE(materializedFormats.at(0).property(MediaFormat::AnnotationTextProperty).toString(), "(" + author + ", 2024)");
        QCOMPARE(materializedFormats.at(1).property(MediaFormat::AnnotationKindProperty).toInt(), MediaFormat::CitationAnnotation);
        QCOMPARE(materializedFormats.at(1).property(MediaFormat::AnnotationKeyProperty).toString(), QString("Key-42"));
        QCOMPARE(materializedFormats.at(2).property(MediaFormat::AnnotationKindProperty).toInt(), MediaFormat::EquationAnnotation);
        QCOMPARE(materializedFormats.at(2).property(MediaFormat::AnnotationTextProperty).toString(), equationText);
        QCOMPARE(materializedFormats.at(3).property(MediaFormat::AnnotationKindProperty).toInt(), MediaFormat::EquationAnnotation);
        QCOMPARE(materializedFormats.at(3).property(MediaFormat::AnnotationTextProperty).toString(), equationText);

        Backend opened;
        QVERIFY2(opened.openDocument(path), qPrintable(opened.statusMessage()));
        QTRY_VERIFY_WITH_TIMEOUT(annotationFormats(opened.document()).size() == 4, 5000);
        QCOMPARE(imageObjectCount(opened.document()), 1);
        QCOMPARE(semanticObjectOrder(opened.document()), expectedOrder);
        const QVector<QTextCharFormat> formats = annotationFormats(opened.document());
        QCOMPARE(formats.at(0).property(MediaFormat::AnnotationKeyProperty).toString(), QString("Key-42"));
        QCOMPARE(formats.at(0).property(MediaFormat::AnnotationTitleProperty).toString(), title);
        QCOMPARE(formats.at(1).property(MediaFormat::AnnotationKeyProperty).toString(), QString("Key-42"));
        QCOMPARE(formats.at(2).property(MediaFormat::AnnotationTextProperty).toString(), equationText);
        QCOMPARE(formats.at(3).property(MediaFormat::AnnotationTextProperty).toString(), equationText);

        const QString pdf = dir.filePath("semantic.pdf");
        VideoObject videoObject;
        AnnotationObject annotationObject;
        QVERIFY2(DocumentIO::exportPdf(backend.document(), pdf, MediaFormat::VideoObjectType, &videoObject,
                                       MediaFormat::AnnotationObjectType, &annotationObject, &error), qPrintable(error));
        QVERIFY(QFileInfo(pdf).size() > 100);
    }

    void backendFormatsSelections() {
        Backend backend;
        backend.document()->setPlainText("Hello brave world");
        backend.updateCursor(0, 0, 5);
        backend.toggleBold();
        QVERIFY(backend.document()->toHtml().contains("font-weight"));

        backend.updateCursor(0, 0, 0);
        backend.applyStyle(1);
        QCOMPARE(backend.document()->firstBlock().blockFormat().headingLevel(), 1);
        backend.setAlignment(1);
        QVERIFY(backend.document()->firstBlock().blockFormat().alignment() & Qt::AlignHCenter);
    }

    void backendInsertsSemanticCommentsAndFootnotes() {
        Backend backend;
        backend.document()->setPlainText("Hello brave world");

        QVERIFY(!backend.insertComment(" ", "Ada"));
        QCOMPARE(backend.statusMessage(), QString("Enter comment text"));
        QVERIFY(!backend.insertFootnote(" "));
        QCOMPARE(backend.statusMessage(), QString("Enter footnote text"));
        QVERIFY(!backend.insertEndnote(" "));
        QCOMPARE(backend.statusMessage(), QString("Enter endnote text"));

        backend.updateCursor(11, 6, 11);
        QVERIFY2(backend.insertComment("Needs citation", "Ada"), qPrintable(backend.statusMessage()));
        QCOMPARE(backend.statusMessage(), QString("Comment inserted"));
        const QList<MediaFormat::Annotation> comments = annotationsInDocument(backend.document(), MediaFormat::CommentAnnotation);
        QCOMPARE(comments.size(), 1);
        QCOMPARE(comments.at(0).kind, MediaFormat::CommentAnnotation);
        QCOMPARE(comments.at(0).id, 1);
        QCOMPARE(comments.at(0).text, QString("Needs citation"));
        QCOMPARE(comments.at(0).author, QString("Ada"));
        QVERIFY(!comments.at(0).date.isEmpty());
        QVERIFY(QDateTime::fromString(comments.at(0).date, Qt::ISODate).isValid());
        QCOMPARE(comments.at(0).key, QString("brave"));

        const int end = backend.document()->characterCount() - 1;
        backend.updateCursor(end, end, end);
        QVERIFY2(backend.insertFootnote("First note"), qPrintable(backend.statusMessage()));
        QCOMPARE(backend.statusMessage(), QString("Footnote inserted"));
        const QList<MediaFormat::Annotation> footnotes = annotationsInDocument(backend.document(), MediaFormat::FootnoteAnnotation);
        QCOMPARE(footnotes.size(), 1);
        QCOMPARE(footnotes.at(0).kind, MediaFormat::FootnoteAnnotation);
        QCOMPARE(footnotes.at(0).id, 1);
        QCOMPARE(footnotes.at(0).text, QString("First note"));
        QVERIFY(backend.document()->toRawText().contains(QChar(MediaFormat::ObjectReplacement)));

        Backend ordering;
        ordering.document()->setPlainText("ab");
        const int orderingEnd = ordering.document()->characterCount() - 1;
        ordering.updateCursor(orderingEnd, orderingEnd, orderingEnd);
        QVERIFY(ordering.insertFootnote("later note"));
        ordering.updateCursor(0, 0, 0);
        QVERIFY(ordering.insertFootnote("early note"));
        QStringList visibleNotes;
        for (QTextBlock block = ordering.document()->begin(); block.isValid(); block = block.next()) {
            for (auto it = block.begin(); !it.atEnd(); ++it) {
                const QTextFragment fragment = it.fragment();
                if (!fragment.isValid() || fragment.charFormat().objectType() != MediaFormat::AnnotationObjectType)
                    continue;
                visibleNotes << AnnotationObject::displayText(fragment.charFormat(), ordering.document(), fragment.position());
            }
        }
        QCOMPARE(visibleNotes, QStringList({"1", "2"}));

        QVERIFY2(backend.insertEndnote("Final note"), qPrintable(backend.statusMessage()));
        QCOMPARE(backend.statusMessage(), QString("Endnote inserted"));
        const QList<MediaFormat::Annotation> endnotes = annotationsInDocument(backend.document(), MediaFormat::EndnoteAnnotation);
        QCOMPARE(endnotes.size(), 1);
        QCOMPARE(endnotes.at(0).kind, MediaFormat::EndnoteAnnotation);
        QCOMPARE(endnotes.at(0).id, 1);
        QCOMPARE(endnotes.at(0).text, QString("Final note"));

        Backend endnoteOrdering;
        endnoteOrdering.document()->setPlainText("ab");
        const int endnoteEnd = endnoteOrdering.document()->characterCount() - 1;
        endnoteOrdering.updateCursor(endnoteEnd, endnoteEnd, endnoteEnd);
        QVERIFY(endnoteOrdering.insertEndnote("later endnote"));
        endnoteOrdering.updateCursor(0, 0, 0);
        QVERIFY(endnoteOrdering.insertEndnote("early endnote"));
        QStringList visibleEndnotes;
        for (QTextBlock block = endnoteOrdering.document()->begin(); block.isValid(); block = block.next()) {
            for (auto it = block.begin(); !it.atEnd(); ++it) {
                const QTextFragment fragment = it.fragment();
                if (!fragment.isValid() || fragment.charFormat().objectType() != MediaFormat::AnnotationObjectType
                    || fragment.charFormat().property(MediaFormat::AnnotationKindProperty).toInt() != MediaFormat::EndnoteAnnotation)
                    continue;
                visibleEndnotes << AnnotationObject::displayText(fragment.charFormat(), endnoteOrdering.document(), fragment.position());
            }
        }
        QCOMPARE(visibleEndnotes, QStringList({"i", "ii"}));
}

    void backendTracksDocumentEdits() {
        Backend backend;
        backend.document()->setPlainText("base");
        backend.setTrackChanges(true);
        QTextCursor cursor(backend.document());
        cursor.movePosition(QTextCursor::End);
        cursor.insertText(" plus");

        QCOMPARE(backend.document()->toRawText(), QString("base plus"));
        QCOMPARE(backend.revisionCount(), 1);
        const QTextCharFormat inserted = formatAt(backend.document(), backend.document()->characterCount() - 2);
        QCOMPARE(inserted.property(RevisionFormat::TypeProperty).toInt(), RevisionFormat::Insertion);
        QVERIFY(inserted.fontUnderline());
        QVERIFY(!inserted.property(RevisionFormat::AuthorProperty).toString().isEmpty());
        QVERIFY(!inserted.property(RevisionFormat::DateProperty).toString().isEmpty());

        deleteRange(backend.document(), 0, 1);
        QCOMPARE(backend.document()->toRawText(), QString("base plus"));
        QCOMPARE(backend.revisionCount(), 2);
        const QTextCharFormat deleted = formatAt(backend.document(), 0);
        QCOMPARE(deleted.property(RevisionFormat::TypeProperty).toInt(), RevisionFormat::Deletion);
        QVERIFY(deleted.fontStrikeOut());

        backend.updateCursor(0, 0, 0);
        QVERIFY(backend.acceptChangeAtCursor());
        QCOMPARE(backend.document()->toRawText(), QString("ase plus"));
        QCOMPARE(backend.revisionCount(), 1);
        QCOMPARE(backend.rejectAllChanges(), 1);
        QCOMPARE(backend.document()->toRawText(), QString("ase"));
        QCOMPARE(backend.revisionCount(), 0);

        backend.updateCursor(0, 0, 3);
        backend.toggleBold();
        QCOMPARE(backend.revisionCount(), 0);
        QCOMPARE(backend.document()->toRawText(), QString("ase"));

        Backend typing;
        typing.setTrackChanges(true);
        QTextCursor typingCursor(typing.document());
        typingCursor.insertText("a");
        typingCursor.movePosition(QTextCursor::End);
        typingCursor.insertText("b");
        QCOMPARE(typing.document()->toRawText(), QString("ab"));
        QCOMPARE(typing.revisionCount(), 1);
        typing.updateCursor(0, 0, 0);
        typing.updateCursor(2, 2, 2);
        typingCursor.movePosition(QTextCursor::End);
        typingCursor.insertText("c");
        QCOMPARE(typing.document()->toRawText(), QString("abc"));
        QCOMPARE(typing.revisionCount(), 2);

        Backend continuedStamp;
        continuedStamp.setTrackChanges(true);
        QTextCursor continuedCursor(continuedStamp.document());
        continuedCursor.insertText("a");
        QTest::qWait(1100);
        continuedCursor.movePosition(QTextCursor::End);
        continuedCursor.insertText("b");
        QCOMPARE(continuedStamp.revisionCount(), 1);
        QCOMPARE(formatAt(continuedStamp.document(), 0).property(RevisionFormat::DateProperty),
                 formatAt(continuedStamp.document(), 1).property(RevisionFormat::DateProperty));
    }

    void backendAcceptsAndRejectsRepresentativeChanges() {
        Backend inserted;
        inserted.setTrackChanges(true);
        QTextCursor insertCursor(inserted.document());
        insertCursor.insertText("new text");
        QCOMPARE(inserted.acceptAllChanges(), 1);
        QCOMPARE(inserted.document()->toRawText(), QString("new text"));
        QCOMPARE(inserted.revisionCount(), 0);
        QVERIFY(!formatAt(inserted.document(), 0).fontUnderline());

        Backend deleted;
        deleted.document()->setPlainText("abc");
        deleted.setTrackChanges(true);
        deleteRange(deleted.document(), 1, 1);
        QCOMPARE(deleted.document()->toRawText(), QString("abc"));
        QCOMPARE(deleted.rejectAllChanges(), 1);
        QCOMPARE(deleted.document()->toRawText(), QString("abc"));
        QCOMPARE(deleted.revisionCount(), 0);
        QVERIFY(!formatAt(deleted.document(), 1).fontStrikeOut());

        Backend acceptedReplacement;
        acceptedReplacement.document()->setPlainText("hello world");
        acceptedReplacement.setTrackChanges(true);
        replaceRange(acceptedReplacement.document(), 6, 5, "there");
        QCOMPARE(acceptedReplacement.document()->toRawText(), QString("hello worldthere"));
        QCOMPARE(formatAt(acceptedReplacement.document(), 6).property(RevisionFormat::TypeProperty).toInt(), RevisionFormat::Deletion);
        QCOMPARE(formatAt(acceptedReplacement.document(), 11).property(RevisionFormat::TypeProperty).toInt(), RevisionFormat::Insertion);
        QCOMPARE(acceptedReplacement.acceptAllChanges(), 2);
        QCOMPARE(acceptedReplacement.document()->toRawText(), QString("hello there"));
        QCOMPARE(acceptedReplacement.revisionCount(), 0);

        Backend rejectedReplacement;
        rejectedReplacement.document()->setPlainText("hello world");
        rejectedReplacement.setTrackChanges(true);
        replaceRange(rejectedReplacement.document(), 6, 5, "there");
        QCOMPARE(rejectedReplacement.rejectAllChanges(), 2);
        QCOMPARE(rejectedReplacement.document()->toRawText(), QString("hello world"));
        QCOMPARE(rejectedReplacement.revisionCount(), 0);

        Backend cursorReplacement;
        cursorReplacement.document()->setPlainText("hello world");
        cursorReplacement.setTrackChanges(true);
        replaceRange(cursorReplacement.document(), 6, 5, "there");
        cursorReplacement.updateCursor(11, 11, 11);
        QVERIFY(cursorReplacement.acceptChangeAtCursor());
        QCOMPARE(cursorReplacement.document()->toRawText(), QString("hello there"));
        QCOMPARE(cursorReplacement.revisionCount(), 0);

        Backend formattedDeletion;
        formattedDeletion.document()->setHtml("<p>a <b>bold</b> z</p>");
        formattedDeletion.setTrackChanges(true);
        QTextCursor formattedCursor(formattedDeletion.document());
        formattedCursor.movePosition(QTextCursor::End);
        formattedCursor.insertText("!");
        deleteRange(formattedDeletion.document(), 2, 4);
        QCOMPARE(formattedDeletion.document()->toRawText(), QString("a bold z!"));
        QVERIFY(formatAt(formattedDeletion.document(), 2).fontWeight() >= QFont::Bold);
        QVERIFY(formatAt(formattedDeletion.document(), 2).fontStrikeOut());
        QCOMPARE(formattedDeletion.rejectAllChanges(), 2);
        QCOMPARE(formattedDeletion.document()->toRawText(), QString("a bold z"));
        QVERIFY(formatAt(formattedDeletion.document(), 2).fontWeight() >= QFont::Bold);
        QVERIFY(!formatAt(formattedDeletion.document(), 2).fontStrikeOut());

        Backend mixedDeletion;
        mixedDeletion.document()->setPlainText("base");
        mixedDeletion.setTrackChanges(true);
        QTextCursor mixedCursor(mixedDeletion.document());
        mixedCursor.movePosition(QTextCursor::End);
        mixedCursor.insertText("X");
        deleteRange(mixedDeletion.document(), 3, 2);
        QCOMPARE(mixedDeletion.document()->toRawText(), QString("base"));
        QCOMPARE(mixedDeletion.revisionCount(), 1);
        QCOMPARE(formatAt(mixedDeletion.document(), 3).property(RevisionFormat::TypeProperty).toInt(), RevisionFormat::Deletion);
        QCOMPARE(mixedDeletion.acceptAllChanges(), 1);
        QCOMPARE(mixedDeletion.document()->toRawText(), QString("bas"));

        Backend mixedRejection;
        mixedRejection.document()->setPlainText("base");
        mixedRejection.setTrackChanges(true);
        QTextCursor mixedRejectCursor(mixedRejection.document());
        mixedRejectCursor.movePosition(QTextCursor::End);
        mixedRejectCursor.insertText("X");
        deleteRange(mixedRejection.document(), 3, 2);
        QCOMPARE(mixedRejection.rejectAllChanges(), 1);
        QCOMPARE(mixedRejection.document()->toRawText(), QString("base"));
        QCOMPARE(mixedRejection.revisionCount(), 0);

        Backend imageDeletion;
        QImage image(4, 4, QImage::Format_ARGB32);
        image.fill(Qt::red);
        imageDeletion.document()->addResource(QTextDocument::ImageResource, QUrl(QStringLiteral("pixel")), image);
        QTextImageFormat imageFormat;
        imageFormat.setName(QStringLiteral("pixel"));
        imageFormat.setWidth(4);
        imageFormat.setHeight(4);
        QTextCursor imageCursor(imageDeletion.document());
        imageCursor.insertImage(imageFormat);
        QCOMPARE(imageObjectCount(imageDeletion.document()), 1);
        imageDeletion.setTrackChanges(true);
        deleteRange(imageDeletion.document(), 0, 1);
        QCOMPARE(imageObjectCount(imageDeletion.document()), 1);
        QCOMPARE(imageDeletion.revisionCount(), 1);
        QCOMPARE(imageDeletion.rejectAllChanges(), 1);
        QCOMPARE(imageObjectCount(imageDeletion.document()), 1);
        QCOMPARE(imageDeletion.revisionCount(), 0);

        Backend repeatedDeletion;
        repeatedDeletion.document()->setPlainText("abc");
        repeatedDeletion.setTrackChanges(true);
        deleteRange(repeatedDeletion.document(), 1, 1);
        deleteRange(repeatedDeletion.document(), 1, 1);
        QCOMPARE(repeatedDeletion.document()->toRawText(), QString("abc"));
        QCOMPARE(repeatedDeletion.revisionCount(), 1);
        QCOMPARE(repeatedDeletion.rejectAllChanges(), 1);
        QCOMPARE(repeatedDeletion.document()->toRawText(), QString("abc"));

        Backend continuedDeletionStamp;
        continuedDeletionStamp.document()->setPlainText("abc");
        continuedDeletionStamp.setTrackChanges(true);
        deleteRange(continuedDeletionStamp.document(), 1, 1);
        QTest::qWait(1100);
        deleteRange(continuedDeletionStamp.document(), 0, 1);
        QCOMPARE(continuedDeletionStamp.revisionCount(), 1);
        QCOMPARE(formatAt(continuedDeletionStamp.document(), 0).property(RevisionFormat::DateProperty),
                 formatAt(continuedDeletionStamp.document(), 1).property(RevisionFormat::DateProperty));

        Backend independentAdjacent;
        independentAdjacent.document()->setPlainText("abc");
        independentAdjacent.setTrackChanges(true);
        deleteRange(independentAdjacent.document(), 1, 1);
        QTextCursor adjacentCursor(independentAdjacent.document());
        adjacentCursor.setPosition(2);
        adjacentCursor.insertText("X");
        independentAdjacent.updateCursor(3, 3, 3);
        QVERIFY(independentAdjacent.acceptChangeAtCursor());
        QCOMPARE(independentAdjacent.document()->toRawText(), QString("abXc"));
        QCOMPARE(independentAdjacent.revisionCount(), 1);
        QCOMPARE(formatAt(independentAdjacent.document(), 1).property(RevisionFormat::TypeProperty).toInt(), RevisionFormat::Deletion);

        Backend trackedReplaceCurrent;
        trackedReplaceCurrent.document()->setPlainText("ab");
        trackedReplaceCurrent.setTrackChanges(true);
        trackedReplaceCurrent.updateCursor(0, 0, 1);
        QSignalSpy cursorSpy(&trackedReplaceCurrent, &Backend::cursorSelectionRequested);
        QVERIFY(trackedReplaceCurrent.replaceCurrent("a", "x"));
        QCOMPARE(trackedReplaceCurrent.document()->toRawText(), QString("axb"));
        QCOMPARE(formatAt(trackedReplaceCurrent.document(), 0).property(RevisionFormat::TypeProperty).toInt(), RevisionFormat::Deletion);
        QCOMPARE(formatAt(trackedReplaceCurrent.document(), 1).property(RevisionFormat::TypeProperty).toInt(), RevisionFormat::Insertion);
        QVERIFY(!cursorSpy.isEmpty());
        QCOMPARE(cursorSpy.last().at(0).toInt(), 1);
        QCOMPARE(cursorSpy.last().at(1).toInt(), 2);

        Backend bulkReplacement;
        bulkReplacement.document()->setPlainText("a x a");
        bulkReplacement.setTrackChanges(true);
        QCOMPARE(bulkReplacement.replaceAll("a", "b"), 2);
        QCOMPARE(bulkReplacement.document()->toRawText(), QString("b x b"));
        QCOMPARE(bulkReplacement.revisionCount(), 0);
    }

    void docxWritesTrackedChangesAndPdfExports() {
        QTemporaryDir dir;
        Backend backend;
        backend.document()->setPlainText("hello world");
        backend.setTrackChanges(true);
        replaceRange(backend.document(), 6, 5, "there");

        const QString docx = dir.filePath("tracked.docx");
        QString error;
        QVERIFY2(DocumentIO::writeDocx(backend.document(), docx, &error), qPrintable(error));
        ZipUtils::Archive archive;
        QVERIFY2(ZipUtils::readArchive(docx, &archive, &error), qPrintable(error));
        const QString xml = QString::fromUtf8(archive.entries.value("word/document.xml"));
        QDomDocument parsed;
        QVERIFY(parsed.setContent(xml.toUtf8()));
        QVERIFY(xml.contains("<w:ins"));
        QVERIFY(xml.contains("<w:del"));
        QVERIFY(xml.contains("w:author="));
        QVERIFY(xml.contains("w:date="));
        QVERIFY(xml.contains("<w:delText xml:space=\"preserve\">world</w:delText>"));
        QVERIFY(xml.contains("<w:t xml:space=\"preserve\">there</w:t>"));
        QVERIFY(!xml.contains("047857"));
        QVERIFY(!xml.contains("DC2626"));
        QSet<QString> revisionIds;
        for (const QString &tag : {QString("w:ins"), QString("w:del")}) {
            const QDomNodeList elements = parsed.elementsByTagName(tag);
            for (int i = 0; i < elements.size(); ++i) {
                const QString id = elements.at(i).toElement().attribute("w:id");
                QVERIFY(!id.isEmpty());
                QVERIFY(!revisionIds.contains(id));
                revisionIds.insert(id);
            }
        }
        QCOMPARE(revisionIds.size(), 2);
        QVERIFY(QString::fromUtf8(archive.entries.value("word/settings.xml")).contains("<w:trackRevisions/>"));
        QVERIFY(QString::fromUtf8(archive.entries.value("[Content_Types].xml")).contains("/word/settings.xml"));
        QVERIFY(QString::fromUtf8(archive.entries.value("word/_rels/document.xml.rels")).contains("Target=\"settings.xml\""));

        Backend opened;
        QVERIFY2(opened.openDocument(docx), qPrintable(opened.statusMessage()));
        QTRY_COMPARE_WITH_TIMEOUT(opened.document()->toRawText(), QString("hello worldthere"), 5000);
        QCOMPARE(opened.revisionCount(), 2);
        QCOMPARE(formatAt(opened.document(), 6).property(RevisionFormat::TypeProperty).toInt(), RevisionFormat::Deletion);
        QCOMPARE(formatAt(opened.document(), 11).property(RevisionFormat::TypeProperty).toInt(), RevisionFormat::Insertion);
        QCOMPARE(opened.rejectAllChanges(), 2);
        QCOMPARE(opened.document()->toRawText(), QString("hello world"));
        QCOMPARE(opened.revisionCount(), 0);

        Backend linked;
        linked.setTrackChanges(true);
        linked.insertHyperlink("site", "example.com");
        const QString linkedDocx = dir.filePath("linked.docx");
        QVERIFY2(DocumentIO::writeDocx(linked.document(), linkedDocx, &error), qPrintable(error));
        QVERIFY2(ZipUtils::readArchive(linkedDocx, &archive, &error), qPrintable(error));
        const QString linkedXml = QString::fromUtf8(archive.entries.value("word/document.xml"));
        QVERIFY(linkedXml.contains("<w:hyperlink"));
        QVERIFY(linkedXml.indexOf("<w:hyperlink") < linkedXml.indexOf("<w:ins"));

        Backend openedLink;
        QVERIFY2(openedLink.openDocument(linkedDocx), qPrintable(openedLink.statusMessage()));
        QTRY_COMPARE_WITH_TIMEOUT(openedLink.document()->toRawText(), QString("site"), 5000);
        QCOMPARE(openedLink.revisionCount(), 1);
        const QTextCharFormat linkedFormat = formatAt(openedLink.document(), 0);
        QCOMPARE(linkedFormat.property(RevisionFormat::TypeProperty).toInt(), RevisionFormat::Insertion);
        QVERIFY(linkedFormat.isAnchor());
        QCOMPARE(linkedFormat.anchorHref(), QString("https://example.com"));

        Backend formatted;
        formatted.setTrackChanges(true);
        QTextCursor formattedCursor(formatted.document());
        QTextCharFormat boldFormat;
        boldFormat.setFontWeight(QFont::Bold);
        formattedCursor.insertText("bo", boldFormat);
        QTextCharFormat plainFormat;
        plainFormat.setFontWeight(QFont::Normal);
        formattedCursor.insertText("ld", plainFormat);
        QVERIFY(formatAt(formatted.document(), 0).fontWeight() >= QFont::Bold);
        QVERIFY(formatAt(formatted.document(), 2).fontWeight() < QFont::Bold);
        const QString formattedDocx = dir.filePath("formatted-revision.docx");
        QVERIFY2(DocumentIO::writeDocx(formatted.document(), formattedDocx, &error), qPrintable(error));
        Backend openedFormatted;
        QVERIFY2(openedFormatted.openDocument(formattedDocx), qPrintable(openedFormatted.statusMessage()));
        QTRY_COMPARE_WITH_TIMEOUT(openedFormatted.document()->toRawText(), QString("bold"), 5000);
        QCOMPARE(openedFormatted.revisionCount(), 1);
        QVERIFY(formatAt(openedFormatted.document(), 0).fontWeight() >= QFont::Bold);
        QVERIFY(formatAt(openedFormatted.document(), 2).fontWeight() < QFont::Bold);
        QCOMPARE(openedFormatted.acceptAllChanges(), 1);
        QVERIFY(formatAt(openedFormatted.document(), 0).fontWeight() >= QFont::Bold);
        QVERIFY(formatAt(openedFormatted.document(), 2).fontWeight() < QFont::Bold);

        const QString pdf = dir.filePath("tracked.pdf");
        QVERIFY2(DocumentIO::exportPdf(backend.document(), pdf, MediaFormat::VideoObjectType, nullptr,
                                      MediaFormat::AnnotationObjectType, nullptr, &error), qPrintable(error));
        QVERIFY(QFileInfo(pdf).size() > 100);
        QVERIFY(formatAt(backend.document(), 6).fontStrikeOut());
        QVERIFY(formatAt(backend.document(), 11).fontUnderline());
    }

    void backendSavesOpensMediaAndExportsPdf() {
        QTemporaryDir dir;
        Backend backend;
        backend.document()->setPlainText("A small document\nwith two paragraphs.");
        const QString docx = dir.filePath("small.docx");
        QVERIFY2(backend.saveDocument(docx), qPrintable(backend.statusMessage()));
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo(docx).size() > 0, 5000);

        Backend opened;
        QVERIFY2(opened.openDocument(docx), qPrintable(opened.statusMessage()));
        QTRY_VERIFY_WITH_TIMEOUT(opened.document()->toPlainText().contains("A small document"), 5000);
        QVERIFY(opened.document()->toPlainText().contains("two paragraphs"));

        QImage image(10, 8, QImage::Format_ARGB32);
        image.fill(QColor("#2277cc"));
        const QString png = dir.filePath("pixel.png");
        QVERIFY(image.save(png));
        opened.updateCursor(opened.document()->characterCount() - 1, opened.document()->characterCount() - 1, opened.document()->characterCount() - 1);
        QVERIFY2(opened.insertImage(png), qPrintable(opened.statusMessage()));
        QVERIFY(opened.document()->toHtml().contains("ixel-image"));

        const QString video = dir.filePath("clip.mp4");
        QVERIFY(write(video, "not really a video, only a document object"));
        QVERIFY2(opened.insertVideo(video), qPrintable(opened.statusMessage()));
        QVERIFY(opened.document()->toRawText().contains(QChar(MediaFormat::ObjectReplacement)));

        const QString pdf = dir.filePath("small.pdf");
        QVERIFY2(opened.exportPdf(pdf), qPrintable(opened.statusMessage()));
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo(pdf).size() > 100, 5000);
    }


    void backendWordCoreToolsWork() {
        Backend listBackend;
        listBackend.document()->setPlainText("parent");
        listBackend.updateCursor(0, 0, 0);
        listBackend.toggleList(false);
        QCOMPARE(listBackend.document()->firstBlock().textList()->format().indent(), 1);
        listBackend.indent(true);
        QCOMPARE(listBackend.document()->firstBlock().textList()->format().indent(), 2);
        listBackend.indent(false);
        QCOMPARE(listBackend.document()->firstBlock().textList()->format().indent(), 1);
        listBackend.indent(false);
        QVERIFY(!listBackend.document()->firstBlock().textList());

        Backend backend;
        backend.document()->setPlainText("Alpha beta gamma. Alpha again.");
        backend.updateCursor(0, 0, 0);
        QVERIFY(backend.findNext("alpha"));
        QVERIFY(backend.replaceCurrent("alpha", "omega"));
        QCOMPARE(backend.replaceAll("alpha", "omega"), 1);
        QVERIFY(backend.document()->toPlainText().contains("omega beta gamma"));
        QVERIFY(backend.document()->toPlainText().contains("omega again"));

        backend.updateCursor(backend.document()->characterCount() - 1, backend.document()->characterCount() - 1,
                             backend.document()->characterCount() - 1);
        backend.insertTable(2, 3);
        QTextFrame *root = backend.document()->rootFrame();
        bool foundTable = false;
        for (QTextFrame *frame : root->childFrames())
            foundTable = foundTable || qobject_cast<QTextTable *>(frame);
        QVERIFY(foundTable);

        backend.insertHyperlink("Ink", "https://example.com");
        QVERIFY(backend.document()->toHtml().contains("https://example.com"));
        backend.insertPageBreak();
        QVERIFY(backend.document()->toHtml().size() > 0);
        backend.insertText("©");
        QVERIFY(backend.document()->toPlainText().contains("©"));
    }

    void docxRoundTripsTablesLinksAndLists() {
        QTemporaryDir dir;
        QTextDocument document;
        QTextCursor cursor(&document);
        cursor.insertText("Before");
        QTextListFormat listFormat;
        listFormat.setStyle(QTextListFormat::ListDisc);
        cursor.insertBlock();
        cursor.createList(listFormat);
        cursor.insertText("bullet");
        cursor.insertBlock();
        QTextCharFormat plain;
        cursor.insertText("after", plain);
        cursor.insertBlock();
        cursor.insertTable(2, 2);
        cursor.insertText("cell one");
        cursor.movePosition(QTextCursor::End);
        QTextCharFormat link;
        link.setAnchor(true);
        link.setAnchorHref("https://example.com");
        cursor.insertText("linked", link);

        const QString path = dir.filePath("structures.docx");
        QString error;
        QVERIFY2(DocumentIO::writeDocx(&document, path, &error), qPrintable(error));
        DocumentIO::LoadedDocument loaded;
        QVERIFY2(DocumentIO::readDocx(path, &loaded, &error), qPrintable(error));
        QVERIFY(loaded.html.contains("<ul>"));
        QVERIFY(loaded.html.contains("cell one"));
        QVERIFY(loaded.html.contains("https://example.com"));

        QTextDocument nestedDocument;
        QTextCursor nestedCursor(&nestedDocument);
        QTextListFormat topList;
        topList.setStyle(QTextListFormat::ListDisc);
        nestedCursor.createList(topList);
        nestedCursor.insertText("parent");
        nestedCursor.insertBlock();
        QTextListFormat childList = topList;
        childList.setIndent(2);
        nestedCursor.createList(childList);
        nestedCursor.insertText("child");
        const QString nestedPath = dir.filePath("nested-list.docx");
        QVERIFY2(DocumentIO::writeDocx(&nestedDocument, nestedPath, &error), qPrintable(error));
        DocumentIO::LoadedDocument nestedLoaded;
        QVERIFY2(DocumentIO::readDocx(nestedPath, &nestedLoaded, &error), qPrintable(error));
        QVERIFY(nestedLoaded.html.contains("parent<ul>"));
        QVERIFY(nestedLoaded.html.contains("<li>child</li>"));

        QTextDocument spacingDocument;
        QTextCursor spacingCursor(&spacingDocument);
        QTextBlockFormat spacingFormat;
        spacingFormat.setTopMargin(12);
        spacingFormat.setBottomMargin(18);
        spacingFormat.setIndent(2);
        spacingFormat.setLineHeight(150, QTextBlockFormat::ProportionalHeight);
        spacingCursor.setBlockFormat(spacingFormat);
        spacingCursor.insertText("spaced");
        const QString spacingPath = dir.filePath("spacing.docx");
        QVERIFY2(DocumentIO::writeDocx(&spacingDocument, spacingPath, &error), qPrintable(error));
        DocumentIO::LoadedDocument spacingLoaded;
        QVERIFY2(DocumentIO::readDocx(spacingPath, &spacingLoaded, &error), qPrintable(error));
        QTextDocument spacingRoundTrip;
        spacingRoundTrip.setHtml(spacingLoaded.html);
        const QTextBlockFormat spacingRoundTripFormat = spacingRoundTrip.firstBlock().blockFormat();
        QCOMPARE(spacingRoundTripFormat.topMargin(), 12.0);
        QCOMPARE(spacingRoundTripFormat.bottomMargin(), 18.0);
        QCOMPARE(spacingRoundTripFormat.indent(), 2);
        QCOMPARE(spacingRoundTripFormat.lineHeight(), 150.0);
    }

    void docxWritesAnnotationPackageParts() {
        QTemporaryDir dir;
        Backend backend;
        backend.document()->setPlainText("Hello brave world");
        backend.updateCursor(11, 6, 11);
        QVERIFY(backend.insertComment("A useful comment", "Ada Lovelace"));
        const int end = backend.document()->characterCount() - 1;
        backend.updateCursor(end, end, end);
        QVERIFY(backend.insertFootnote("A useful footnote"));
        QVERIFY(backend.insertEndnote("A useful endnote"));

        const QString path = dir.filePath("annotated.docx");
        QString error;
        QVERIFY2(DocumentIO::writeDocx(backend.document(), path, &error), qPrintable(error));
        ZipUtils::Archive archive;
        QVERIFY2(ZipUtils::readArchive(path, &archive, &error), qPrintable(error));
        QVERIFY(archive.entries.contains("word/comments.xml"));
        QVERIFY(archive.entries.contains("word/footnotes.xml"));
        QVERIFY(archive.entries.contains("word/endnotes.xml"));

        const QString documentXml = QString::fromUtf8(archive.entries.value("word/document.xml"));
        QVERIFY(documentXml.contains("<w:commentRangeStart w:id=\"1\"/>"));
        QVERIFY(documentXml.contains("<w:commentRangeEnd w:id=\"1\"/>"));
        QVERIFY(documentXml.contains("<w:commentReference w:id=\"1\"/>"));
        QVERIFY(documentXml.contains("<w:footnoteReference w:id=\"1\"/>"));
        QVERIFY(documentXml.contains("<w:endnoteReference w:id=\"1\"/>"));
        QVERIFY(documentXml.indexOf("<w:commentRangeStart") < documentXml.indexOf("brave"));
        QVERIFY(documentXml.indexOf("brave") < documentXml.indexOf("<w:commentRangeEnd"));
        QVERIFY(documentXml.indexOf("<w:commentRangeEnd") < documentXml.indexOf("<w:commentReference"));

        const QString commentsXml = QString::fromUtf8(archive.entries.value("word/comments.xml"));
        QVERIFY(commentsXml.contains("<w:comment w:id=\"1\""));
        QVERIFY(commentsXml.contains("w:author=\"Ada Lovelace\""));
        QVERIFY(commentsXml.contains("w:date=\""));
        QVERIFY(commentsXml.contains("A useful comment"));
        QVERIFY(commentsXml.contains("<w:annotationRef/>"));

        const QString footnotesXml = QString::fromUtf8(archive.entries.value("word/footnotes.xml"));
        QVERIFY(footnotesXml.contains("<w:footnote w:type=\"separator\" w:id=\"-1\">"));
        QVERIFY(footnotesXml.contains("<w:footnote w:type=\"continuationSeparator\" w:id=\"0\">"));
        QVERIFY(footnotesXml.contains("<w:footnote w:id=\"1\">"));
        QVERIFY(footnotesXml.contains("A useful footnote"));
        QVERIFY(footnotesXml.contains("<w:footnoteRef/>"));

        const QString endnotesXml = QString::fromUtf8(archive.entries.value("word/endnotes.xml"));
        QVERIFY(endnotesXml.contains("<w:endnote w:type=\"separator\" w:id=\"-1\">"));
        QVERIFY(endnotesXml.contains("<w:endnote w:type=\"continuationSeparator\" w:id=\"0\">"));
        QVERIFY(endnotesXml.contains("<w:endnote w:id=\"1\">"));
        QVERIFY(endnotesXml.contains("A useful endnote"));
        QVERIFY(endnotesXml.contains("<w:endnoteRef/>"));

        const QString relationships = QString::fromUtf8(archive.entries.value("word/_rels/document.xml.rels"));
        QVERIFY(relationships.contains("relationships/comments\" Target=\"comments.xml\""));
        QVERIFY(relationships.contains("relationships/footnotes\" Target=\"footnotes.xml\""));
        QVERIFY(relationships.contains("relationships/endnotes\" Target=\"endnotes.xml\""));
        const QString contentTypes = QString::fromUtf8(archive.entries.value("[Content_Types].xml"));
        QVERIFY(contentTypes.contains("/word/comments.xml"));
        QVERIFY(contentTypes.contains("wordprocessingml.comments+xml"));
        QVERIFY(contentTypes.contains("/word/footnotes.xml"));
        QVERIFY(contentTypes.contains("wordprocessingml.footnotes+xml"));
        QVERIFY(contentTypes.contains("/word/endnotes.xml"));
        QVERIFY(contentTypes.contains("wordprocessingml.endnotes+xml"));
        const QString styles = QString::fromUtf8(archive.entries.value("word/styles.xml"));
        QVERIFY(styles.contains("w:styleId=\"CommentText\""));
        QVERIFY(styles.contains("w:styleId=\"CommentReference\""));
        QVERIFY(styles.contains("w:styleId=\"FootnoteText\""));
        QVERIFY(styles.contains("w:styleId=\"FootnoteReference\""));
        QVERIFY(styles.contains("w:styleId=\"EndnoteText\""));
        QVERIFY(styles.contains("w:styleId=\"EndnoteReference\""));

        for (const char *part : {"word/document.xml", "word/comments.xml", "word/footnotes.xml", "word/endnotes.xml", "word/styles.xml", "word/_rels/document.xml.rels", "[Content_Types].xml"}) {
            QDomDocument xml;
            const QDomDocument::ParseResult parsed = xml.setContent(archive.entries.value(QString::fromLatin1(part)), QDomDocument::ParseOption::UseNamespaceProcessing);
            QVERIFY2(parsed, qPrintable(QStringLiteral("%1: %2").arg(QString::fromLatin1(part), parsed.errorMessage)));
        }

        QTextDocument plainDocument;
        plainDocument.setPlainText("No annotations");
        const QString plainPath = dir.filePath("plain.docx");
        QVERIFY2(DocumentIO::writeDocx(&plainDocument, plainPath, &error), qPrintable(error));
        ZipUtils::Archive plainArchive;
        QVERIFY2(ZipUtils::readArchive(plainPath, &plainArchive, &error), qPrintable(error));
        QVERIFY(!plainArchive.entries.contains("word/comments.xml"));
        QVERIFY(!plainArchive.entries.contains("word/footnotes.xml"));
        QVERIFY(!plainArchive.entries.contains("word/endnotes.xml"));
        QVERIFY(!QString::fromUtf8(plainArchive.entries.value("word/_rels/document.xml.rels")).contains("relationships/comments"));
        QVERIFY(!QString::fromUtf8(plainArchive.entries.value("[Content_Types].xml")).contains("wordprocessingml.comments+xml"));
    }

    void docxRejectsMalformedPackage() {
        QTemporaryDir dir;
        const QString path = dir.filePath("broken.docx");
        QVERIFY(write(path, "not a zip"));
        DocumentIO::LoadedDocument loaded;
        QString error;
        QVERIFY(!DocumentIO::readDocx(path, &loaded, &error));
        QVERIFY(!error.isEmpty());
    }

    void docxRoundTripsSemanticCommentsAndFootnotes() {
        QTemporaryDir dir;
        Backend source;
        source.document()->setPlainText("Hello brave world");
        source.updateCursor(11, 6, 11);
        QVERIFY(source.insertComment("Needs <careful> review & approval", "Ada \"Editor\""));
        const int end = source.document()->characterCount() - 1;
        source.updateCursor(end, end, end);
        QVERIFY(source.insertFootnote("First footnote\nsecond line"));
        QVERIFY(source.insertEndnote("Final endnote\nsecond line"));
        const QList<MediaFormat::Annotation> sourceComments = annotationsInDocument(source.document(), MediaFormat::CommentAnnotation);
        const QList<MediaFormat::Annotation> sourceFootnotes = annotationsInDocument(source.document(), MediaFormat::FootnoteAnnotation);
        const QList<MediaFormat::Annotation> sourceEndnotes = annotationsInDocument(source.document(), MediaFormat::EndnoteAnnotation);
        QCOMPARE(sourceComments.size(), 1);
        QCOMPARE(sourceFootnotes.size(), 1);
        QCOMPARE(sourceEndnotes.size(), 1);

        const QString path = dir.filePath("semantic.docx");
        QVERIFY2(source.saveDocument(path), qPrintable(source.statusMessage()));
        QTRY_COMPARE_WITH_TIMEOUT(source.statusMessage(), QString("Saved"), 5000);
        Backend opened;
        QVERIFY2(opened.openDocument(path), qPrintable(opened.statusMessage()));
        QTRY_VERIFY_WITH_TIMEOUT(annotationsInDocument(opened.document()).size() == 3, 5000);

        const QList<MediaFormat::Annotation> comments = annotationsInDocument(opened.document(), MediaFormat::CommentAnnotation);
        const QList<MediaFormat::Annotation> footnotes = annotationsInDocument(opened.document(), MediaFormat::FootnoteAnnotation);
        const QList<MediaFormat::Annotation> endnotes = annotationsInDocument(opened.document(), MediaFormat::EndnoteAnnotation);
        QCOMPARE(comments.size(), 1);
        QCOMPARE(footnotes.size(), 1);
        QCOMPARE(endnotes.size(), 1);
        QCOMPARE(comments.at(0).kind, MediaFormat::CommentAnnotation);
        QCOMPARE(comments.at(0).id, sourceComments.at(0).id);
        QCOMPARE(comments.at(0).text, sourceComments.at(0).text);
        QCOMPARE(comments.at(0).author, sourceComments.at(0).author);
        QCOMPARE(comments.at(0).date, sourceComments.at(0).date);
        QCOMPARE(comments.at(0).key, QString("brave"));
        QCOMPARE(footnotes.at(0).kind, MediaFormat::FootnoteAnnotation);
        QCOMPARE(footnotes.at(0).id, sourceFootnotes.at(0).id);
        QCOMPARE(footnotes.at(0).text, sourceFootnotes.at(0).text);
        QCOMPARE(endnotes.at(0).kind, MediaFormat::EndnoteAnnotation);
        QCOMPARE(endnotes.at(0).id, sourceEndnotes.at(0).id);
        QCOMPARE(endnotes.at(0).text, sourceEndnotes.at(0).text);
        QVERIFY(!opened.document()->toRawText().contains(QChar(0xe100)));
        QVERIFY(!opened.document()->toRawText().contains("IXELA1."));
        QVERIFY(opened.document()->toPlainText().contains("Hello brave"));
        QVERIFY(opened.document()->toPlainText().contains("world"));

        const QString pdf = dir.filePath("semantic.pdf");
        QVERIFY2(opened.exportPdf(pdf), qPrintable(opened.statusMessage()));
        QTRY_VERIFY_WITH_TIMEOUT(QFileInfo(pdf).size() > 100, 5000);
    }

    void mailMergeParsesCsvAndPreservesTemplateFormatting() {
        QTemporaryDir dir;
        const QString csv = dir.filePath("data.csv");
        QVERIFY(write(csv, "name,total,note\n"
                           "Ada,12,\"first line\nsecond line\"\n"
                           "\"Bob, Jr.\",15,plain\n"));
        QStringList headers;
        QVector<MailMerge::Row> rows;
        QString error;
        QVERIFY2(MailMerge::readCsv(csv, &headers, &rows, &error), qPrintable(error));
        QCOMPARE(headers, QStringList({"name", "total", "note"}));
        QCOMPARE(rows.size(), 2);
        QCOMPARE(rows.at(0).value("note"), QString("first line\nsecond line"));
        QCOMPARE(rows.at(1).value("name"), QString("Bob, Jr."));

        QTextDocument document;
        document.setHtml("<p>Hello <b>{{name}}</b>, you owe {{ total }}.<br>{{note}}</p>");
        QCOMPARE(MailMerge::fieldsInDocument(&document), QStringList({"name", "note", "total"}));
        QVERIFY2(MailMerge::mergeIntoDocument(&document, rows.at(0), &error), qPrintable(error));
        QVERIFY(!document.toRawText().contains("{{"));
        QVERIFY(document.toRawText().contains("Hello Ada, you owe 12."));
        QVERIFY(document.toRawText().contains(QString("first line") + QChar(0x2028) + "second line"));
        bool boldAda = false;
        for (QTextBlock block = document.begin(); block.isValid(); block = block.next())
            for (auto it = block.begin(); !it.atEnd(); ++it)
                if (it.fragment().text() == "Ada" && it.fragment().charFormat().fontWeight() >= QFont::Bold)
                    boldAda = true;
        QVERIFY(boldAda);
    }

    void mailMergeWritesOneDocumentPerCsvRow() {
        QTemporaryDir dir;
        const QString csv = dir.filePath("data.csv");
        QVERIFY(write(csv, "name,total\nAda,12\nBob,15\n"));
        QTextDocument document;
        document.setHtml("<h1>Invoice</h1><p>Dear {{name}}, your total is {{total}}.</p>");

        MailMerge::Result result;
        QString error;
        QVERIFY2(MailMerge::mergeDocuments(&document, csv, dir.filePath("out"), "docx", "name", &result, &error), qPrintable(error));
        QCOMPARE(result.rowCount, 2);
        QCOMPARE(result.outputs.size(), 2);
        QVERIFY(result.outputs.at(0).endsWith("Ada.docx"));
        QVERIFY(result.outputs.at(1).endsWith("Bob.docx"));

        DocumentIO::LoadedDocument loaded;
        QVERIFY2(DocumentIO::readDocx(result.outputs.at(0), &loaded, &error), qPrintable(error));
        QVERIFY(loaded.html.contains("Dear Ada, your total is 12."));
        QVERIFY(!loaded.html.contains("{{"));
    }

    void backendRunsMailMergeWithoutBlockingTheEditor() {
        QTemporaryDir dir;
        const QString csv = dir.filePath("data.csv");
        QVERIFY(write(csv, "name\nAda\nBob\n"));
        Backend backend;
        backend.document()->setHtml("<p>Dear {{name}}</p>");
        QVERIFY(backend.mailMerge(csv, dir.filePath("merged")));
        QTRY_VERIFY(QFileInfo::exists(dir.filePath("merged/merged-001.docx")));
        QTRY_VERIFY(QFileInfo::exists(dir.filePath("merged/merged-002.docx")));
        QTRY_COMPARE(backend.statusMessage(), QString("Mail merge completed"));
    }

    void legacyDocReadsRealPieceTableText() {
        const QString path = QFileInfo(QFINDTESTDATA("../tests/fixtures/simple.doc")).absoluteFilePath();
        QVERIFY(QFileInfo::exists(path));
        QString text;
        QString error;
        QVERIFY2(LegacyDoc::readText(path, &text, &error), qPrintable(error));
        QVERIFY(text.contains("Legacy title"));
        QVERIFY(text.contains("Hello legacy document."));
        QVERIFY(text.contains("café"));
        QVERIFY(text.contains("Ångström"));
        QVERIFY(text.contains("“quotes”"));
        QVERIFY(text.contains(QChar('\n')));
        QVERIFY(!text.contains(QChar(0xfffd)));
    }

    void legacyDocRejectsNonCompoundInput() {
        QTemporaryDir dir;
        const QString path = dir.filePath("not.doc");
        QVERIFY(write(path, "not a compound document"));
        QString text;
        QString error;
        QVERIFY(!LegacyDoc::readText(path, &text, &error));
        QVERIFY(!error.isEmpty());
    }

    void documentReadFallsBackToNativeDocTextWithoutLibreOffice() {
        const QString path = QFileInfo(QFINDTESTDATA("../tests/fixtures/simple.doc")).absoluteFilePath();
        QVERIFY(QFileInfo::exists(path));
        const QByteArray originalPath = qgetenv("PATH");
        qputenv("PATH", "");
        DocumentIO::LoadedDocument loaded;
        QString error;
        const bool ok = DocumentIO::readDocument(path, &loaded, &error);
        qputenv("PATH", originalPath);
        QVERIFY2(ok, qPrintable(error));
        QVERIFY(loaded.plain);
        QVERIFY(loaded.plainText.contains("Hello legacy document."));
        QVERIFY(loaded.plainText.contains("Ångström"));
    }

    void docxEmbedsVideoAsMoviePackageData() {
        QTemporaryDir dir;
        const QString videoPath = dir.filePath("clip.mp4");
        const QByteArray videoBytes("synthetic mp4 bytes for package structure");
        QVERIFY(write(videoPath, videoBytes));

        QTextDocument document;
        QTextCursor cursor(&document);
        cursor.insertText("Before ");
        QTextCharFormat videoFormat;
        videoFormat.setObjectType(MediaFormat::VideoObjectType);
        videoFormat.setProperty(MediaFormat::VideoPathProperty, videoPath);
        videoFormat.setProperty(MediaFormat::VideoTitleProperty, "clip.mp4");
        videoFormat.setProperty(MediaFormat::MediaWidthProperty, 480.0);
        videoFormat.setProperty(MediaFormat::MediaHeightProperty, 270.0);
        cursor.insertText(QString(QChar(MediaFormat::ObjectReplacement)), videoFormat);
        cursor.insertText(" after");

        const QString docx = dir.filePath("video.docx");
        QString error;
        QVERIFY2(DocumentIO::writeDocx(&document, docx, &error), qPrintable(error));
        ZipUtils::Archive archive;
        QVERIFY2(ZipUtils::readArchive(docx, &archive, &error), qPrintable(error));
        QCOMPARE(archive.entries.value("word/media/video1.mp4"), videoBytes);
        QVERIFY(archive.entries.value("word/media/video-poster1.png").startsWith("\x89PNG"));

        const QString documentXml = QString::fromUtf8(archive.entries.value("word/document.xml"));
        QVERIFY(documentXml.contains("xmlns:v=\"urn:schemas-microsoft-com:vml\""));
        QVERIFY(documentXml.contains("<w:movie r:id="));
        QVERIFY(documentXml.contains("<v:imagedata"));
        QDomDocument parsed;
        QVERIFY2(parsed.setContent(archive.entries.value("word/document.xml")), "document.xml is not well-formed");

        const QString relationships = QString::fromUtf8(archive.entries.value("word/_rels/document.xml.rels"));
        QVERIFY(relationships.contains("relationships/movie"));
        QVERIFY(relationships.contains("Target=\"media/video1.mp4\""));
        QVERIFY(relationships.contains("Target=\"media/video-poster1.png\""));
        const QString types = QString::fromUtf8(archive.entries.value("[Content_Types].xml"));
        QVERIFY(types.contains("Extension=\"mp4\" ContentType=\"video/mp4\""));

        qputenv("XDG_CACHE_HOME", dir.filePath("cache").toUtf8());
        DocumentIO::LoadedDocument loaded;
        QVERIFY2(DocumentIO::readDocx(docx, &loaded, &error), qPrintable(error));
        QCOMPARE(loaded.videos.size(), 1);
        QVERIFY(loaded.videos.at(0).path != videoPath);
        QVERIFY(loaded.videos.at(0).path.contains("ixel/embedded-media"));
        QFile extracted(loaded.videos.at(0).path);
        QVERIFY(extracted.open(QIODevice::ReadOnly));
        QCOMPARE(extracted.readAll(), videoBytes);

        QTextDocument roundTrip;
        roundTrip.setHtml(loaded.html);
        DocumentIO::materializeEmbeddedVideos(&roundTrip, loaded);
        QVERIFY(!roundTrip.toRawText().contains(loaded.videos.at(0).marker));
        bool foundVideoObject = false;
        for (QTextBlock block = roundTrip.begin(); block.isValid() && !foundVideoObject; block = block.next())
            for (auto it = block.begin(); !it.atEnd() && !foundVideoObject; ++it) {
                const QTextCharFormat format = it.fragment().charFormat();
                foundVideoObject = format.objectType() == MediaFormat::VideoObjectType
                    && format.property(MediaFormat::VideoPathProperty).toString() == loaded.videos.at(0).path;
            }
        QVERIFY(foundVideoObject);
    }

    void docxRoundTripsVideoAndAnnotationsTogether() {
        QTemporaryDir dir;
        const QString videoPath = dir.filePath("combined.mp4");
        const QByteArray videoBytes("combined synthetic video bytes");
        QVERIFY(write(videoPath, videoBytes));

        QTextDocument document;
        QTextCursor cursor(&document);
        cursor.insertText("Video ");
        QTextCharFormat videoFormat;
        videoFormat.setObjectType(MediaFormat::VideoObjectType);
        videoFormat.setProperty(MediaFormat::VideoPathProperty, videoPath);
        videoFormat.setProperty(MediaFormat::VideoTitleProperty, "combined.mp4");
        videoFormat.setProperty(MediaFormat::MediaWidthProperty, 320.0);
        videoFormat.setProperty(MediaFormat::MediaHeightProperty, 180.0);
        cursor.insertText(QString(QChar(MediaFormat::ObjectReplacement)), videoFormat);
        cursor.insertText(" anchor");
        MediaFormat::Annotation comment;
        comment.kind = MediaFormat::CommentAnnotation;
        comment.id = 1;
        comment.text = "Combined comment";
        comment.author = "Ada";
        comment.key = "anchor";
        cursor.insertText(QString(QChar(MediaFormat::ObjectReplacement)), MediaFormat::annotationFormat(comment));
        cursor.insertText(" end");
        MediaFormat::Annotation footnote;
        footnote.kind = MediaFormat::FootnoteAnnotation;
        footnote.id = 1;
        footnote.text = "Combined footnote";
        cursor.insertText(QString(QChar(MediaFormat::ObjectReplacement)), MediaFormat::annotationFormat(footnote));

        const QString docx = dir.filePath("combined.docx");
        QString error;
        QVERIFY2(DocumentIO::writeDocx(&document, docx, &error), qPrintable(error));
        ZipUtils::Archive archive;
        QVERIFY2(ZipUtils::readArchive(docx, &archive, &error), qPrintable(error));
        QVERIFY(archive.entries.contains("word/media/video1.mp4"));
        QVERIFY(archive.entries.contains("word/comments.xml"));
        QVERIFY(archive.entries.contains("word/footnotes.xml"));
        const QString documentXml = QString::fromUtf8(archive.entries.value("word/document.xml"));
        QVERIFY(documentXml.contains("<w:movie r:id="));
        QVERIFY(documentXml.contains("<w:commentReference w:id=\"1\"/>"));
        QVERIFY(documentXml.contains("<w:footnoteReference w:id=\"1\"/>"));

        qputenv("XDG_CACHE_HOME", dir.filePath("cache").toUtf8());
        DocumentIO::LoadedDocument loaded;
        QVERIFY2(DocumentIO::readDocx(docx, &loaded, &error), qPrintable(error));
        QCOMPARE(loaded.videos.size(), 1);
        QTextDocument roundTrip;
        roundTrip.setHtml(loaded.html);
        DocumentIO::materializeEmbeddedVideos(&roundTrip, loaded);
        QCOMPARE(MediaFormat::restoreAnnotationObjects(&roundTrip), 2);
        QCOMPARE(annotationsInDocument(&roundTrip).size(), 2);
        bool foundVideoObject = false;
        for (QTextBlock block = roundTrip.begin(); block.isValid() && !foundVideoObject; block = block.next())
            for (auto it = block.begin(); !it.atEnd() && !foundVideoObject; ++it)
                foundVideoObject = it.fragment().charFormat().objectType() == MediaFormat::VideoObjectType;
        QVERIFY(foundVideoObject);
        QVERIFY(!roundTrip.toRawText().contains(QChar(0xe100)));
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowLoadsAndAnswersTheKeyboard() {
        // A temp language and theme, so the test never depends on the desktop's.
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend;

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        auto *editor = item(window->contentItem(), "editor");
        QVERIFY(editor);
        QVERIFY(item(window->contentItem(), "boldButton"));
        QVERIFY(item(window->contentItem(), "page"));
        auto *commentDialog = window->findChild<QObject *>("commentDialog");
        QVERIFY(commentDialog);
        QCOMPARE(commentDialog->property("title").toString(), QString("Insert comment"));
        auto *footnoteDialog = window->findChild<QObject *>("footnoteDialog");
        QVERIFY(footnoteDialog);
        QCOMPARE(footnoteDialog->property("title").toString(), QString("Insert footnote"));
        auto *endnoteDialog = window->findChild<QObject *>("endnoteDialog");
        QVERIFY(endnoteDialog);
        QCOMPARE(endnoteDialog->property("title").toString(), QString("Insert endnote"));
        auto *title = item(window->contentItem(), "documentTitle");
        QVERIFY(title);
        QCOMPARE(title->property("text").toString(), QString("Untitled"));
        QVERIFY(!editor->property("placeholderText").toString().isEmpty());
        backend.document()->setPlainText("Visible text");
        QTRY_VERIFY(editor->property("placeholderText").toString().isEmpty());

        QTest::keyClick(window, Qt::Key_F1);
        auto *help = window->findChild<QObject *>("help");
        QVERIFY(help);
        QTRY_VERIFY(help->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        auto *citationDialog = window->findChild<QObject *>("citationDialog");
        auto *equationDialog = window->findChild<QObject *>("equationDialog");
        QVERIFY(citationDialog);
        QVERIFY(equationDialog);
        QVERIFY(QMetaObject::invokeMethod(citationDialog, "open"));
        QTRY_VERIFY(citationDialog->property("opened").toBool());
        QObject *citationAuthor = citationDialog->findChild<QObject *>("citationAuthor");
        QObject *citationTitle = citationDialog->findChild<QObject *>("citationTitle");
        QObject *citationYear = citationDialog->findChild<QObject *>("citationYear");
        QVERIFY(citationAuthor);
        QVERIFY(citationTitle);
        QVERIFY(citationYear);
        citationAuthor->setProperty("text", "Grace Hopper");
        citationTitle->setProperty("text", "Compiling work");
        citationYear->setProperty("text", "1952");
        QVERIFY(QMetaObject::invokeMethod(citationDialog, "accept"));
        QTRY_VERIFY(!citationDialog->property("opened").toBool());

        QVERIFY(QMetaObject::invokeMethod(equationDialog, "open"));
        QTRY_VERIFY(equationDialog->property("opened").toBool());
        QObject *equationText = equationDialog->findChild<QObject *>("equationText");
        QVERIFY(equationText);
        equationText->setProperty("text", "x = y + 1");
        QVERIFY(QMetaObject::invokeMethod(equationDialog, "accept"));
        QTRY_VERIFY(!equationDialog->property("opened").toBool());
        QCOMPARE(backend.document()->toRawText().count(QChar(MediaFormat::ObjectReplacement)), 2);
        QCOMPARE(annotationFormats(backend.document()).size(), 2);
        backend.document()->setPlainText("ab");
        backend.setTrackChanges(true);
        auto *trackingState = item(window->contentItem(), "trackingState");
        QVERIFY(trackingState);
        QVERIFY(trackingState->property("visible").toBool());
        QVERIFY(item(window->contentItem(), "reviewMenuButton"));
        editor->setFocus(true);
        QVERIFY(editor->setProperty("cursorPosition", 2));
        QTest::keyClick(window, Qt::Key_C);
        QTRY_COMPARE(backend.document()->toRawText(), QString("abc"));
        QCOMPARE(backend.revisionCount(), 1);
        QCOMPARE(formatAt(backend.document(), 2).property(RevisionFormat::TypeProperty).toInt(), RevisionFormat::Insertion);
        QTest::keyClick(window, Qt::Key_Backspace);
        QTRY_COMPARE(backend.revisionCount(), 0);
        QCOMPARE(backend.document()->toRawText(), QString("ab"));
        QTest::keyClick(window, Qt::Key_Backspace);
        QTRY_COMPARE(backend.revisionCount(), 1);
        QCOMPARE(backend.document()->toRawText(), QString("ab"));
        QCOMPARE(formatAt(backend.document(), 1).property(RevisionFormat::TypeProperty).toInt(), RevisionFormat::Deletion);
        QTest::keyClick(window, Qt::Key_Backspace);
        QTRY_COMPARE(backend.document()->toRawText(), QString("ab"));
        QCOMPARE(backend.revisionCount(), 1);
        QCOMPARE(formatAt(backend.document(), 0).property(RevisionFormat::TypeProperty).toInt(), RevisionFormat::Deletion);

        backend.setTrackChanges(false);
        backend.document()->setPlainText("ab");
        backend.setTrackChanges(true);
        QVERIFY(editor->setProperty("cursorPosition", 0));
        QTest::keyClick(window, Qt::Key_Delete);
        QTRY_COMPARE(backend.document()->toRawText(), QString("ab"));
        QCOMPARE(formatAt(backend.document(), 0).property(RevisionFormat::TypeProperty).toInt(), RevisionFormat::Deletion);
        QTest::keyClick(window, Qt::Key_Delete);
        QTRY_COMPARE(backend.revisionCount(), 1);
        QCOMPARE(backend.document()->toRawText(), QString("ab"));
        QCOMPARE(formatAt(backend.document(), 1).property(RevisionFormat::TypeProperty).toInt(), RevisionFormat::Deletion);

        backend.setTrackChanges(false);
        backend.document()->setPlainText("ab");
        backend.setTrackChanges(true);
        QVERIFY(editor->setProperty("cursorPosition", 0));
        QTest::keyClick(window, Qt::Key_Right, Qt::ShiftModifier);
        QTest::keyClick(window, Qt::Key_X);
        QTRY_COMPARE(backend.document()->toRawText(), QString("axb"));
        QCOMPARE(formatAt(backend.document(), 0).property(RevisionFormat::TypeProperty).toInt(), RevisionFormat::Deletion);
        QCOMPARE(formatAt(backend.document(), 1).property(RevisionFormat::TypeProperty).toInt(), RevisionFormat::Insertion);
        QCOMPARE(editor->property("cursorPosition").toInt(), 2);

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(IxelTests)
#include "ixel_tests.moc"
