#pragma once

#include <QString>

namespace LegacyDoc {

bool readText(const QString &path, QString *text, QString *error);

}
