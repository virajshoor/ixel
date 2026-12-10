#include "cli.h"

#include "documentio.h"
#include "mediaformat.h"
#include "videoobject.h"

#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTextDocument>
#include <iostream>

namespace {

QString usage() {
    return QStringLiteral(
        "Ink & Pixels\n"
        "\n"
        "GUI:\n"
        "  inknpixels [document]\n"
        "\n"
        "Display-free commands:\n"
        "  inknpixels check <document> [--json]\n"
        "  inknpixels convert <input> <output> [--json]\n"
        "  inknpixels export <input> <output.pdf> [--json]\n"
        "  inknpixels --version\n");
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
    else
        document->setHtml(loaded.html);
    return true;
}

QJsonObject baseResult(const QString &command, bool ok) {
    return {{"ok", ok}, {"command", command}, {"application", "Ink & Pixels"}};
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

int runInkPixelsCli(const QStringList &arguments, bool *handled) {
    *handled = false;
    const QStringList args = arguments.mid(1);
    if (args.contains("--help") || args.contains("-h")) {
        *handled = true;
        std::cout << usage().toStdString();
        return 0;
    }
    if (args.contains("--version") || args.contains("-v")) {
        *handled = true;
        std::cout << "inknpixels 0.1.0\n";
        return 0;
    }
    if (args.isEmpty())
        return 0;

    const QString command = args.constFirst();
    if (command != "check" && command != "convert" && command != "export")
        return 0;
    *handled = true;
    const bool json = args.contains("--json");
    QStringList positional;
    for (const QString &arg : args.mid(1))
        if (!arg.startsWith('-'))
            positional << arg;

    const int expected = command == "check" ? 1 : 2;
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

    const QString output = positional.at(1);
    bool ok = false;
    if (command == "convert") {
        ok = DocumentIO::writeDocument(&document, output, &error);
    } else {
        VideoObject videoObject;
        ok = DocumentIO::exportPdf(&document, output, MediaFormat::VideoObjectType, &videoObject, &error);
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
