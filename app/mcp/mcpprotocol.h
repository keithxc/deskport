#pragma once

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <cstdint>
#include <optional>
#include <vector>

namespace DeskPortMcp {

struct KeySpec {
    short vkCode = 0;
    char modifiers = 0;
};

struct SavedHostSummary {
    QString name;
    QString hostId;
    QStringList addresses;
    quint16 bindingPort = 48991;
    quint16 hostPort = 0;
};

struct SessionStatus {
    bool connected = false;
    QString hostName;
    QString hostId;
    QString address;
    int streamWidth = 0;
    int streamHeight = 0;
    int targetFps = 0;
    bool dataSaver = true;
    uint64_t decodedFrames = 0;
    int terminatedCode = 0;
    bool clipboardReady = false;
};

struct ConnectParams {
    QString target;
    int width = 1280;
    int height = 800;
    int fps = 8;
    bool dataSaver = true;
    bool allowTakeover = false;
    QString appName = QStringLiteral("Desktop");
};

struct ScreenshotParams {
    QString format = QStringLiteral("png");
    int maxWidth = 1280;
    int quality = 85;
    int waitMs = 0;
    int timeoutMs = 4000;
    bool wakeIfBlack = true;
    QString savePath;
};

struct ScreenshotResult {
    QByteArray imageBytes;
    QString mimeType;
    int streamWidth = 0;
    int streamHeight = 0;
    int imageWidth = 0;
    int imageHeight = 0;
    uint64_t decodedFrames = 0;
    bool wokeDisplay = false;
    bool isBlack = false;
    QString savedPath;
};

struct PointerTarget {
    int x = 0;
    int y = 0;
    int coordWidth = 0;
    int coordHeight = 0;
};

class McpBackend {
public:
    virtual ~McpBackend() = default;

    virtual bool listHosts(std::vector<SavedHostSummary>* out, QString* error) = 0;
    virtual SessionStatus status() const = 0;
    virtual bool connectSession(const ConnectParams& params, SessionStatus* out, QString* error) = 0;
    virtual bool disconnectSession(QString* error) = 0;
    virtual bool screenshot(const ScreenshotParams& params, ScreenshotResult* out, QString* error) = 0;
    virtual bool click(const PointerTarget& pos, const QString& button, int count,
                       char modifiers, QString* error) = 0;
    virtual bool move(const PointerTarget& pos, QString* error) = 0;
    virtual bool drag(const PointerTarget& from, const PointerTarget& to,
                      const QString& button, int steps, QString* error) = 0;
    virtual bool scroll(const std::optional<PointerTarget>& pos,
                        int deltaY, int deltaX, QString* error) = 0;
    virtual bool pressKey(const KeySpec& key, int repeat, QString* error) = 0;
    virtual bool typeText(const QString& text, bool submit, QString* error) = 0;
    virtual bool clipboardGet(QString* outText, QString* error) = 0;
    virtual bool clipboardSet(const QString& text, QString* error) = 0;
};

// Parse single keys ("Return", "Tab", "Escape", "F5", "a") and modifier
// chords ("Cmd+L", "Ctrl+Shift+V", "Alt+Tab") into Limelight VK + modifiers.
bool parseKeySpec(const QString& spec, KeySpec* out, QString* error = nullptr);

// Parse modifier list strings (e.g. ["cmd", "shift"]) into Limelight bitmask.
bool parseModifierList(const QJsonArray& list, char* outModifiers, QString* error = nullptr);

// Fast sampled luma check for detecting black/sleeping remote displays.
bool isMostlyBlackRgb24(const uint8_t* rgb24, int width, int height);

// Encode an RGB24 frame to PNG or JPEG with optional aspect-preserving downscale.
bool encodeRgb24Image(const uint8_t* rgb24, int width, int height,
                      int maxWidth, const QString& format, int quality,
                      QByteArray* outBytes, int* outWidth, int* outHeight,
                      QString* outMime, QString* error = nullptr);

// Map input coordinates from optional screenshot dimensions to stream pixels.
void mapCoordinates(int x, int y, int coordW, int coordH,
                    int streamW, int streamH, int* outX, int* outY);

class McpServer {
public:
    McpServer(McpBackend* backend, QString serverVersion);

    // Handle one JSON-RPC 2.0 request/notification. Returns std::nullopt for
    // notifications that require no response.
    std::optional<QJsonObject> handleMessage(const QJsonObject& request);

    static QJsonArray toolDefinitions();

private:
    QJsonObject handleInitialize(const QJsonValue& id, const QJsonObject& params);
    QJsonObject handleToolCall(const QJsonValue& id, const QJsonObject& params);

    McpBackend* m_Backend;
    QString m_ServerVersion;
    QString m_ProtocolVersion = QStringLiteral("2024-11-05");
};

} // namespace DeskPortMcp
