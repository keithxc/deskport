// SPDX-License-Identifier: GPL-3.0-or-later
// A session-scoped Windows display-mode owner. Never edits registry defaults.
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QSet>
#include <QLockFile>
#include <QSaveFile>
#include <QSettings>
#include <QString>
#include <QUuid>
#include <windows.h>
#include <shellapi.h>
#include <setupapi.h>
#include <devguid.h>
#include <cstdio>
#include <iostream>
#include <string>
#include <vector>
#include <algorithm>
#include "display-request.h"
#include "display-service-ipc.h"
#include "display-dpi.h"
#include "display-topology.h"
#include "text-caret.h"

namespace {
void send(const QJsonObject& value) {
    const auto bytes = QJsonDocument(value).toJson(QJsonDocument::Compact);
    std::cout << bytes.constData() << std::endl;
    // Errors also go to the host log; the client only shows a summary.
    if (value.contains("error")) std::cerr << "Display helper error: " << bytes.constData() << std::endl;
}
QString ownedAdapterHardware(const QString& instance) {
    if (instance.isEmpty()) return {};
    auto devices = SetupDiGetClassDevsW(&GUID_DEVCLASS_DISPLAY, nullptr, nullptr, DIGCF_PRESENT);
    if (devices == INVALID_HANDLE_VALUE) return {};
    QString result;
    SP_DEVINFO_DATA info{}; info.cbSize = sizeof(info);
    for (DWORD i = 0; SetupDiEnumDeviceInfo(devices, i, &info); ++i) {
        wchar_t id[1024]{}, hardware[4096]{};
        if (SetupDiGetDeviceInstanceIdW(devices, &info, id, 1024, nullptr) &&
            instance.compare(QString::fromWCharArray(id), Qt::CaseInsensitive) == 0 &&
            SetupDiGetDeviceRegistryPropertyW(devices, &info, SPDRP_HARDWAREID, nullptr,
                reinterpret_cast<PBYTE>(hardware), sizeof(hardware), nullptr)) {
            result = QString::fromWCharArray(hardware);
            break;
        }
    }
    // EnumDisplayDevices exposes hardware IDs, not PnP instance IDs. Only map
    // when the verified owned instance is the sole adapter with this hardware ID.
    int matches = 0;
    for (DWORD i = 0; !result.isEmpty() && SetupDiEnumDeviceInfo(devices, i, &info); ++i) {
        wchar_t hardware[4096]{};
        if (SetupDiGetDeviceRegistryPropertyW(devices, &info, SPDRP_HARDWAREID, nullptr,
                reinterpret_cast<PBYTE>(hardware), sizeof(hardware), nullptr) &&
            result.compare(QString::fromWCharArray(hardware), Qt::CaseInsensitive) == 0) ++matches;
    }
    SetupDiDestroyDeviceInfoList(devices);
    return matches == 1 ? result : QString();
}
// The elevated companion survives this helper being killed. It owns the full
// pre-sharing topology and disables the exact owned PnP instance on release.
struct DisplayLease {
    HANDLE ready=nullptr, release=nullptr, process=nullptr;
    QString error;
    HANDLE request=nullptr, completed=nullptr, mapping=nullptr;
    DisplayModeRequest* modeRequest=nullptr;
    bool start() {
        std::cerr << "Display lease: requesting installed display service" << std::endl;
        const auto nonce=QUuid::createUuid().toString(QUuid::WithoutBraces);
        const auto prefix=QStringLiteral("Local\\DeskPort.Display.")+nonce;
        deskport::display_service::Handle token;
        if(!OpenProcessToken(GetCurrentProcess(),TOKEN_QUERY,&token.h)){error="Cannot identify the console logon";return false;}
        const auto sid=deskport::display_service::logonSid(token);
        PSECURITY_DESCRIPTOR descriptor=nullptr;
        const auto sddl=L"D:P(A;;GA;;;SY)(A;;GA;;;"+sid+L")S:(ML;;NW;;;ME)";
        if(sid.empty()||!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(),SDDL_REVISION_1,&descriptor,nullptr)){
            error="Cannot protect display lease objects";return false;
        }
        SECURITY_ATTRIBUTES security{sizeof(security),descriptor,FALSE};
        ready=CreateEventW(&security,TRUE,FALSE,reinterpret_cast<LPCWSTR>((prefix+".ready").utf16()));
        release=CreateEventW(&security,TRUE,FALSE,reinterpret_cast<LPCWSTR>((prefix+".release").utf16()));
        request=CreateEventW(&security,FALSE,FALSE,reinterpret_cast<LPCWSTR>((prefix+".request").utf16()));
        completed=CreateEventW(&security,FALSE,FALSE,reinterpret_cast<LPCWSTR>((prefix+".completed").utf16()));
        mapping=CreateFileMappingW(INVALID_HANDLE_VALUE,&security,PAGE_READWRITE,0,sizeof(DisplayModeRequest),reinterpret_cast<LPCWSTR>((prefix+".mode").utf16()));
        LocalFree(descriptor);
        if(mapping)modeRequest=static_cast<DisplayModeRequest*>(MapViewOfFile(mapping,FILE_MAP_ALL_ACCESS,0,0,sizeof(DisplayModeRequest)));
        if(!ready||!release||!request||!completed||!modeRequest){error="Cannot create display recovery events";return false;}
        const auto code=deskport::display_service::acquire(nonce.toStdWString(),process);
        if(code){error=QString("The installed DeskPort display service is unavailable or denied this session (error %1). Repair the installation; sharing was not started.").arg(code);return false;}
        std::cerr << "Display lease: service authorized; waiting for guard" << std::endl;
        HANDLE waiting[]{ready,process};
        if(WaitForMultipleObjects(2,waiting,FALSE,15000)!=WAIT_OBJECT_0){error="Independent display recovery guard could not prepare the owned device";return false;}
        std::cerr << "Display lease: guard ready" << std::endl;
        return true;
    }
    DWORD command(DWORD operation,DWORD width=0,DWORD height=0,DWORD scale=0,DWORD* percentage=nullptr) {
        ResetEvent(completed);
        modeRequest->operation=operation;modeRequest->width=width;modeRequest->height=height;modeRequest->scale=scale;
        modeRequest->dpiPercent=0;modeRequest->result=ERROR_IO_PENDING;
        MemoryBarrier();SetEvent(request);
        HANDLE waiting[]{completed,process};
        if(WaitForMultipleObjects(2,waiting,FALSE,20000)!=WAIT_OBJECT_0)return ERROR_TIMEOUT;
        MemoryBarrier();
        if(percentage)*percentage=modeRequest->dpiPercent;
        if(modeRequest->result)std::cerr<<"Display operation "<<operation<<" failed: "<<modeRequest->result<<std::endl;
        return modeRequest->result;
    }
    bool resize(unsigned width,unsigned height){return command(deskport::display_dpi::ResizeMode,width,height)==ERROR_SUCCESS;}
    bool finish() {
        if(!process)return true;
        SetEvent(release);
        const auto waited=WaitForSingleObject(process,30000);DWORD result=ERROR_TIMEOUT;
        if(waited==WAIT_OBJECT_0)GetExitCodeProcess(process,&result);
        if(waited==WAIT_OBJECT_0){CloseHandle(process);process=nullptr;}
        if(result){std::cerr<<"Full display recovery failed: "<<result<<"; durable snapshot retained"<<std::endl;return false;}
        return true;
    }
    ~DisplayLease(){finish();if(modeRequest)UnmapViewOfFile(modeRequest);if(mapping)CloseHandle(mapping);if(request)CloseHandle(request);if(completed)CloseHandle(completed);if(process)CloseHandle(process);if(ready)CloseHandle(ready);if(release)CloseHandle(release);}
};
QString path;
QString output;
QString captureOutput;
DEVMODEW original{};
bool changed = false;
bool privateVirtual = false;
bool headlessVirtual = false;
DisplayLease* activeLease = nullptr;
bool dpiSession = false;
bool current(DEVMODEW& mode) {
    mode = {}; mode.dmSize = sizeof(mode);
    return EnumDisplaySettingsExW(reinterpret_cast<LPCWSTR>(output.utf16()), ENUM_CURRENT_SETTINGS, &mode, 0);
}
// A recreated indirect display can report a successful 0x0 current/registry
// query while it is detached. Only position it with a real enumerated mode.
bool listedMode(LPCWSTR name, DEVMODEW& listed, DWORD width, DWORD height) {
    bool found = false;
    for (DWORD index = 0; index < 4096; ++index) {
        DEVMODEW mode{}; mode.dmSize = sizeof(mode);
        if (!EnumDisplaySettingsExW(name, index, &mode, 0)) break;
        if (!mode.dmPelsWidth || !mode.dmPelsHeight || !mode.dmBitsPerPel) continue;
        if (!found || (mode.dmPelsWidth == width && mode.dmPelsHeight == height && mode.dmBitsPerPel >= listed.dmBitsPerPel)) {
            listed = mode; found = true;
        }
    }
    return found;
}
bool usableMode(LPCWSTR name, DEVMODEW& mode, DWORD width, DWORD height) {
    mode = {}; mode.dmSize = sizeof(mode);
    if (EnumDisplaySettingsExW(name, ENUM_CURRENT_SETTINGS, &mode, 0) && mode.dmPelsWidth && mode.dmPelsHeight) return true;
    mode = {}; mode.dmSize = sizeof(mode);
    if (EnumDisplaySettingsExW(name, ENUM_REGISTRY_SETTINGS, &mode, 0) && mode.dmPelsWidth && mode.dmPelsHeight) return true;
    return listedMode(name, mode, width, height);
}
bool writeState(bool pending) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    const auto bytes = QJsonDocument(QJsonObject{
        {"version", 1}, {"output", output}, {"pending", pending}, {"virtual", privateVirtual},
        {"original", QString::fromLatin1(QByteArray(reinterpret_cast<const char*>(&original), sizeof(original)).toBase64())}
    }).toJson();
    if(file.write(bytes)!=bytes.size()||!file.commit())return false;
    QSaveFile capture(QFileInfo(path).absolutePath()+"/windows-capture-output");
    const auto name=(captureOutput.isEmpty()?output:captureOutput).toUtf8()+'\n';
    return capture.open(QIODevice::WriteOnly)&&capture.write(name)==name.size()&&capture.commit();
}
using deskport::display_topology::ActiveTopology;
using deskport::display_topology::dropAdapter;
using deskport::display_topology::preservesPhysicalSources;
ActiveTopology sessionTopology;
ActiveTopology idleTopology;
bool policyChanged = false;
deskport::display_topology::TopologyContext topologyContext() {
    return {output, captureOutput, original, privateVirtual, headlessVirtual, sessionTopology, idleTopology};
}
bool applyMode(DEVMODEW target) {
    return deskport::display_topology::applyMode(topologyContext(), target);
}
bool applyPolicy(DEVMODEW target, int policy) {
    return deskport::display_topology::applyPolicy(topologyContext(), target, policy, writeState);
}
bool restore(bool releaseDpi=true) {
    // Restore while the old source/mode still exposes its valid DPI range.
    // Changing the mode first can make the old 2x preference exceed the new
    // mode's UI limit, preventing a verified restore.
    if(dpiSession) {
        if(activeLease->command(deskport::display_dpi::ResetDpi))return false;
    }
    if (!changed) {
        if(dpiSession&&releaseDpi) {
            if(activeLease->command(deskport::display_dpi::RestoreDpi))return false;
            dpiSession=false;
        }
        return true;
    }
    // Apply only the display that this helper changed, without modifying saved defaults.
    if (privateVirtual && policyChanged) {
        auto baseline=idleTopology;
        const auto rc=SetDisplayConfig(UINT32(baseline.paths.size()),baseline.paths.data(),UINT32(baseline.modes.size()),baseline.modes.data(),SDC_APPLY|SDC_USE_SUPPLIED_DISPLAY_CONFIG|SDC_VIRTUAL_MODE_AWARE);
        ActiveTopology verified;
        if(rc||!verified.read()||!preservesPhysicalSources(baseline,verified))return false;
        policyChanged=false;
    } else if (!applyMode(original)) return false;
    // Reapply the original absolute percentage only after restoring the idle
    // mode: Windows recommendations (and therefore relative steps) vary by mode.
    if(dpiSession&&releaseDpi) {
        if(activeLease->command(deskport::display_dpi::RestoreDpi))return false;
        dpiSession=false;
    }
    changed = false;
    captureOutput.clear();
    return writeState(false);
}
}
int main(int argc, char** argv) {
    QCoreApplication app(argc, argv);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (app.arguments().value(1)=="--text-caret") return runTextCaretProbe(app.arguments());
    DisplayLease recovery;
    activeLease=&recovery;
    const auto directory = qEnvironmentVariable("DESKPORT_DISPLAY_STATE_DIR");
    if (directory.isEmpty() || !QDir().mkpath(directory)) {
        send({{"error", "Missing private display state directory"}}); return 1;
    }
    QLockFile lock(directory + "/windows-display.lock"); lock.setStaleLockTime(0);
    if (!lock.tryLock()) { send({{"error", "Another display owner is running"}}); return 1; }
    path = directory + "/windows-display.json";
    const auto lease = CreateMutexW(nullptr, FALSE, L"Global\\DeskPort.WindowsDisplay.Owner");
    if (!lease || GetLastError() == ERROR_ALREADY_EXISTS) {
        if (lease) CloseHandle(lease);
        send({{"error", "Another DeskPort display owner is active in this Windows session"}}); return 1;
    }
    QSettings machine("HKEY_LOCAL_MACHINE\\Software\\DeskPort", QSettings::NativeFormat);
    const auto ownedInstance = machine.value("VirtualDisplayDevice").toString();
    QFile previous(path);
    if (previous.exists()) {
        if (!previous.open(QIODevice::ReadOnly)) { send({{"error", "Cannot read display recovery state"}}); return 1; }
        const auto saved = QJsonDocument::fromJson(previous.readAll()).object();
        previous.close(); // Windows cannot atomically replace an open recovery file.
        if (saved["pending"].toBool()) {
            const auto bytes = QByteArray::fromBase64(saved["original"].toString().toLatin1());
            output = saved["output"].toString();
            if (saved["version"].toInt() != 1 || bytes.size() != sizeof(original) || !output.startsWith("\\\\.\\DISPLAY")) {
                send({{"error", "Invalid display recovery record; original record retained"}}); return 1;
            }
            memcpy(&original, bytes.constData(), sizeof(original));
            if (original.dmSize != sizeof(original) || original.dmDriverExtra != 0) {
                send({{"error", "Invalid saved display mode"}}); return 1;
            }
            if (saved["virtual"].toBool()) {
                // The independent guardian restores the physical topology and
                // disables this device even when the helper is killed. Replaying
                // a stale GDI mode here would re-enable it outside that guard.
                // The new lease below must verify the disabled device baseline.
                if (ownedInstance.isEmpty()) { send({{"error", "The virtual display recovery owner is missing"}}); return 1; }
            } else {
                changed = true;
                if (!restore()) { send({{"error", "Previous display restoration failed; reconnect the display and retry"}}); return 1; }
            }
        }
    }
    // Bind only the device instance created by DeskPort, never an independently
    // installed VDD adapter with the same vendor or friendly name.
    if(!ownedInstance.isEmpty()&&!sessionTopology.read()){send({{"error", "Cannot capture the pre-sharing display topology"}});return 1;}
    // A previous session whose guardian was itself terminated can leave the
    // owned output active here; the new guardian recovers it before enabling.
    // The pre-sharing layout must contain physical outputs only. The adapter
    // LUID changes on every enable, so identify it now by hardware ID.
    if(!ownedInstance.isEmpty()) {
        const auto ownedHardware=ownedAdapterHardware(ownedInstance);
        for(const auto& path:std::vector<DISPLAYCONFIG_PATH_INFO>(sessionTopology.paths)) {
            DISPLAYCONFIG_SOURCE_DEVICE_NAME name{};
            name.header.type=DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
            name.header.size=sizeof(name);name.header.adapterId=path.sourceInfo.adapterId;name.header.id=path.sourceInfo.id;
            if(ownedHardware.isEmpty()||DisplayConfigGetDeviceInfo(&name.header))continue;
            DISPLAY_DEVICEW device{};device.cb=sizeof(device);
            for(DWORD i=0;EnumDisplayDevicesW(nullptr,i,&device,0);++i) {
                if(!_wcsicmp(device.DeviceName,name.viewGdiDeviceName)&&
                   QString::fromWCharArray(device.DeviceID).compare(ownedHardware,Qt::CaseInsensitive)==0) {
                    dropAdapter(sessionTopology,path.sourceInfo.adapterId);
                    std::cerr<<"Display lease: removed a stale owned output from the pre-sharing layout"<<std::endl;
                    break;
                }
                device={};device.cb=sizeof(device);
            }
        }
    }
    if (!ownedInstance.isEmpty() && !recovery.start()) { send({{"error", recovery.error}}); return 1; }
    const auto owned = ownedAdapterHardware(ownedInstance);
    if (!ownedInstance.isEmpty() && owned.isEmpty()) {
        send({{"error", "The owned virtual display is missing or ambiguous; no other display was selected"}}); return 1;
    }
    output.clear();
    QString physical;
    // PnP reports DN_STARTED before the indirect display publishes its output.
    // Reconnects must wait for that output instead of treating the short gap as
    // a missing adapter. Never fall back to a different adapter during the wait.
    for (int attempt = 0; attempt < 50; ++attempt) {
      output.clear(); physical.clear();
      DISPLAY_DEVICEW device{}; device.cb = sizeof(device);
      for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &device, 0); ++i) {
        if (!owned.isEmpty() && QString::fromWCharArray(device.DeviceID).compare(owned, Qt::CaseInsensitive) == 0) {
            output = QString::fromWCharArray(device.DeviceName);
            privateVirtual = true;
        }
        if ((device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) && (device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP))
            physical = QString::fromWCharArray(device.DeviceName);
        device = {}; device.cb = sizeof(device);
      }
      DEVMODEW readyMode{}; readyMode.dmSize = sizeof(readyMode);
      if (owned.isEmpty() || (!output.isEmpty() &&
          EnumDisplaySettingsExW(reinterpret_cast<LPCWSTR>(output.utf16()), ENUM_CURRENT_SETTINGS, &readyMode, 0))) break;
      Sleep(100);
    }
    if (!owned.isEmpty() && output.isEmpty()) {
        send({{"error", "The owned virtual adapter has no available display output"}}); return 1;
    }
    if (output.isEmpty()) output = physical;
    if (output.isEmpty() || !current(original)) {
        original = {}; original.dmSize = sizeof(original);
        if (output.isEmpty() || !EnumDisplaySettingsExW(reinterpret_cast<LPCWSTR>(output.utf16()), ENUM_REGISTRY_SETTINGS, &original, 0)) {
            send({{"error", "Cannot read the selected Windows display mode"}}); return 1;
        }
    }
    // A detached owned output can have no saved mode (Windows reports 0x0),
    // which every display change rejects. Start from a mode the driver lists;
    // the session sets its own size afterwards.
    if (privateVirtual && (!original.dmPelsWidth || !original.dmPelsHeight)) {
        DEVMODEW listed{}; listed.dmSize = sizeof(listed);
        if (!listedMode(reinterpret_cast<LPCWSTR>(output.utf16()), listed, 1920, 1080)) { send({{"error", "The virtual display lists no display modes"}}); return 1; }
        std::cerr << "Display lease: owned output had no saved mode; starting at "
                  << listed.dmPelsWidth << "x" << listed.dmPelsHeight << std::endl;
        original = listed;
    }
    if (privateVirtual) {
        std::cerr << "Display lease: positioning owned output" << std::endl;

        // Enabling an indirect display can make Windows retire the closed
        // laptop panel. A sole remaining source must be placed at (0, 0), not
        // to the right of the no-longer-active panel. The independent guardian
        // still owns the complete pre-enable snapshot for final restoration.
        QString activePhysical;
        DISPLAY_DEVICEW active{};active.cb=sizeof(active);
        for(DWORD i=0;EnumDisplayDevicesW(nullptr,i,&active,0);++i) {
            const auto name=QString::fromWCharArray(active.DeviceName);
            if((active.StateFlags&DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)&&name!=output&&
               (activePhysical.isEmpty()||(active.StateFlags&DISPLAY_DEVICE_PRIMARY_DEVICE)))activePhysical=name;
            active={};active.cb=sizeof(active);
        }
        headlessVirtual=activePhysical.isEmpty();
        if(headlessVirtual) {
            original.dmPosition={0,0};
            sessionTopology.paths.clear();sessionTopology.modes.clear();
            std::cerr<<"Display lease: owned output is the only active display"<<std::endl;
        } else {
            physical=activePhysical;
            DEVMODEW primary{}; primary.dmSize = sizeof(primary);
            if (!EnumDisplaySettingsExW(reinterpret_cast<LPCWSTR>(physical.utf16()), ENUM_CURRENT_SETTINGS, &primary, 0)) {
                send({{"error", "Cannot determine the physical desktop layout"}}); return 1;
            }
            LONG right = primary.dmPosition.x + LONG(primary.dmPelsWidth);
            DISPLAY_DEVICEW other{}; other.cb = sizeof(other);
            for (DWORD i=0; EnumDisplayDevicesW(nullptr,i,&other,0); ++i) {
                if ((other.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) &&
                    output != QString::fromWCharArray(other.DeviceName)) {
                    DEVMODEW mode{}; mode.dmSize=sizeof(mode);
                    if (EnumDisplaySettingsExW(other.DeviceName,ENUM_CURRENT_SETTINGS,&mode,0))
                        right=qMax(right,mode.dmPosition.x+LONG(mode.dmPelsWidth));
                }
                other={}; other.cb=sizeof(other);
            }
            // The pre-sharing snapshot is authoritative: enabling the indirect
            // display can make Windows apply temporary defaults (retire a panel,
            // split a duplicate group, change resolutions) that the topology
            // rebuild undoes. Position against the restored layout only.
            bool fromSnapshot=false;
            for(size_t i=0;i<sessionTopology.modes.size();++i) {
                const auto& mode=sessionTopology.modes[i];
                if(mode.infoType!=DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE)continue;
                // CCD reports the unrotated source size; a panel rotated by 90
                // or 270 degrees spans its height across the desktop.
                bool turned=false;
                for(const auto& path:sessionTopology.paths) {
                    const auto index=(path.flags&DISPLAYCONFIG_PATH_SUPPORT_VIRTUAL_MODE)?path.sourceInfo.sourceModeInfoIdx:path.sourceInfo.modeInfoIdx;
                    if(index==i)turned=path.targetInfo.rotation==DISPLAYCONFIG_ROTATION_ROTATE90||path.targetInfo.rotation==DISPLAYCONFIG_ROTATION_ROTATE270;
                }
                const LONG edge=mode.sourceMode.position.x+LONG(turned?mode.sourceMode.height:mode.sourceMode.width);
                right=fromSnapshot?qMax(right,edge):edge; fromSnapshot=true;
            }
            // Windows may reactivate a remembered placement above the primary.
            // Always place this session's owned output to the right of all existing
            // outputs; the external lease restores the actual pre-session topology.
            original.dmPosition.x = right;
            // The pre-sharing primary is at the origin of the restored layout.
            original.dmPosition.y = fromSnapshot ? 0 : primary.dmPosition.y;
        }
        original.dmFields |= DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT;
        std::cerr << "Display lease: owned output " << original.dmPelsWidth << "x" << original.dmPelsHeight
                  << " bpp=" << original.dmBitsPerPel << " hz=" << original.dmDisplayFrequency
                  << " at " << original.dmPosition.x << "," << original.dmPosition.y
                  << " fields=0x" << std::hex << original.dmFields << std::dec << std::endl;
        if (!writeState(true) || !applyMode(original)) {
            send({{"error", "Cannot activate the DeskPort virtual display"}}); return 1;
        }
        std::cerr << "Display lease: owned output positioned" << std::endl;
    }
    if (!writeState(false)) {
        send({{"error", "Cannot snapshot the current Windows display"}}); return 1;
    }
    if(privateVirtual&&!idleTopology.read()){send({{"error","Cannot snapshot the idle display topology"}});return 1;}
    QJsonArray modes; QSet<QString> seenModes;
    for(DWORD index=0; index<4096; ++index) {
        DEVMODEW mode{}; mode.dmSize=sizeof(mode);
        if(!EnumDisplaySettingsExW(reinterpret_cast<LPCWSTR>(output.utf16()),index,&mode,0))break;
        const int w=int(mode.dmPelsWidth),h=int(mode.dmPelsHeight);
        const auto key=QString::number(w)+"x"+QString::number(h);
        if(w>=640&&w<=7680&&h>=360&&h<=4320&&w%4==0&&h%4==0&&mode.dmBitsPerPel==original.dmBitsPerPel&&!seenModes.contains(key)&&modes.size()<96) {
            seenModes.insert(key);modes.append(QJsonObject{{"width",w},{"height",h}});
        }
    }
    send({{"displayId", 1}, {"width", int(original.dmPelsWidth)}, {"height", int(original.dmPelsHeight)}, {"scale", 1}, {"virtual", privateVirtual}, {"displayModes",privateVirtual ? QJsonArray() : modes}});
    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.size() > 4096) break;
        const auto request = QJsonDocument::fromJson(QByteArray::fromStdString(line)).object();
        const int seq = request["seq"].toInt();
        QJsonObject response{{"seq", seq}, {"scale", 1}};
        QString error;
        bool fatalTopologyError=false;
        const int width = request["width"].toInt(), height = request["height"].toInt();
        const int scale = request["scale"].toInt(1),policy=request["displayPolicy"].toInt();
        if (!seq) error = "Missing request sequence";
        else if (!request["session"].toBool()) {
            if (!restore()) error = "Windows rejected restoration; recovery record retained";
        } else if (request["displayPolicy"].toInt() < 0 || request["displayPolicy"].toInt() > 2 || (!privateVirtual && request["displayPolicy"].toInt() != 0)) {
            error = "The selected display policy requires the owned virtual display";
        } else if (width < 640 || width > 7680 || height < 360 || height > 4320 || width % 4 || height % 4 || (scale!=1&&scale!=2)) {
            error = "Invalid display size";
        } else {
            // Mirror shares the physical workspace. Leave its DPI untouched and
            // retain the existing 1x downgrade; only independent VDD sessions
            // (exclusive/extend) own system scaling.
            if(privateVirtual&&policy==0&&dpiSession&&!restore()) {send({{"seq",seq},{"error","Cannot restore virtual display scaling before mirroring"}});break;}
            if(privateVirtual&&policy!=0&&!dpiSession) {
                const auto code=recovery.command(deskport::display_dpi::CaptureDpi);
                if(code) {send({{"seq",seq},{"error",QString("Cannot snapshot the owned virtual display DPI (error %1); no system scaling was changed").arg(code)}});break;}
                dpiSession=true;
            }
            DEVMODEW target{}; bool found = false;
            for (DWORD index = 0; ; ++index) {
                target = {}; target.dmSize = sizeof(target);
                if (!EnumDisplaySettingsExW(reinterpret_cast<LPCWSTR>(output.utf16()), index, &target, 0)) break;
                if (int(target.dmPelsWidth) == width && int(target.dmPelsHeight) == height && target.dmBitsPerPel == original.dmBitsPerPel) {
                    found = true; break;
                }
            }
            if (!found && privateVirtual) {
                // The signed driver reads its mode list when its owned adapter
                // starts. The independent guardian validates and performs that
                // transition; it remains responsible for physical recovery.
                if(ownedAdapterHardware(ownedInstance).compare(owned,Qt::CaseInsensitive)!=0) {send({{"seq",seq},{"error","The owned virtual adapter became ambiguous"}});break;}
                if(!restore(false)) {send({{"seq",seq},{"error","Cannot restore before display recreation"}});break;}
                QFile::remove(QFileInfo(path).absolutePath()+"/windows-capture-output");
                if(!recovery.resize(unsigned(width),unsigned(height))) {
                    send({{"seq",seq},{"error","Cannot prepare the requested virtual display mode"}});break;
                }
                output.clear();
                DEVMODEW baseline{};
                for(int attempt=0;attempt<50;++attempt) {
                    output.clear();
                    DISPLAY_DEVICEW device{};device.cb=sizeof(device);
                    QCoreApplication::processEvents();
                    for(DWORD i=0;EnumDisplayDevicesW(nullptr,i,&device,0);++i) {
                        if(QString::fromWCharArray(device.DeviceID).compare(owned,Qt::CaseInsensitive)==0) {
                            DEVMODEW ready{};ready.dmSize=sizeof(ready);
                            output=QString::fromWCharArray(device.DeviceName);
                        }
                        device={};device.cb=sizeof(device);
                    }
                    if(!output.isEmpty()&&usableMode(reinterpret_cast<LPCWSTR>(output.utf16()),baseline,DWORD(width),DWORD(height)))break;
                    std::cerr<<"Waiting for recreated display mode: attempt="<<attempt
                             <<" width="<<baseline.dmPelsWidth<<" height="<<baseline.dmPelsHeight
                             <<" bpp="<<baseline.dmBitsPerPel<<std::endl;
                    Sleep(100);
                }
                if(output.isEmpty()||!baseline.dmPelsWidth||!baseline.dmPelsHeight) {send({{"seq",seq},{"error","The recreated virtual display has no available mode"}});break;}
                baseline.dmPosition=original.dmPosition;
                baseline.dmFields|=DM_POSITION;
                bool positioned=false;
                for(int attempt=0;attempt<30&&!positioned;++attempt) {
                    QCoreApplication::processEvents();
                    positioned=applyMode(baseline);
                    if(!positioned)Sleep(100);
                }
                if(!positioned||!idleTopology.read()) {send({{"seq",seq},{"error","Cannot position the recreated virtual display"}});break;}
                original=baseline;
                if(!writeState(false)){send({{"seq",seq},{"error","Cannot publish the recreated display"}});break;}
                for(DWORD i=0;;++i) {
                    target={};target.dmSize=sizeof(target);
                    if(!EnumDisplaySettingsExW(reinterpret_cast<LPCWSTR>(output.utf16()),i,&target,0))break;
                    if(int(target.dmPelsWidth)==width && int(target.dmPelsHeight)==height && target.dmBitsPerPel==original.dmBitsPerPel){found=true;break;}
                }
                if(!found){send({{"seq",seq},{"error","The driver did not expose the requested display mode"}});break;}
            }
            if (!found) {
                target = original;
                target.dmPelsWidth = DWORD(width); target.dmPelsHeight = DWORD(height);
                target.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
            }
            if (!privateVirtual && ChangeDisplaySettingsExW(reinterpret_cast<LPCWSTR>(output.utf16()), &target, nullptr, CDS_TEST, nullptr) != DISP_CHANGE_SUCCESSFUL)
                error = "Windows rejected the requested display mode";
            else if (!writeState(true)) error = "Cannot persist display recovery state";
            else {
                changed = true;
                target.dmPosition=original.dmPosition;
                target.dmFields|=DM_POSITION;
                policyChanged=privateVirtual;
                if (!applyPolicy(target,request["displayPolicy"].toInt())) {
                    error = "Display mode application failed; ending the display lease to restore the desktop";
                    fatalTopologyError=true;
                }
                else if(privateVirtual&&policy!=0) {
                    DWORD percentage=0;int appliedScale=scale;auto code=recovery.command(deskport::display_dpi::SetDpi,0,0,DWORD(scale),&percentage);
                    if(code==ERROR_NOT_SUPPORTED&&scale==2) {
                        // A small native Windows desktop may expose only 100%
                        // through 175%. Preserve a usable session, acknowledge
                        // the verified 1x result and surface the limitation.
                        appliedScale=1;code=recovery.command(deskport::display_dpi::SetDpi,0,0,1,&percentage);
                        if(!code)response["dpiLimited"]=true;
                    }
                    if(code) {error=QString("Cannot apply and verify owned virtual display DPI (error %1); ending the display lease").arg(code);fatalTopologyError=true;}
                    else {response["scale"]=appliedScale;response["dpiPercent"]=int(percentage);}
                }
            }
        }
        DEVMODEW actual{};actual.dmSize=sizeof(actual);
        const bool readable=captureOutput.isEmpty()?current(actual):EnumDisplaySettingsExW(reinterpret_cast<LPCWSTR>(captureOutput.utf16()),ENUM_CURRENT_SETTINGS,&actual,0);
        if (readable) { response["width"] = int(actual.dmPelsWidth); response["height"] = int(actual.dmPelsHeight); }
        else if (error.isEmpty()) error = "Cannot verify the resulting display mode";
        if (!error.isEmpty()) response["error"] = error;
        send(response);
        if(fatalTopologyError)break;
    }
    if (!restore()) { std::cerr << "Display restoration failed; recovery record retained" << std::endl; return 2; }
    if (!recovery.finish()) return 3;
    CloseHandle(lease);
    return 0;
}
