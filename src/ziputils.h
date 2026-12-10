#pragma once

#include <QByteArray>
#include <QHash>
#include <QString>

// Small, dependency-free OOXML zip reader/writer. It implements the ordinary
// deflate zip subset DOCX uses; encrypted and zip64 archives are rejected.
namespace ZipUtils {

struct Archive {
    QHash<QString, QByteArray> entries;
};

bool readArchive(const QString &path, Archive *archive, QString *error);
QByteArray writeArchive(const QHash<QString, QByteArray> &entries);

} // namespace ZipUtils
