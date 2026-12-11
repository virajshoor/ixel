#pragma once

#include "revisionformat.h"

#include <QTextDocument>

namespace RevisionFormat {

struct Info {
    int type = 0;
    int id = 0;
    QString author;
    QString date;
};

QString revisionStartMarker(const Info &info);
QString revisionEndMarker();
bool revisionFromMarker(const QString &marker, Info *info);
int restoreRevisionRanges(QTextDocument *document);

} // namespace RevisionFormat
