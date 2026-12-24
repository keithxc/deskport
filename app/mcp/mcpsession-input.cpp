#include "mcpsession.h"

#include "backend/clipboardprotocol.h"
#include "terminal/termkeymap.h"

#include <Limelight.h>

#include <QElapsedTimer>
#include <QJsonObject>
#include <QSslCertificate>
#include <QThread>
#include <QtGlobal>
#include <algorithm>
#include <cmath>

namespace DeskPortMcp {

int LiveMcpBackend::parseMouseButton(const QString& button) {
    if (button == QStringLiteral("right")) return BUTTON_RIGHT;
    if (button == QStringLiteral("middle")) return BUTTON_MIDDLE;
    if (button == QStringLiteral("left") || button.isEmpty()) return BUTTON_LEFT;
    return 0;
}

void LiveMcpBackend::mapToStream(const PointerTarget& pos, int* outX, int* outY, int* outW, int* outH) const {
    const int sw = (m_Media && m_Media->streamWidth.load() > 0) ? m_Media->streamWidth.load() : std::max(1, m_LastW);
    const int sh = (m_Media && m_Media->streamHeight.load() > 0) ? m_Media->streamHeight.load() : std::max(1, m_LastH);
    mapCoordinates(pos.x, pos.y, pos.coordWidth, pos.coordHeight, sw, sh, outX, outY);
    if (outW) *outW = sw;
    if (outH) *outH = sh;
}

void LiveMcpBackend::sendModifiers(char mods, bool down) {
    const char action = down ? KEY_ACTION_DOWN : KEY_ACTION_UP;
    const char flags = 0;
    if (down) {
        if (mods & MODIFIER_META)  LiSendKeyboardEvent2(short(0x8000 | DeskPortTerm::kVkLWin), action, mods, flags);
        if (mods & MODIFIER_CTRL)  LiSendKeyboardEvent2(short(0x8000 | DeskPortTerm::kVkLControl), action, mods, flags);
        if (mods & MODIFIER_ALT)   LiSendKeyboardEvent2(short(0x8000 | DeskPortTerm::kVkLMenu), action, mods, flags);
        if (mods & MODIFIER_SHIFT) LiSendKeyboardEvent2(short(0x8000 | DeskPortTerm::kVkLShift), action, mods, flags);
    } else {
        if (mods & MODIFIER_SHIFT) LiSendKeyboardEvent2(short(0x8000 | DeskPortTerm::kVkLShift), action, 0, flags);
        if (mods & MODIFIER_ALT)   LiSendKeyboardEvent2(short(0x8000 | DeskPortTerm::kVkLMenu), action, 0, flags);
        if (mods & MODIFIER_CTRL)  LiSendKeyboardEvent2(short(0x8000 | DeskPortTerm::kVkLControl), action, 0, flags);
        if (mods & MODIFIER_META)  LiSendKeyboardEvent2(short(0x8000 | DeskPortTerm::kVkLWin), action, 0, flags);
    }
}

void LiveMcpBackend::sendKeyTap(short vkCode, char modifiers) {
    if (modifiers != 0) {
        sendModifiers(modifiers, true);
        QThread::msleep(12);
    }
    LiSendKeyboardEvent2(short(0x8000 | vkCode), KEY_ACTION_DOWN, modifiers, 0);
    QThread::msleep(18);
    LiSendKeyboardEvent2(short(0x8000 | vkCode), KEY_ACTION_UP, modifiers, 0);
    if (modifiers != 0) {
        QThread::msleep(12);
        sendModifiers(modifiers, false);
    }
}

bool LiveMcpBackend::click(const PointerTarget& pos, const QString& button, int count,
                           char modifiers, QString* error) {
    if (!ensureConnected(error)) return false;
    const int btn = parseMouseButton(button);
    if (btn == 0) {
        if (error) *error = QStringLiteral("Unsupported mouse button '%1' (use left, right, or middle).").arg(button);
        return false;
    }
    int x = 0, y = 0, sw = 1, sh = 1;
    mapToStream(pos, &x, &y, &sw, &sh);
    LiSendMousePositionEvent(short(x), short(y), short(sw), short(sh));
    QThread::msleep(15);
    if (modifiers != 0) {
        sendModifiers(modifiers, true);
        QThread::msleep(12);
    }
    for (int i = 0; i < count; ++i) {
        LiSendMouseButtonEvent(BUTTON_ACTION_PRESS, btn);
        QThread::msleep(20);
        LiSendMouseButtonEvent(BUTTON_ACTION_RELEASE, btn);
        if (i + 1 < count) QThread::msleep(55);
    }
    if (modifiers != 0) {
        QThread::msleep(12);
        sendModifiers(modifiers, false);
    }
    return true;
}

bool LiveMcpBackend::move(const PointerTarget& pos, QString* error) {
    if (!ensureConnected(error)) return false;
    int x = 0, y = 0, sw = 1, sh = 1;
    mapToStream(pos, &x, &y, &sw, &sh);
    LiSendMousePositionEvent(short(x), short(y), short(sw), short(sh));
    return true;
}

bool LiveMcpBackend::drag(const PointerTarget& from, const PointerTarget& to,
                          const QString& button, int steps, QString* error) {
    if (!ensureConnected(error)) return false;
    const int btn = parseMouseButton(button);
    if (btn == 0) {
        if (error) *error = QStringLiteral("Unsupported mouse button '%1'.").arg(button);
        return false;
    }
    int x1 = 0, y1 = 0, x2 = 0, y2 = 0, sw = 1, sh = 1;
    mapToStream(from, &x1, &y1, &sw, &sh);
    mapToStream(to, &x2, &y2, &sw, &sh);
    LiSendMousePositionEvent(short(x1), short(y1), short(sw), short(sh));
    QThread::msleep(20);
    LiSendMouseButtonEvent(BUTTON_ACTION_PRESS, btn);
    QThread::msleep(25);
    for (int i = 1; i <= steps; ++i) {
        const double t = double(i) / double(steps);
        const int ix = int(std::lround(x1 + (x2 - x1) * t));
        const int iy = int(std::lround(y1 + (y2 - y1) * t));
        LiSendMousePositionEvent(short(ix), short(iy), short(sw), short(sh));
        QThread::msleep(12);
    }
    LiSendMouseButtonEvent(BUTTON_ACTION_RELEASE, btn);
    return true;
}

bool LiveMcpBackend::scroll(const std::optional<PointerTarget>& pos,
                            int deltaY, int deltaX, QString* error) {
    if (!ensureConnected(error)) return false;
    if (pos.has_value()) {
        int x = 0, y = 0, sw = 1, sh = 1;
        mapToStream(*pos, &x, &y, &sw, &sh);
        LiSendMousePositionEvent(short(x), short(y), short(sw), short(sh));
        QThread::msleep(15);
    }
    if (deltaY != 0) LiSendHighResScrollEvent(short(qBound(-32767, deltaY, 32767)));
    if (deltaX != 0) LiSendHighResHScrollEvent(short(qBound(-32767, deltaX, 32767)));
    return true;
}

bool LiveMcpBackend::pressKey(const KeySpec& key, int repeat, QString* error) {
    if (!ensureConnected(error)) return false;
    for (int i = 0; i < repeat; ++i) {
        sendKeyTap(key.vkCode, key.modifiers);
        if (i + 1 < repeat) QThread::msleep(25);
    }
    return true;
}

bool LiveMcpBackend::typeText(const QString& text, bool submit, QString* error) {
    if (!ensureConnected(error)) return false;
    QString chunk;
    auto flushChunk = [&]() {
        if (chunk.isEmpty()) return;
        const QByteArray utf8 = chunk.toUtf8();
        LiSendUtf8TextEvent(utf8.constData(), static_cast<unsigned int>(utf8.size()));
        chunk.clear();
        QThread::msleep(15);
    };
    for (int i = 0; i < text.size(); ++i) {
        const QChar ch = text.at(i);
        if (ch == QLatin1Char('\r')) {
            if (i + 1 < text.size() && text.at(i + 1) == QLatin1Char('\n')) ++i;
            flushChunk();
            sendKeyTap(DeskPortTerm::kVkReturn, 0);
        } else if (ch == QLatin1Char('\n')) {
            flushChunk();
            sendKeyTap(DeskPortTerm::kVkReturn, 0);
        } else if (ch == QLatin1Char('\t')) {
            flushChunk();
            sendKeyTap(DeskPortTerm::kVkTab, 0);
        } else {
            chunk.append(ch);
            if (chunk.size() >= 128) flushChunk();
        }
    }
    flushChunk();
    if (submit) sendKeyTap(DeskPortTerm::kVkReturn, 0);
    return true;
}

bool LiveMcpBackend::ensureClipboard(QString* error) {
    if (!ensureConnected(error)) return false;
    if (m_Host.bindingCertPem.isEmpty()) {
        if (error) *error = QStringLiteral("Clipboard channel requires a DeskPort binding certificate.");
        return false;
    }
    if (!m_Clipboard || !m_Clipboard->error().isEmpty()) {
        m_Clipboard.reset(new ClipboardChannel(
            m_Host.address, m_Host.bindingPort, QSslCertificate(m_Host.bindingCertPem),
            m_ClientCert, m_ClientKey, false /* nativeSharing */));
        m_ClipSeq = 0;
        m_ClipRev = 0;
    }
    QElapsedTimer deadline;
    deadline.start();
    while (!m_Clipboard->ready() && m_Clipboard->error().isEmpty() && deadline.elapsed() < 3500) {
        QThread::msleep(25);
    }
    if (!m_Clipboard->ready()) {
        if (error) {
            const QString ce = m_Clipboard->error();
            *error = ce.isEmpty() ? QStringLiteral("Timed out connecting to remote DeskPort clipboard channel.") : ce;
        }
        return false;
    }
    return true;
}

bool LiveMcpBackend::clipboardGet(QString* outText, QString* error) {
    if (!ensureClipboard(error)) return false;
    const QJsonObject req{
        {QStringLiteral("type"), QStringLiteral("clipboard-poll")},
        {QStringLiteral("seq"), ++m_ClipSeq},
        {QStringLiteral("rev"), 0},
    };
    if (!m_Clipboard->submit(req)) {
        if (error) *error = QStringLiteral("Could not submit remote clipboard read request.");
        return false;
    }
    QJsonObject reply;
    QElapsedTimer deadline;
    deadline.start();
    while (!m_Clipboard->take(reply) && m_Clipboard->error().isEmpty() && deadline.elapsed() < 4000) {
        QThread::msleep(20);
    }
    if (reply.isEmpty()) {
        if (error) *error = QStringLiteral("Timed out waiting for remote clipboard contents.");
        return false;
    }
    m_ClipRev = reply.value(QStringLiteral("rev")).toInt(m_ClipRev);
    if (reply.contains(QStringLiteral("error"))) {
        if (error) *error = reply.value(QStringLiteral("error")).toString();
        return false;
    }
    QString decoded;
    if (reply.contains(QStringLiteral("text")) &&
        !DeskPortClipboard::decode(reply.value(QStringLiteral("text")), decoded, m_Clipboard->maxText())) {
        if (error) *error = QStringLiteral("Remote host returned invalid clipboard payload.");
        return false;
    }
    if (outText) *outText = decoded;
    return true;
}

bool LiveMcpBackend::clipboardSet(const QString& text, QString* error) {
    if (!ensureClipboard(error)) return false;
    QString encoded;
    if (!DeskPortClipboard::encode(text, encoded, m_Clipboard->maxText())) {
        if (error) *error = QStringLiteral("Clipboard text exceeds remote host limit or contains NUL bytes.");
        return false;
    }
    const QJsonObject req{
        {QStringLiteral("type"), QStringLiteral("clipboard-poll")},
        {QStringLiteral("seq"), ++m_ClipSeq},
        {QStringLiteral("rev"), m_ClipRev},
        {QStringLiteral("text"), encoded},
    };
    if (!m_Clipboard->submit(req)) {
        if (error) *error = QStringLiteral("Could not submit remote clipboard write request.");
        return false;
    }
    QJsonObject reply;
    QElapsedTimer deadline;
    deadline.start();
    while (!m_Clipboard->take(reply) && m_Clipboard->error().isEmpty() && deadline.elapsed() < 4000) {
        QThread::msleep(20);
    }
    if (reply.isEmpty()) {
        if (error) *error = QStringLiteral("Timed out waiting for remote clipboard confirmation.");
        return false;
    }
    m_ClipRev = reply.value(QStringLiteral("rev")).toInt(m_ClipRev);
    if (reply.contains(QStringLiteral("error"))) {
        if (error) *error = reply.value(QStringLiteral("error")).toString();
        return false;
    }
    return true;
}

} // namespace DeskPortMcp
