#pragma once

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <cstdint>
#include <optional>
#include <vector>

namespace DeskPortMcp {

enum class StreamMode {
    OnDemand,
    Continuous,
};

enum class DisplayPolicy {
    PrimaryMirror = 0,
    PrimaryOnly = 1,
    Extend = 2,
};

enum class TargetKind {
    Remote,
    Local,
};

struct KeySpec {
    short vkCode = 0;
    char modifiers = 0;
};

struct DisplayModeSpec {
    int width = 0;
    int height = 0;
};

struct SavedHostSummary {
    QString name;
    QString hostId;
    QString os;
    QStringList addresses;
    quint16 bindingPort = 48991;
    quint16 hostPort = 0;
};

struct BackendCapabilities {
    bool remoteControl = true;
    bool localControl = false;
    bool webPreview = true;
    bool touchAndPen = true;
    bool onDemandCapture = true;
};

struct PreviewStatus {
    bool active = false;
    QString url;
    quint16 port = 0;
    int viewers = 0;
};

struct PreviewActionEvent {
    QString kind;
    QString label;
    int x = -1;
    int y = -1;
    int x2 = -1;
    int y2 = -1;
    int streamWidth = 0;
    int streamHeight = 0;
    qint64 timestampMs = 0;
};

struct SessionStatus {
    bool connected = false;
    QString targetKind = QStringLiteral("remote");
    QString hostName;
    QString hostId;
    QString hostOs;
    QString address;
    int streamWidth = 0;
    int streamHeight = 0;
    int scale = 1;
    int targetFps = 8;
    bool dataSaver = true;
    QString displayPolicy = QStringLiteral("primary_only");
    QString streamMode = QStringLiteral("on_demand");
    bool videoPaused = false;
    bool videoPauseSupported = false;
    bool keepAwake = true;
    int keepAwakeIntervalSec = 45;
    bool penTouchSupported = false;
    uint64_t decodedFrames = 0;
    uint64_t keyFramesDecoded = 0;
    uint64_t droppedCorruptFrames = 0;
    int terminatedCode = 0;
    bool clipboardReady = false;
    std::vector<DisplayModeSpec> displayModes;
    PreviewStatus preview;
};

struct ConnectParams {
    QString target;
    int width = 1280;
    int height = 800;
    int scale = 1;
    DisplayPolicy displayPolicy = DisplayPolicy::PrimaryOnly;
    bool displayPolicyExplicit = false;
    StreamMode streamMode = StreamMode::OnDemand;
    int fps = 8;
    bool dataSaver = true;
    bool keepAwake = true;
    int keepAwakeIntervalSec = 45;
    bool allowTakeover = false;
    QString appName = QStringLiteral("Desktop");
};

struct ResizeParams {
    int width = 1280;
    int height = 800;
    int scale = 1;
};

struct StreamModeParams {
    std::optional<StreamMode> mode;
    std::optional<int> fps;
    std::optional<bool> keepAwake;
    std::optional<int> keepAwakeIntervalSec;
};

struct CropRegion {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    int coordWidth = 0;
    int coordHeight = 0;
};

struct ScreenshotParams {
    QString format = QStringLiteral("png");
    int maxWidth = 1280;
    int quality = 85;
    int waitMs = 0;
    int timeoutMs = 4000;
    bool fresh = true;
    bool wakeIfBlack = true;
    bool includeImage = true;
    std::optional<CropRegion> region;
    QString savePath;
};

struct ScreenshotResult {
    QByteArray imageBytes;
    QString mimeType;
    int streamWidth = 0;
    int streamHeight = 0;
    int imageWidth = 0;
    int imageHeight = 0;
    bool cropped = false;
    int cropX = 0;
    int cropY = 0;
    int cropWidth = 0;
    int cropHeight = 0;
    uint64_t decodedFrames = 0;
    bool isKeyFrame = false;
    QString streamMode = QStringLiteral("on_demand");
    bool videoPaused = false;
    bool wokeDisplay = false;
    int wakeAttempts = 0;
    bool isBlack = false;
    QString hint;
    QString savedPath;
};

struct PointerTarget {
    int x = 0;
    int y = 0;
    int coordWidth = 0;
    int coordHeight = 0;
};

struct TouchPoint {
    double x = 0.0;
    double y = 0.0;
    int coordWidth = 0;
    int coordHeight = 0;
    float pressure = 1.0f;
    float contactAreaMajor = 0.0f;
    float contactAreaMinor = 0.0f;
    uint16_t rotation = 0xFFFF;
};

struct TouchParams {
    QString action;
    uint32_t pointerId = 0;
    TouchPoint point;
    TouchPoint to;
    int count = 1;
    int fingers = 1;
    int steps = 12;
    int durationMs = 250;
    double startDistance = 0.15;
    double endDistance = 0.45;
};

struct PenPoint {
    double x = 0.0;
    double y = 0.0;
    float pressure = 0.5f;
    uint8_t tilt = 0xFF;
    uint16_t rotation = 0xFFFF;
};

struct PenParams {
    QString action;
    QString tool = QStringLiteral("pen");
    uint8_t buttons = 0;
    int coordWidth = 0;
    int coordHeight = 0;
    PenPoint point;
    std::vector<PenPoint> points;
    int steps = 12;
    int durationMs = 250;
};

struct WaitParams {
    int ms = 500;
    bool waitForChange = false;
    int timeoutMs = 5000;
    int pollMs = 300;
    double changeThreshold = 0.01;
};

struct WaitResult {
    int waitedMs = 0;
    bool changed = false;
    double diffRatio = 0.0;
};

class McpBackend {
public:
    virtual ~McpBackend() = default;

