#pragma once

#include <QHash>
#include <QImage>
#include <QString>
#include <QTextCharFormat>
#include <QTextDocument>
#include <QVector>

class QObject;

namespace DocumentIO {

struct SemanticAnnotation {
    int kind = 0;
    QString text;
    QString key;
    QString author;
    QString date;
    QString title;
    int id = 0;
};

struct LoadedDocument {
    QString html;
    QString plainText;
    bool plain = false;
    bool markdown = false;
    QHash<QString, QImage> images;
    QVector<SemanticAnnotation> annotations;
};

QTextCharFormat annotationFormat(const SemanticAnnotation &annotation);
void materializeAnnotations(QTextDocument *document, const QVector<SemanticAnnotation> &annotations);

bool readDocument(const QString &path, LoadedDocument *loaded, QString *error);
bool writeDocument(QTextDocument *document, const QString &path, QString *error);
bool exportPdf(QTextDocument *document, const QString &path, int videoObjectType, QObject *videoHandler, QString *error);
bool exportPdf(QTextDocument *document, const QString &path, int videoObjectType, QObject *videoHandler,
               int annotationObjectType, QObject *annotationHandler, QString *error);

bool readDocx(const QString &path, LoadedDocument *loaded, QString *error);
bool writeDocx(QTextDocument *document, const QString &path, QString *error);

} // namespace DocumentIO
