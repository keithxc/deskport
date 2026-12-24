#pragma once

#include <QStringList>

namespace DeskPortMcp {

bool isMcpCommand(const QStringList& arguments);
int runMcpCommand(const QStringList& arguments);
const char* mcpHelpText();

} // namespace DeskPortMcp
