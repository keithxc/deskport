// SPDX-License-Identifier: GPL-3.0-or-later
// Signed CoreHID helper (DeskPortVirtualHID.app) spawned by DeskPort's macOS
// host. Owns virtual multi-touch (bound to the active virtual display UUID) and
// virtual DualShock 4 gamepads via Apple's CoreHID HIDVirtualDevice API.

import CoreHID
import Darwin
import Foundation

// MARK: - Protocol constants (must match host/macos/virtualhid-protocol.h)

enum MessageType: UInt8 {
    case touchAttach = 1
    case touchReport = 2
    case touchDetach = 3
    case gamepadAttach = 4
    case gamepadReport = 5
    case gamepadDetach = 6
    case gamepadOutput = 7
}

private let kHeaderBytes = 5
private let kMaxPayloadBytes = 4096
private let kMaxTouchContacts = 10
// Must match kMaxHidContactId in host/macos/virtualhid-protocol.h (strictly < 30 for BackBoard MAX_PATH_COUNT).
private let kMaxHidContactId: UInt8 = 24
private let kTouchReportBytes = 104
private let kMaxGamepads = 4
private let kDualShock4InputReportBytes = 64

private func logError(_ message: String) {
    let line = "DeskPortVirtualHID: \(message)\n"
    if let data = line.data(using: .utf8) {
        FileHandle.standardError.write(data)
    }
}

// MARK: - HID Report Descriptors

private func makeFingerCollection() -> [UInt8] {
    return [
        0x05, 0x0D,        // Usage Page (Digitizers)
        0x55, 0x00,        // Unit Exponent (0)
        0x65, 0x00,        // Unit (None)
        0x35, 0x00,        // Physical Minimum (0)
        0x45, 0x00,        // Physical Maximum (0)
        0x09, 0x22,        // Usage (Finger)
        0xA1, 0x02,        // Collection (Logical)
        0x09, 0x42,        //   Usage (Tip Switch)
        0x09, 0x32,        //   Usage (In Range)
        0x09, 0x47,        //   Usage (Confidence)
        0x15, 0x00,        //   Logical Minimum (0)
        0x25, 0x01,        //   Logical Maximum (1)
        0x75, 0x01,        //   Report Size (1)
        0x95, 0x03,        //   Report Count (3)
        0x81, 0x02,        //   Input (Data, Var, Abs)
        0x95, 0x05,        //   Report Count (5)
        0x81, 0x03,        //   Input (Const, Var, Abs)
        0x09, 0x51,        //   Usage (Contact Identifier)
        0x75, 0x08,        //   Report Size (8)
        0x95, 0x01,        //   Report Count (1)
        0x15, 0x00,        //   Logical Minimum (0)
        0x25, kMaxHidContactId, //   Logical Maximum (24; strictly < BackBoard MAX_PATH_COUNT = 30)
        0x81, 0x02,        //   Input (Data, Var, Abs)
        0x05, 0x01,        //   Usage Page (Generic Desktop)
        0x55, 0x0E,        //   Unit Exponent (-2)
        0x65, 0x11,        //   Unit (cm)
        0x09, 0x30,        //   Usage (X)
        0x15, 0x00,        //   Logical Minimum (0)
        0x26, 0xFF, 0x7F,  //   Logical Maximum (32767)
        0x35, 0x00,        //   Physical Minimum (0)
        0x46, 0x80, 0x0C,  //   Physical Maximum (3200 = 32.00 cm)
        0x75, 0x10,        //   Report Size (16)
        0x95, 0x01,        //   Report Count (1)
        0x81, 0x02,        //   Input (Data, Var, Abs)
        0x09, 0x31,        //   Usage (Y)
        0x46, 0xD0, 0x07,  //   Physical Maximum (2000 = 20.00 cm)
        0x81, 0x02,        //   Input (Data, Var, Abs)
        0x05, 0x0D,        //   Usage Page (Digitizers)
        0x09, 0x48,        //   Usage (Width)
        0x09, 0x49,        //   Usage (Height)
        0x15, 0x00,        //   Logical Minimum (0)
        0x26, 0xFF, 0x03,  //   Logical Maximum (1023)
        0x35, 0x00,        //   Physical Minimum (0)
        0x46, 0xFF, 0x03,  //   Physical Maximum (1023)
        0x75, 0x10,        //   Report Size (16)
        0x95, 0x02,        //   Report Count (2)
        0x81, 0x02,        //   Input (Data, Var, Abs)
        0xC0,              // End Collection
    ]
}

