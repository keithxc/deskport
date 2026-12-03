#pragma once

#include <QJsonArray>
#include <QString>
#include <memory>

class KwinDisplaySession {
public:
    KwinDisplaySession();
    ~KwinDisplaySession();

    static bool valid(int width, int height, int scale);
    bool connectSession();
    bool start(int width, int height);
    bool prepareRemoval(const QString& outputName, const QJsonArray& state);
    bool waitForRemoval(const QString& outputName);
    bool restore(const QJsonArray& state);
    void baselineForDiagnostics(const QJsonArray& state);
    void recordLayoutEvent(const QString& reason) const;
    bool configureWorkspace(int width, int height, int scale, int policy);
    bool restoreIdle();

    QString name() const;
    QString localLayoutWarning() const;
    QString outputName() const;
    QString lastError() const;
    int fd() const;
    bool dispatch();
    bool healthy() const;

private:
    class Impl;
    std::unique_ptr<Impl> m_Impl;
};
