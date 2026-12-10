#pragma once

#include <QStringList>

// Returns through `handled` whether the arguments were a display-free command.
int runInkPixelsCli(const QStringList &arguments, bool *handled);