private let kTouchscreenDescriptor: Data = {
    var bytes: [UInt8] = [
        0x05, 0x0D,        // Usage Page (Digitizers)
        0x09, 0x04,        // Usage (Touch Screen)
        0xA1, 0x01,        // Collection (Application)
        0x85, 0x01,        //   Report ID (1)
    ]
    let finger = makeFingerCollection()
    for _ in 0..<kMaxTouchContacts {
        bytes.append(contentsOf: finger)
    }
    bytes.append(contentsOf: [
        0x09, 0x54,        //   Usage (Contact Count)
        0x55, 0x00, 0x65, 0x00,
        0x15, 0x00, 0x25, UInt8(kMaxTouchContacts),
        0x35, 0x00, 0x45, UInt8(kMaxTouchContacts),
        0x75, 0x08, 0x95, 0x01,
        0x81, 0x02,
        0x09, 0x56,        //   Usage (Scan Time)
        0x66, 0x01, 0x10, 0x55, 0x0C,
        0x15, 0x00, 0x27, 0xFF, 0xFF, 0x00, 0x00,
        0x35, 0x00, 0x47, 0xFF, 0xFF, 0x00, 0x00,
        0x75, 0x10, 0x95, 0x01,
        0x81, 0x02,
        0x85, 0x02,        //   Report ID (2)
        0x09, 0x55,        //   Usage (Contact Count Maximum)
        0x55, 0x00, 0x65, 0x00,
        0x15, 0x00, 0x25, UInt8(kMaxTouchContacts),
        0x35, 0x00, 0x45, UInt8(kMaxTouchContacts),
        0x75, 0x08, 0x95, 0x01,
        0xB1, 0x02,        //   Feature (Data, Var, Abs)
        0xC0,
    ])
    return Data(bytes)
}()

