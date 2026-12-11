#pragma once

#include <QHash>
#include <QImage>
#include <QString>
#include <QTextDocument>

class QObject;

namespace DocumentIO {

struct LoadedDocument {
    QString html;
    QString plainText;
    bool plain = false;
    bool markdown = false;
    QHash<QString, QImage> images;
};

bool readDocument(const QString &path, LoadedDocument *loaded, QString *error);
bool writeDocument(QTextDocument *document, const QString &path, QString *error);
bool exportPdf(QTextDocument *document, const QString &path, int videoObjectType, QObject *videoHandler, QString *error);
bool exportPdf(QTextDocument *document, const QString &path, int videoObjectType, QObject *videoHandler,
               int annotationObjectType, QObject *annotationHandler, QString *error);

bool readDocx(const QString &path, LoadedDocument *loaded, QString *error);
bool writeDocx(QTextDocument *document, const QString &path, QString *error);

} // namespace DocumentIO
