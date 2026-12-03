#pragma once
#include "canvasbridge.h"
#include <array>
#include <atomic>
#include <cstdint>
#include <QJsonObject>
#include <QMutex>
#include <QQueue>

// Shared internal state between canvasbridge.cpp and canvasbridge-input.cpp.
// Keep this header free of Limelight.h so standalone canvas tests compile
// without moonlight-common-c.
namespace CanvasBridgeDetail {
constexpr int MaxWidth = 16384, MaxHeight = 16384;
constexpr size_t MaxTouchSlots = 16, PenRingSize = 256;
constexpr int CanvasTextCode = 0x44505458;
constexpr int CanvasTouchCancelCode = 0x44505443;
constexpr int CanvasWheelCode = 0x44505748;
constexpr int CanvasPenCode = 0x4450504E;
constexpr int CanvasWakeCode = 0x4450574B;
constexpr size_t TextPayloadSize = sizeof(SDL_UserEvent::data1) + sizeof(SDL_UserEvent::data2);
static_assert(TextPayloadSize >= 5 && TextPayloadSize <= SDL_TEXTINPUTEVENT_TEXT_SIZE);
static_assert(sizeof(SDL_UserEvent::data1) >= sizeof(float) && sizeof(SDL_UserEvent::data2) >= sizeof(float));
static_assert(sizeof(SDL_UserEvent::data1) >= sizeof(uint32_t) && sizeof(SDL_UserEvent::data2) >= sizeof(uint32_t));

struct PenSlot {
    uint32_t seq = 0;
    CanvasBridge::PenEvent data{};
};

extern std::atomic<bool> configured;
extern std::atomic<bool> wanted;
extern std::atomic<Uint32> wakeEventType;
extern std::atomic<bool> wakePending;
extern QMutex stateMutex;
extern QJsonObject viewport;
extern QJsonObject details;
extern QQueue<QJsonObject> pendingInput;
extern std::array<CanvasBridge::TouchGeometry, MaxTouchSlots> touchMeta;
extern std::array<PenSlot, PenRingSize> penRing;
extern uint32_t nextPenSeq;
extern bool releasePending;
extern bool acceptsInput;
extern std::atomic<quint64> inputGeneration;
extern bool overflowPaused;

int bounded(const QJsonObject& object, const char* key, int maximum);
void clearTouchGeometryLocked();
void descriptionChanged();
void releaseInput();
bool disableInput();
void wakeSdl();
void dispatchInputBatch(SDL_Window* window, const QQueue<QJsonObject>& input, quint64 generation);
}