// DualShock 4 v2 USB (VID 0x054C, PID 0x09CC) descriptor matching GameController
// and libvirtualhid's 64-byte Input Report ID 0x01 + 32-byte Output Report ID 0x05.
private let kDualShock4Descriptor = Data([
    0x05, 0x01,        // Usage Page (Generic Desktop)
    0x09, 0x05,        // Usage (Game Pad)
    0xA1, 0x01,        // Collection (Application)
    0x85, 0x01,        //   Report ID (1)
    0x09, 0x30,        //   Usage (X)
    0x09, 0x31,        //   Usage (Y)
    0x09, 0x32,        //   Usage (Z)
    0x09, 0x35,        //   Usage (Rz)
    0x15, 0x00,        //   Logical Minimum (0)
    0x26, 0xFF, 0x00,  //   Logical Maximum (255)
    0x75, 0x08,        //   Report Size (8)
    0x95, 0x04,        //   Report Count (4)
    0x81, 0x02,        //   Input (Data, Var, Abs)
    0x09, 0x39,        //   Usage (Hat switch)
    0x15, 0x00,        //   Logical Minimum (0)
    0x25, 0x07,        //   Logical Maximum (7)
    0x35, 0x00,        //   Physical Minimum (0)
    0x46, 0x3B, 0x01,  //   Physical Maximum (315)
    0x65, 0x14,        //   Unit (Degrees)
    0x75, 0x04,        //   Report Size (4)
    0x95, 0x01,        //   Report Count (1)
    0x81, 0x42,        //   Input (Data, Var, Abs, Null)
    0x65, 0x00,        //   Unit (None)
    0x05, 0x09,        //   Usage Page (Button)
    0x19, 0x01,        //   Usage Minimum (1)
    0x29, 0x0E,        //   Usage Maximum (14)
    0x15, 0x00,        //   Logical Minimum (0)
    0x25, 0x01,        //   Logical Maximum (1)
    0x75, 0x01,        //   Report Size (1)
    0x95, 0x0E,        //   Report Count (14)
    0x81, 0x02,        //   Input (Data, Var, Abs)
    0x06, 0x00, 0xFF,  //   Usage Page (Vendor Defined 0xFF00)
    0x09, 0x20,        //   Usage (0x20)
    0x75, 0x06,        //   Report Size (6)
    0x95, 0x01,        //   Report Count (1)
    0x81, 0x02,        //   Input (Data, Var, Abs)
    0x05, 0x01,        //   Usage Page (Generic Desktop)
    0x09, 0x33,        //   Usage (Rx)
    0x09, 0x34,        //   Usage (Ry)
    0x15, 0x00,        //   Logical Minimum (0)
    0x26, 0xFF, 0x00,  //   Logical Maximum (255)
    0x75, 0x08,        //   Report Size (8)
    0x95, 0x02,        //   Report Count (2)
    0x81, 0x02,        //   Input (Data, Var, Abs)
    0x06, 0x00, 0xFF,  //   Usage Page (Vendor Defined 0xFF00)
    0x09, 0x21,        //   Usage (0x21)
    0x95, 0x36,        //   Report Count (54) -> total 64 bytes with Report ID
    0x81, 0x02,        //   Input (Data, Var, Abs)
    0x85, 0x05,        //   Report ID (5)
    0x09, 0x22,        //   Usage (0x22)
    0x95, 0x1F,        //   Report Count (31) -> total 32 bytes with Report ID
    0x91, 0x02,        //   Output (Data, Var, Abs)
    0x85, 0x02,        //   Report ID (2) - calibration feature report
    0x09, 0x24,        //   Usage (0x24)
    0x95, 0x24,        //   Report Count (36)
    0xB1, 0x02,        //   Feature (Data, Var, Abs)
    0x85, 0x12,        //   Report ID (18) - MAC address feature report
    0x06, 0x02, 0xFF,  //   Usage Page (0xFF02)
    0x09, 0x21,        //   Usage (0x21)
    0x95, 0x0F,        //   Report Count (15)
    0xB1, 0x02,        //   Feature (Data, Var, Abs)
    0xC0,              // End Collection
])

// MARK: - Socket Writer

final class ChannelWriter: @unchecked Sendable {
    private let fd: Int32
    private let lock = NSLock()

    init(fd: Int32) {
        self.fd = fd
    }

    func send(type: MessageType, payload: Data) {
        guard payload.count <= kMaxPayloadBytes else { return }
        var frame = Data(capacity: kHeaderBytes + payload.count)
        frame.append(type.rawValue)
        var len = UInt32(payload.count).littleEndian
        withUnsafeBytes(of: &len) { frame.append(contentsOf: $0) }
        frame.append(payload)

        lock.lock()
        defer { lock.unlock() }
        frame.withUnsafeBytes { raw in
            guard let base = raw.baseAddress else { return }
            var written = 0
            while written < frame.count {
                let n = Darwin.write(fd, base.advanced(by: written), frame.count - written)
                if n < 0 {
                    if errno == EINTR || errno == EAGAIN { continue }
                    return
                }
                if n == 0 { return }
                written += n
            }
        }
    }
}

// MARK: - Virtual Device Delegates

final class TouchDelegate: HIDVirtualDeviceDelegate, @unchecked Sendable {
    func hidVirtualDevice(
        _ device: HIDVirtualDevice,
        receivedSetReportRequestOfType type: HIDReportType,
        id: HIDReportID?,
        data: Data
    ) async throws {}

    func hidVirtualDevice(
        _ device: HIDVirtualDevice,
        receivedGetReportRequestOfType type: HIDReportType,
        id: HIDReportID?,
        maxSize: Int
    ) async throws -> Data {
        if id?.rawValue == 2 {
            return Data([0x02, UInt8(kMaxTouchContacts)])
        }
        return Data(repeating: 0, count: min(max(maxSize, 1), 64))
    }
}

