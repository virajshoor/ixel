#pragma once

#include <QHash>
#include <QImage>
#include <QString>
#include <QTextDocument>

class QObject;

namespace DocumentIO {

struct EmbeddedVideo {
    QChar marker;
    QString path;
    QString title;
    double width = 480.0;
    double height = 270.0;
};

struct LoadedDocument {
    QString html;
    QString plainText;
    bool plain = false;
    bool markdown = false;
    QHash<QString, QImage> images;
    QVector<EmbeddedVideo> videos;
};

bool readDocument(const QString &path, LoadedDocument *loaded, QString *error);
bool writeDocument(QTextDocument *document, const QString &path, QString *error);
bool exportPdf(QTextDocument *document, const QString &path, int videoObjectType, QObject *videoHandler, QString *error);
bool exportPdf(QTextDocument *document, const QString &path, int videoObjectType, QObject *videoHandler,
               int annotationObjectType, QObject *annotationHandler, QString *error);

bool readDocx(const QString &path, LoadedDocument *loaded, QString *error);
void materializeEmbeddedVideos(QTextDocument *document, const LoadedDocument &loaded);
bool writeDocx(QTextDocument *document, const QString &path, QString *error);

} // namespace DocumentIO
