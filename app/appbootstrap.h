#pragma once
#include <functional>

class QApplication;
class QQmlApplicationEngine;
class QTemporaryFile;
class HostManager;
class MultiSessions;
class GlobalShortcut;
class SingleInstance;

namespace DeskPortApp {
bool configureRuntimeEnvironment(QTemporaryFile& eglfsConfigFile, bool& renderLoopOverridden);
void configurePlatformAndQmlTypes(QApplication& app, int& systemPropertiesType);
std::function<void()> wireShellWindowNavigation(
    QApplication& app,
    QQmlApplicationEngine& engine,
    HostManager& hostManager,
    MultiSessions& managedSessions,
    GlobalShortcut& globalShortcut,
    SingleInstance& instance,
    bool& pendingActivation);
}