final class GamepadDelegate: HIDVirtualDeviceDelegate, @unchecked Sendable {
    private let slot: UInt8
    private let writer: ChannelWriter

    init(slot: UInt8, writer: ChannelWriter) {
        self.slot = slot
        self.writer = writer
    }

    func hidVirtualDevice(
        _ device: HIDVirtualDevice,
        receivedSetReportRequestOfType type: HIDReportType,
        id: HIDReportID?,
        data: Data
    ) async throws {
        guard type == .output else { return }
        var report = Data()
        if let rid = id?.rawValue {
            if data.first == rid && data.count >= 32 {
                report.append(data)
            } else {
                report.append(rid)
                report.append(data)
            }
        } else {
            report.append(data)
        }
        guard !report.isEmpty else { return }
        var payload = Data(capacity: 1 + report.count)
        payload.append(slot)
        payload.append(report)
        writer.send(type: .gamepadOutput, payload: payload)
    }

    func hidVirtualDevice(
        _ device: HIDVirtualDevice,
        receivedGetReportRequestOfType type: HIDReportType,
        id: HIDReportID?,
        maxSize: Int
    ) async throws -> Data {
        let reportID = id?.rawValue ?? 0
        var response = Data(repeating: 0, count: max(1, min(maxSize, 64)))
        response[0] = reportID
        if reportID == 0x12 && response.count >= 16 {
            // Locally administered MAC address for DS4 feature report 0x12.
            response[1] = 0x02
            response[2] = 0x00
            response[3] = 0x44
            response[4] = 0x50
            response[5] = 0x00
            response[6] = slot
        }
        return response
    }
}

// MARK: - Device Controller

actor VirtualHIDController {
    private let writer: ChannelWriter
    private var touchDevice: HIDVirtualDevice?
    private var touchDelegate: TouchDelegate?
    private var touchDisplayUUID: String = ""

    private var gamepads: [UInt8: HIDVirtualDevice] = [:]
    private var gamepadDelegates: [UInt8: GamepadDelegate] = [:]

    init(writer: ChannelWriter) {
        self.writer = writer
    }

    func handle(type: MessageType, payload: Data) async {
        switch type {
        case .touchAttach:
            guard let uuid = String(data: payload, encoding: .utf8), !uuid.isEmpty else { return }
            await attachTouch(displayUUID: uuid)

        case .touchReport:
            guard payload.count == kTouchReportBytes, let dev = touchDevice else { return }
            do {
                try await dev.dispatchInputReport(data: payload, timestamp: SuspendingClock.now)
            } catch {
                logError("touch dispatchInputReport failed: \(error)")
            }

        case .touchDetach:
            touchDevice = nil
            touchDelegate = nil
            touchDisplayUUID = ""

        case .gamepadAttach:
            guard payload.count == 1 else { return }
            let slot = payload[0]
            guard slot < UInt8(kMaxGamepads) else { return }
            await attachGamepad(slot: slot)

        case .gamepadReport:
            guard payload.count == 1 + kDualShock4InputReportBytes else { return }
            let slot = payload[0]
            guard let dev = gamepads[slot] else { return }
            let report = Data(payload.dropFirst())
            do {
                try await dev.dispatchInputReport(data: report, timestamp: SuspendingClock.now)
            } catch {
                logError("gamepad[\(slot)] dispatchInputReport failed: \(error)")
            }

        case .gamepadDetach:
            guard payload.count == 1 else { return }
            let slot = payload[0]
            gamepads.removeValue(forKey: slot)
            gamepadDelegates.removeValue(forKey: slot)

        case .gamepadOutput:
            break
        }
    }

    func shutdown() {
        touchDevice = nil
        touchDelegate = nil
        touchDisplayUUID = ""
        gamepads.removeAll()
        gamepadDelegates.removeAll()
    }

    private func attachTouch(displayUUID: String) async {
        if touchDevice != nil && touchDisplayUUID == displayUUID {
            return
        }
        touchDevice = nil
        touchDelegate = nil
        touchDisplayUUID = ""

        let props = HIDVirtualDevice.Properties(
            descriptor: kTouchscreenDescriptor,
            vendorID: 0x4450,
            productID: 0x0015,
            transport: .usb,
            product: "DeskPort Virtual Touchscreen",
            manufacturer: "DeskPort",
            uniqueID: "deskport-touch-\(displayUUID)",
            extraProperties: [
                "displayUUID": displayUUID as NSString,
                "DisplayIntegrated": NSNumber(value: true),
            ]
        )
        guard let device = HIDVirtualDevice(properties: props) else {
            logError("HIDVirtualDevice(touch) returned nil (check entitlement/provisioning/TCC)")
            return
        }
        let delegate = TouchDelegate()
        await device.activate(delegate: delegate)
        touchDevice = device
        touchDelegate = delegate
        touchDisplayUUID = displayUUID
    }

    private func attachGamepad(slot: UInt8) async {
        if gamepads[slot] != nil {
            return
        }
        let props = HIDVirtualDevice.Properties(
            descriptor: kDualShock4Descriptor,
            vendorID: 0x054C,
            productID: 0x09CC,
            transport: .usb,
            product: "Wireless Controller",
            manufacturer: "Sony Interactive Entertainment",
            versionNumber: 0x0100,
            serialNumber: String(format: "02:00:44:50:00:%02X", slot),
            uniqueID: "deskport-ds4-\(slot)"
        )
        guard let device = HIDVirtualDevice(properties: props) else {
            logError("HIDVirtualDevice(gamepad[\(slot)]) returned nil (check entitlement/provisioning/TCC)")
            return
        }
        let delegate = GamepadDelegate(slot: slot, writer: writer)
        await device.activate(delegate: delegate)
        gamepads[slot] = device
        gamepadDelegates[slot] = delegate
    }
}

