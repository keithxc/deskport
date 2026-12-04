#pragma once
#include <optional>
#include <QStringList>

class QApplication;
class QQmlApplicationEngine;
class QWindow;
class HostManager;

namespace DeskPortApp {
std::optional<int> runEarlyCliIfRequested(int argc, char** argv, const QStringList& commandArguments);
int runIsolatedSessionTest(QApplication& app);
int runHostSelfTest(QApplication& app);
void relaunchAfterExit();
void installUnixTerminationHandler(QApplication& app, HostManager& hostManager);
#ifdef Q_OS_WIN
void installWindowsShutdownFilter(QApplication& app, HostManager& hostManager);
void attachWindowsTitleBar(QWindow* window, QQmlApplicationEngine& engine, int systemPropertiesType);
#endif
}
