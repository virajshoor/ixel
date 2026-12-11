#include "mailmerge.h"

#include "documentio.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QTextCursor>
#include <QTextDocument>

namespace {

bool parseCsv(const QByteArray &bytes, QVector<QStringList> *rows, QString *error) {
    const QString text = QString::fromUtf8(bytes);
    QStringList row;
    QString cell;
    bool quoted = false;
    bool cellStarted = false;

    auto finishRow = [&] {
        row << cell;
        cell.clear();
        cellStarted = false;
        rows->append(row);
        row.clear();
    };

    for (int i = 0; i < text.size(); ++i) {
        const QChar c = text[i];
        if (quoted) {
            if (c == '"') {
                if (i + 1 < text.size() && text[i + 1] == '"') {
                    cell += '"';
                    ++i;
                } else {
                    quoted = false;
                }
            } else {
                cell += c;
            }
            continue;
        }
        if (c == '"' && !cellStarted) {
            quoted = true;
            cellStarted = true;
        } else if (c == ',') {
            row << cell;
            cell.clear();
            cellStarted = false;
        } else if (c == '\n') {
            finishRow();
        } else if (c == '\r') {
            if (i + 1 < text.size() && text[i + 1] == '\n')
                continue;
            finishRow();
        } else {
            cell += c;
            if (!c.isSpace())
                cellStarted = true;
        }
    }
    if (quoted) {
        if (error) *error = QStringLiteral("The CSV file ends inside a quoted field.");
        return false;
    }
    if (!cell.isEmpty() || !row.isEmpty())
        finishRow();
    while (!rows->isEmpty() && rows->last().size() == 1 && rows->last().constFirst().trimmed().isEmpty())
        rows->removeLast();
    return true;
}

QString mergePattern() {
    return QStringLiteral("\\{\\{\\s*([A-Za-z0-9_.-]+)\\s*\\}\\}");
}

QString uniqueOutputPath(const QString &directory, QString base, const QString &suffix, QSet<QString> *used) {
    base = MailMerge::sanitizedFileComponent(base);
    if (base.isEmpty())
        base = QStringLiteral("merged");
    QString candidate = base;
    for (int copy = 2;; ++copy) {
        const QString filename = candidate + "." + suffix;
        const QString path = QDir(directory).filePath(filename);
        if (!used->contains(filename.toLower()) && !QFileInfo::exists(path)) {
            used->insert(filename.toLower());
            return path;
        }
        candidate = base + "-" + QString::number(copy);
    }
}

} // namespace

QString MailMerge::sanitizedFileComponent(const QString &value) {
    QString clean = value.trimmed();
    clean.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|\\x00-\\x1f]")), QStringLiteral("-"));
    clean.replace(QRegularExpression(QStringLiteral("\\s+")), QStringLiteral(" "));
    clean = clean.left(80).trimmed();
    while (clean.endsWith('.') || clean.endsWith(' '))
        clean.chop(1);
    return clean;
}

bool MailMerge::readCsv(const QString &path, QStringList *headers, QVector<Row> *rows, QString *error) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) *error = file.errorString();
        return false;
    }
    QVector<QStringList> parsed;
    if (!parseCsv(file.readAll(), &parsed, error))
        return false;
    if (parsed.isEmpty()) {
        if (error) *error = QStringLiteral("The CSV file has no header row.");
        return false;
    }

    QStringList names;
    for (const QString &header : parsed.constFirst()) {
        const QString name = header.trimmed();
        if (!name.isEmpty() && !names.contains(name))
            names << name;
    }
    if (names.isEmpty()) {
        if (error) *error = QStringLiteral("The CSV header row has no field names.");
        return false;
    }

    QVector<Row> output;
    for (int rowIndex = 1; rowIndex < parsed.size(); ++rowIndex) {
        const QStringList &cells = parsed.at(rowIndex);
        if (cells.size() == 1 && cells.constFirst().trimmed().isEmpty())
            continue;
        Row row;
        const QStringList &headerRow = parsed.constFirst();
        for (int column = 0; column < headerRow.size(); ++column) {
            const QString name = headerRow.at(column).trimmed();
            if (name.isEmpty() || row.contains(name))
                continue;
            row.insert(name, column < cells.size() ? cells.at(column) : QString());
        }
        output.append(row);
    }
    if (output.isEmpty()) {
        if (error) *error = QStringLiteral("The CSV file has no data rows.");
        return false;
    }
    if (headers)
        *headers = names;
    if (rows)
        *rows = output;
    return true;
}

