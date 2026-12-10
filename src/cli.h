#pragma once

#include <QStringList>

// Returns through `handled` whether the arguments were a display-free command.
int runIxelCli(const QStringList &arguments, bool *handled);
