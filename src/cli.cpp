#include "cli.h"

#include "annotationdata.h"
#include "annotationobject.h"
#include "documentio.h"
#include "mailmerge.h"
#include "mediaformat.h"
#include "revisiondata.h"
#include "videoobject.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTextDocument>
#include <iostream>

namespace {

QString usage() {
    return QStringLiteral(
        "Ixel\n"
        "\n"
        "GUI:\n"
        "  ixel [document]\n"
        "\n"
        "Display-free commands:\n"
        "  ixel check <document> [--json]\n"
        "  ixel convert <input> <output> [--json]\n"
        "  ixel export <input> <output.pdf> [--json]\n"
        "  ixel merge <template> <data.csv> <output-folder> [--format docx|html|txt|md] [--name-field field] [--json]\n"
        "  ixel --version\n");
}

bool loadIntoDocument(const QString &path, QTextDocument *document, QString *error, int *imageCount = nullptr) {
    DocumentIO::LoadedDocument loaded;
    if (!DocumentIO::readDocument(path, &loaded, error))
        return false;
    for (auto it = loaded.images.constBegin(); it != loaded.images.constEnd(); ++it)
        document->addResource(QTextDocument::ImageResource, QUrl(it.key()), it.value());
    if (imageCount)
        *imageCount = loaded.images.size();
    document->setBaseUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath() + "/"));
    if (loaded.plain)
        document->setPlainText(loaded.plainText);
    else if (loaded.markdown)
        document->setMarkdown(loaded.plainText);
    else {
        document->setHtml(loaded.html);
        DocumentIO::materializeEmbeddedVideos(document, loaded);
        MediaFormat::restoreAnnotationObjects(document);
        RevisionFormat::restoreRevisionRanges(document);
    }
    return true;
}

QJsonObject baseResult(const QString &command, bool ok) {
    return {{"ok", ok}, {"command", command}, {"application", "Ixel"}};
}

int finish(const QJsonObject &result, bool json, const QString &error = {}) {
    if (json) {
        std::cout << QJsonDocument(result).toJson(QJsonDocument::Compact).toStdString() << '\n';
    } else if (!error.isEmpty()) {
        std::cerr << error.toStdString() << '\n';
    } else {
        std::cout << result.value("message").toString().toStdString() << '\n';
    }
    return result.value("ok").toBool() ? 0 : 1;
}

int wordCount(const QTextDocument &document) {
    static const QRegularExpression wordPattern(QStringLiteral("[\\p{L}\\p{N}’'_-]+"));
    int count = 0;
    for (auto it = wordPattern.globalMatch(document.toRawText()); it.hasNext(); ++count)
        it.next();
    return count;
}

} // namespace

int runIxelCli(const QStringList &arguments, bool *handled) {
    *handled = false;
    const QStringList args = arguments.mid(1);
    if (args.contains("--help") || args.contains("-h")) {
        *handled = true;
        std::cout << usage().toStdString();
        return 0;
    }
    if (args.contains("--version") || args.contains("-v")) {
        *handled = true;
        std::cout << "ixel 0.2.1\n";
        return 0;
    }
    if (args.isEmpty())
        return 0;

    const QString command = args.constFirst();
    if (command != "check" && command != "convert" && command != "export" && command != "merge")
        return 0;
    *handled = true;
    const bool json = args.contains("--json");
    QString mergeFormat = QStringLiteral("docx");
    QString mergeNameField;
    QStringList positional;
    for (int i = 1; i < args.size(); ++i) {
        const QString arg = args.at(i);
        if (command == "merge" && arg == "--format" && i + 1 < args.size()) {
            mergeFormat = args.at(++i);
        } else if (command == "merge" && arg.startsWith("--format=")) {
            mergeFormat = arg.section('=', 1);
        } else if (command == "merge" && arg == "--name-field" && i + 1 < args.size()) {
            mergeNameField = args.at(++i);
        } else if (command == "merge" && arg.startsWith("--name-field=")) {
            mergeNameField = arg.section('=', 1);
        } else if (!arg.startsWith('-')) {
            positional << arg;
        }
    }

    const int expected = command == "check" ? 1 : command == "merge" ? 3 : 2;
    if (positional.size() != expected) {
        QJsonObject result = baseResult(command, false);
        result.insert("error", "wrong number of file arguments");
        std::cerr << usage().toStdString();
        return finish(result, json, "wrong number of file arguments");
    }

    QTextDocument document;
    QString error;
    int images = 0;
    if (!loadIntoDocument(positional.constFirst(), &document, &error, &images)) {
        QJsonObject result = baseResult(command, false);
        result.insert("input", positional.constFirst());
        result.insert("error", error);
        return finish(result, json, error);
    }

    if (command == "check") {
        QJsonObject result = baseResult(command, true);
        result.insert("input", QFileInfo(positional.constFirst()).absoluteFilePath());
        result.insert("words", wordCount(document));
        result.insert("characters", qMax(0, document.characterCount() - 1));
        result.insert("images", images);
        result.insert("message", QStringLiteral("%1 words, %2 images").arg(wordCount(document)).arg(images));
        return finish(result, json);
    }

    if (command == "merge") {
        MailMerge::Result merge;
        const bool ok = MailMerge::mergeDocuments(&document, positional.at(1), positional.at(2), mergeFormat, mergeNameField, &merge, &error);
        QJsonObject result = baseResult(command, ok);
        result.insert("input", QFileInfo(positional.constFirst()).absoluteFilePath());
        result.insert("data", QFileInfo(positional.at(1)).absoluteFilePath());
        result.insert("output", QFileInfo(positional.at(2)).absoluteFilePath());
        result.insert("rows", merge.rowCount);
        result.insert("fields", QJsonArray::fromStringList(merge.fields));
        result.insert("files", QJsonArray::fromStringList(merge.outputs));
        if (!ok)
            result.insert("error", error);
        else
            result.insert("message", QStringLiteral("%1 documents merged").arg(merge.rowCount));
        return finish(result, json, error);
    }

    const QString output = positional.at(1);
    bool ok = false;
    if (command == "convert") {
        ok = DocumentIO::writeDocument(&document, output, &error);
    } else {
        VideoObject videoObject;
        AnnotationObject annotationObject;
        ok = DocumentIO::exportPdf(&document, output, MediaFormat::VideoObjectType, &videoObject, MediaFormat::AnnotationObjectType, &annotationObject, &error);
    }

    QJsonObject result = baseResult(command, ok);
    result.insert("input", QFileInfo(positional.constFirst()).absoluteFilePath());
    result.insert("output", QFileInfo(output).absoluteFilePath());
    result.insert("bytes", QFileInfo(output).size());
    if (!ok)
        result.insert("error", error);
    else
        result.insert("message", command == "convert" ? QStringLiteral("Converted") : QStringLiteral("PDF exported"));
    return finish(result, json, error);
}