QStringList MailMerge::fieldsInDocument(QTextDocument *document) {
    static const QRegularExpression pattern(mergePattern());
    QSet<QString> fields;
    for (auto it = pattern.globalMatch(document->toRawText()); it.hasNext();)
        fields.insert(it.next().captured(1));
    QStringList sorted = fields.values();
    sorted.sort(Qt::CaseInsensitive);
    return sorted;
}

bool MailMerge::mergeIntoDocument(QTextDocument *document, const Row &row, QString *error) {
    if (!document) {
        if (error) *error = QStringLiteral("No document was provided for merging.");
        return false;
    }
    static const QRegularExpression pattern(mergePattern());
    struct Replacement {
        int start = 0;
        int end = 0;
        QString value;
    };
    QVector<Replacement> replacements;
    const QString raw = document->toRawText();
    for (auto it = pattern.globalMatch(raw); it.hasNext();) {
        const auto match = it.next();
        QString value = row.value(match.captured(1));
        value.replace("\r\n", QString(QChar(0x2028)));
        value.replace('\r', QChar(0x2028));
        value.replace('\n', QChar(0x2028));
        replacements.append({int(match.capturedStart()), int(match.capturedEnd()), value});
    }
    // Work backwards so one substitution never moves the position of another.
    for (int i = replacements.size() - 1; i >= 0; --i) {
        const Replacement &replacement = replacements.at(i);
        QTextCursor cursor(document);
        cursor.setPosition(replacement.start);
        cursor.setPosition(replacement.end, QTextCursor::KeepAnchor);
        const QTextCharFormat format = cursor.charFormat();
        cursor.insertText(replacement.value, format);
    }
    return true;
}

bool MailMerge::mergeDocuments(QTextDocument *templateDocument, const QString &csvPath, const QString &outputDirectory,
                               const QString &format, const QString &nameField, Result *result, QString *error) {
    if (!templateDocument) {
        if (error) *error = QStringLiteral("No template document was provided.");
        return false;
    }
    const QString suffix = format.toLower();
    if (!(QStringList{"docx", "html", "txt", "md"}.contains(suffix))) {
        if (error) *error = QStringLiteral("Mail merge output can be DOCX, HTML, TXT, or Markdown.");
        return false;
    }
    QStringList headers;
    QVector<Row> rows;
    if (!readCsv(csvPath, &headers, &rows, error))
        return false;
    if (!QDir().mkpath(outputDirectory)) {
        if (error) *error = QStringLiteral("The output folder could not be created.");
        return false;
    }

    Result accumulated;
    accumulated.rowCount = rows.size();
    accumulated.fields = fieldsInDocument(templateDocument);
    QSet<QString> usedNames;
    for (int index = 0; index < rows.size(); ++index) {
        QTextDocument *copy = templateDocument->clone();
        QString mergeError;
        const bool merged = mergeIntoDocument(copy, rows.at(index), &mergeError);
        if (!merged) {
            delete copy;
            if (error) *error = mergeError;
            return false;
        }
        QString base = QStringLiteral("merged-%1").arg(index + 1, 3, 10, QLatin1Char('0'));
        if (!nameField.isEmpty() && rows.at(index).value(nameField).trimmed().size())
            base = rows.at(index).value(nameField);
        const QString output = uniqueOutputPath(outputDirectory, base, suffix, &usedNames);
        const bool written = DocumentIO::writeDocument(copy, output, &mergeError);
        delete copy;
        if (!written) {
            if (error) *error = mergeError;
            return false;
        }
        accumulated.outputs << QFileInfo(output).absoluteFilePath();
    }
    if (result)
        *result = accumulated;
    return true;
}
