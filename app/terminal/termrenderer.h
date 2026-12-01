#pragma once

#include "ttyplatform.h"

#include <QByteArray>
#include <QString>
#include <cstdint>
#include <vector>

namespace DeskPortTerm {

enum class RenderBackend {
    Auto,
    KittyShm,
    KittyDirect,
    Sixel,
    HalfBlock
};

bool parseRenderBackend(const QString& text, RenderBackend* out);
QString renderBackendName(RenderBackend backend);
RenderBackend selectRenderBackend(RenderBackend requested, const TerminalCapabilities& caps);

// Compute the ideal RGB24 target dimensions (width, height) for a given backend
// and drawable terminal area (excluding any status bar rows).
void targetFrameSize(RenderBackend backend, const TerminalGeometry& geom, int statusRows,
                     int* outWidth, int* outHeight, int* outVideoRows);

// Encode a single RGB24 frame into terminal escape sequences.
QByteArray encodeKittyDirectFrame(const uint8_t* rgb24, int width, int height,
                                  int cols, int rows);

// Encode a single RGB24 frame using POSIX shared memory (Unix only).
// On unsupported platforms or shm failure, returns empty QByteArray so the caller
// can transparently fall back to encodeKittyDirectFrame().
QByteArray encodeKittyShmFrame(const uint8_t* rgb24, int width, int height,
                               int cols, int rows, uint32_t seq, QString* shmNameOut = nullptr);

// Unlink a POSIX shm name created by encodeKittyShmFrame (no-op on Windows or if
// the terminal already unlinked it).
void cleanupKittyShmName(const QString& shmName);

QByteArray encodeSixelFrame(const uint8_t* rgb24, int width, int height);

QByteArray encodeHalfBlockFrame(const uint8_t* rgb24, int width, int height,
                                int cols, int rows);

QByteArray encodeStatusBar(int row1Based, int cols, const QString& text, bool alert = false);

class TerminalRenderer {
public:
    explicit TerminalRenderer(RenderBackend backend = RenderBackend::HalfBlock);
    ~TerminalRenderer();

    void setBackend(RenderBackend backend) { m_Backend = backend; }
    RenderBackend backend() const { return m_Backend; }

    // Render an RGB24 frame sized to targetFrameSize() into a single write buffer
    // (optionally appending a 1-row status bar at the bottom).
    QByteArray render(const uint8_t* rgb24, int width, int height,
                      const TerminalGeometry& geom, int statusRows,
                      const QString& statusText = QString(), bool statusAlert = false);

    // Clean up any unconsumed POSIX shm objects on shutdown.
    void cleanup();

private:
    RenderBackend m_Backend;
    uint32_t m_ShmSeq = 0;
    QString m_LastShmNames[2];
    int m_ShmSlot = 0;
};

} // namespace DeskPortTerm
