#pragma once

#include <QMap>
#include <QString>
#include <QStringList>
#include <QVector>

class QTextDocument;

namespace MailMerge {

using Row = QMap<QString, QString>;

struct Result {
    int rowCount = 0;
    QStringList fields;
    QStringList outputs;
};

bool readCsv(const QString &path, QStringList *headers, QVector<Row> *rows, QString *error);
QStringList fieldsInDocument(QTextDocument *document);
bool mergeIntoDocument(QTextDocument *document, const Row &row, QString *error);
bool mergeDocuments(QTextDocument *templateDocument, const QString &csvPath, const QString &outputDirectory,
                    const QString &format, const QString &nameField, Result *result, QString *error);
QString sanitizedFileComponent(const QString &value);

} // namespace MailMerge