    virtual BackendCapabilities capabilities() const { return {}; }
    virtual bool listHosts(std::vector<SavedHostSummary>* out, QString* error) = 0;
    virtual SessionStatus status() const = 0;
    virtual bool connectSession(const ConnectParams& params, SessionStatus* out, QString* error) = 0;
    virtual bool disconnectSession(QString* error) = 0;
    virtual bool resizeDisplay(const ResizeParams& params, SessionStatus* out, QString* error) = 0;
    virtual bool setStreamMode(const StreamModeParams& params, SessionStatus* out, QString* error) = 0;
    virtual bool previewControl(const QString& action, quint16 port, PreviewStatus* out, QString* error) = 0;
    virtual bool screenshot(const ScreenshotParams& params, ScreenshotResult* out, QString* error) = 0;
    virtual bool waitScreen(const WaitParams& params, WaitResult* out, QString* error) = 0;
    virtual bool click(const PointerTarget& pos, const QString& button, int count,
                       char modifiers, QString* error) = 0;
    virtual bool move(const PointerTarget& pos, QString* error) = 0;
    virtual bool drag(const PointerTarget& from, const PointerTarget& to,
                      const QString& button, int steps, char modifiers, QString* error) = 0;
    virtual bool scroll(const std::optional<PointerTarget>& pos,
                        int deltaY, int deltaX, QString* error) = 0;
    virtual bool pressKey(const KeySpec& key, int repeat, const QString& action, QString* error) = 0;
    virtual bool typeText(const QString& text, bool submit, const QString& method, QString* error) = 0;
    virtual bool touch(const TouchParams& params, QString* error) = 0;
    virtual bool pen(const PenParams& params, QString* error) = 0;
    virtual bool clipboardGet(QString* outText, QString* error) = 0;
    virtual bool clipboardSet(const QString& text, QString* error) = 0;
};

// Detect explicit local/loopback target specs ("local", "self", "localhost", "127.0.0.1", "::1", etc.).
bool isLocalTargetSpec(const QString& target);

QString streamModeToString(StreamMode mode);
bool parseStreamMode(const QString& str, StreamMode* out, QString* error = nullptr);

QString displayPolicyToString(DisplayPolicy policy);
bool parseDisplayPolicy(const QString& str, DisplayPolicy* out, QString* error = nullptr);

// Parse single keys ("Return", "Tab", "Escape", "F5", "a", "RShift", "Numpad5", "VolumeUp")
// and modifier chords ("Cmd+L", "Ctrl+Shift+V", "Alt+Tab") into Limelight VK + modifiers.
bool parseKeySpec(const QString& spec, KeySpec* out, QString* error = nullptr);

// Parse modifier list strings (e.g. ["cmd", "shift"]) into Limelight bitmask.
bool parseModifierList(const QJsonArray& list, char* outModifiers, QString* error = nullptr);

// Parse pen button names (["primary", "secondary", "tertiary"]) into Limelight bitmask.
bool parsePenButtons(const QJsonArray& list, uint8_t* outMask, QString* error = nullptr);

// Fast sampled luma check for detecting black/sleeping remote displays.
bool isMostlyBlackRgb24(const uint8_t* rgb24, int width, int height);

// Fast sampled pixel change ratio (0.0..1.0) between two same-size RGB24 frames.
double computeRgb24DiffRatio(const uint8_t* a, const uint8_t* b, int width, int height);

// Encode an RGB24 frame to PNG or JPEG with optional region crop and aspect-preserving downscale.
bool encodeRgb24Image(const uint8_t* rgb24, int width, int height,
                      int maxWidth, const QString& format, int quality,
                      QByteArray* outBytes, int* outWidth, int* outHeight,
                      QString* outMime, QString* error = nullptr,
                      const std::optional<CropRegion>& crop = std::nullopt,
                      int* outCropX = nullptr, int* outCropY = nullptr,
                      int* outCropW = nullptr, int* outCropH = nullptr);

// Map input coordinates from optional screenshot dimensions to stream pixels.
void mapCoordinates(int x, int y, int coordW, int coordH,
                    int streamW, int streamH, int* outX, int* outY);

// Map input coordinates (pixel space or normalized [0,1] when coordW/coordH == 1) to [0.0f, 1.0f].
void mapNormalizedCoordinates(double x, double y, int coordW, int coordH,
                              int streamW, int streamH, float* outNormX, float* outNormY);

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
    QJsonObject executeTool(const QString& name, const QJsonObject& args, bool allowBatch, bool* outUnknownTool);

    McpBackend* m_Backend;
    QString m_ServerVersion;
    QString m_ProtocolVersion = QStringLiteral("2025-03-26");
};

} // namespace DeskPortMcp
