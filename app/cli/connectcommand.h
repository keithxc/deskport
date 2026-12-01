#pragma once

#include <QStringList>

namespace DeskPortCli {

// Arguments include argv[0]. Runs on QCoreApplication without Qt GUI or SDL Video.
bool isConnectCommand(const QStringList& arguments);
int runConnectCommand(const QStringList& arguments);
const char* connectHelpText();

} // namespace DeskPortCli