// MARK: - Entry Point

private func readExact(fd: Int32, count: Int) -> Data? {
    var data = Data(count: count)
    var offset = 0
    while offset < count {
        let n = data.withUnsafeMutableBytes { raw -> Int in
            guard let base = raw.baseAddress else { return -1 }
            return Darwin.read(fd, base.advanced(by: offset), count - offset)
        }
        if n < 0 {
            if errno == EINTR { continue }
            return nil
        }
        if n == 0 {
            return nil
        }
        offset += n
    }
    return data
}

@main
struct DeskPortVirtualHIDMain {
    static func main() async {
        Darwin.signal(SIGPIPE, SIG_IGN)

        let args = CommandLine.arguments
        if args.contains("--version") || args.contains("--help") {
            print("DeskPortVirtualHID")
            return
        }

        var fd: Int32 = -1
        if let idx = args.firstIndex(of: "--fd"), idx + 1 < args.count, let parsed = Int32(args[idx + 1]) {
            fd = parsed
        }
        guard fd >= 0 else {
            logError("usage: DeskPortVirtualHID --fd <socket_fd>")
            Darwin.exit(2)
        }

        let writer = ChannelWriter(fd: fd)
        let controller = VirtualHIDController(writer: writer)

        let stream = AsyncStream<(MessageType, Data)> { continuation in
            let readerThread = Thread {
                while let header = readExact(fd: fd, count: kHeaderBytes) {
                    let rawType = header[0]
                    let length = Int(UInt32(header[1]) |
                                     (UInt32(header[2]) << 8) |
                                     (UInt32(header[3]) << 16) |
                                     (UInt32(header[4]) << 24))
                    guard let msgType = MessageType(rawValue: rawType), length <= kMaxPayloadBytes else {
                        logError("malformed frame header type=\(rawType) len=\(length)")
                        break
                    }
                    let payload: Data
                    if length > 0 {
                        guard let bytes = readExact(fd: fd, count: length) else {
                            break
                        }
                        payload = bytes
                    } else {
                        payload = Data()
                    }
                    continuation.yield((msgType, payload))
                }
                continuation.finish()
            }
            readerThread.name = "DeskPortVirtualHID.Reader"
            readerThread.start()
        }

        for await (msgType, payload) in stream {
            await controller.handle(type: msgType, payload: payload)
        }
        await controller.shutdown()
    }
}
