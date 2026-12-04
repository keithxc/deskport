// SPDX-License-Identifier: GPL-3.0-or-later
// CCD topology preservation and display policy application for Windows sessions.
#pragma once

#include <QString>
#include <windows.h>
#include <algorithm>
#include <iostream>
#include <vector>

namespace deskport::display_topology {

inline bool currentMode(const QString& output, DEVMODEW& mode) {
    mode = {};
    mode.dmSize = sizeof(mode);
    return EnumDisplaySettingsExW(reinterpret_cast<LPCWSTR>(output.utf16()), ENUM_CURRENT_SETTINGS, &mode, 0);
}

// GDI mode changes may reload unrelated registry modes. Preserve the full
// active CCD mode set and reapply it without saving any display defaults.
struct ActiveTopology {
    std::vector<DISPLAYCONFIG_PATH_INFO> paths;
    std::vector<DISPLAYCONFIG_MODE_INFO> modes;
    bool read() {
        for (int attempt=0; attempt<5; ++attempt) {
            UINT32 np=0,nm=0;
            if(GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS|QDC_VIRTUAL_MODE_AWARE,&np,&nm)||np>64||nm>512)return false;
            paths.resize(np);modes.resize(nm);
            const auto rc=QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS|QDC_VIRTUAL_MODE_AWARE,&np,paths.data(),&nm,modes.data(),nullptr);
            if(rc==ERROR_INSUFFICIENT_BUFFER)continue;
            if(rc)return false;
            paths.resize(np);modes.resize(nm);return true;
        }
        return false;
    }
};

struct TopologyContext {
    QString& output;
    QString& captureOutput;
    const DEVMODEW& original;
    bool privateVirtual;
    bool headlessVirtual;
    const ActiveTopology& sessionTopology;
    const ActiveTopology& idleTopology;
};

// Diagnostics for rejected configurations: one line per path and mode.
inline void dumpTopology(const char* tag, const ActiveTopology& t) {
    std::cerr<<"Display topology "<<tag<<": "<<t.paths.size()<<" paths, "<<t.modes.size()<<" modes"<<std::endl;
    for(size_t i=0;i<t.paths.size();++i) {
        const auto& p=t.paths[i];
        const bool virt=p.flags&DISPLAYCONFIG_PATH_SUPPORT_VIRTUAL_MODE;
        std::cerr<<"  path "<<i<<" flags=0x"<<std::hex<<p.flags<<std::dec<<" src="<<p.sourceInfo.adapterId.LowPart<<":"<<p.sourceInfo.id
                 <<" tgt="<<p.targetInfo.adapterId.LowPart<<":"<<p.targetInfo.id<<" rot="<<p.targetInfo.rotation<<" scale="<<p.targetInfo.scaling
                 <<" avail="<<p.targetInfo.targetAvailable;
        if(virt) std::cerr<<" srcMode="<<p.sourceInfo.sourceModeInfoIdx<<" clone="<<p.sourceInfo.cloneGroupId
                          <<" tgtMode="<<p.targetInfo.targetModeInfoIdx<<" desktop="<<p.targetInfo.desktopModeInfoIdx;
        else std::cerr<<" srcMode="<<p.sourceInfo.modeInfoIdx<<" tgtMode="<<p.targetInfo.modeInfoIdx;
        std::cerr<<std::endl;
    }
    for(size_t i=0;i<t.modes.size();++i) {
        const auto& m=t.modes[i];
        std::cerr<<"  mode "<<i<<" type="<<m.infoType<<" id="<<m.id<<" adapter="<<m.adapterId.LowPart;
        if(m.infoType==DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE)
            std::cerr<<" source "<<m.sourceMode.width<<"x"<<m.sourceMode.height<<" at "<<m.sourceMode.position.x<<","<<m.sourceMode.position.y;
        else if(m.infoType==DISPLAYCONFIG_MODE_INFO_TYPE_TARGET)
            std::cerr<<" target active "<<m.targetMode.targetVideoSignalInfo.activeSize.cx<<"x"<<m.targetMode.targetVideoSignalInfo.activeSize.cy;
        std::cerr<<std::endl;
    }
}

inline bool preservesPhysicalSources(const ActiveTopology& before, const ActiveTopology& after) {
    const auto sameAdapter=[](LUID a,LUID b){return a.LowPart==b.LowPart&&a.HighPart==b.HighPart;};
    for(const auto& old:before.modes) {
        if(old.infoType!=DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE)continue;
        const auto mode=std::find_if(after.modes.begin(),after.modes.end(),[&](const DISPLAYCONFIG_MODE_INFO& m){return m.infoType==old.infoType&&m.id==old.id&&sameAdapter(m.adapterId,old.adapterId);});
        if(mode==after.modes.end())return false;
        const auto& a=old.sourceMode;const auto& b=mode->sourceMode;
        if(a.width!=b.width||a.height!=b.height||a.position.x!=b.position.x||a.position.y!=b.position.y||a.pixelFormat!=b.pixelFormat)return false;
    }
    for(const auto& old:before.paths) {
        const auto path=std::find_if(after.paths.begin(),after.paths.end(),[&](const DISPLAYCONFIG_PATH_INFO& p){return sameAdapter(p.sourceInfo.adapterId,old.sourceInfo.adapterId)&&p.sourceInfo.id==old.sourceInfo.id&&sameAdapter(p.targetInfo.adapterId,old.targetInfo.adapterId)&&p.targetInfo.id==old.targetInfo.id;});
        if(path==after.paths.end())return false;
        const auto& a=old.targetInfo;const auto& b=path->targetInfo;
        if(a.rotation!=b.rotation||a.scaling!=b.scaling||a.refreshRate.Numerator!=b.refreshRate.Numerator||a.refreshRate.Denominator!=b.refreshRate.Denominator||a.scanLineOrdering!=b.scanLineOrdering)return false;
    }
    return true;
}

// Remove one adapter's paths and modes from a topology, remapping indices.
inline void dropAdapter(ActiveTopology& t, LUID adapter) {
    const auto same=[&](LUID a){return a.LowPart==adapter.LowPart&&a.HighPart==adapter.HighPart;};
    std::vector<UINT32> remap(t.modes.size(),UINT32(-1));
    std::vector<DISPLAYCONFIG_MODE_INFO> modes;
    for(size_t i=0;i<t.modes.size();++i)
        if(!same(t.modes[i].adapterId)){remap[i]=UINT32(modes.size());modes.push_back(t.modes[i]);}
    const auto map=[&](UINT32 index, UINT32 invalid)->UINT32{return index<remap.size()&&remap[index]!=UINT32(-1)?remap[index]:invalid;};
    std::vector<DISPLAYCONFIG_PATH_INFO> paths;
    for(auto path:t.paths) {
        if(same(path.sourceInfo.adapterId)||same(path.targetInfo.adapterId))continue;
        if(path.flags&DISPLAYCONFIG_PATH_SUPPORT_VIRTUAL_MODE) {
            path.sourceInfo.sourceModeInfoIdx=map(path.sourceInfo.sourceModeInfoIdx,DISPLAYCONFIG_PATH_SOURCE_MODE_IDX_INVALID);
            path.targetInfo.targetModeInfoIdx=map(path.targetInfo.targetModeInfoIdx,DISPLAYCONFIG_PATH_TARGET_MODE_IDX_INVALID);
            path.targetInfo.desktopModeInfoIdx=map(path.targetInfo.desktopModeInfoIdx,DISPLAYCONFIG_PATH_DESKTOP_IMAGE_IDX_INVALID);
        } else {
            path.sourceInfo.modeInfoIdx=map(path.sourceInfo.modeInfoIdx,DISPLAYCONFIG_PATH_MODE_IDX_INVALID);
            path.targetInfo.modeInfoIdx=map(path.targetInfo.modeInfoIdx,DISPLAYCONFIG_PATH_MODE_IDX_INVALID);
        }
        paths.push_back(path);
    }
    t.paths=std::move(paths);t.modes=std::move(modes);
}

// The complete pre-sharing physical topology plus the owned output's path and
// modes from the live topology, placed at the requested position.
inline bool rebuildWithOwned(const ActiveTopology& before, const ActiveTopology& live, const QString& output, const DEVMODEW& target, ActiveTopology& out) {
    out=before;
    for(const auto& path:live.paths) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME name{};
        name.header.type=DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        name.header.size=sizeof(name);name.header.adapterId=path.sourceInfo.adapterId;name.header.id=path.sourceInfo.id;
        if(DisplayConfigGetDeviceInfo(&name.header))return false;
        if(output.compare(QString::fromWCharArray(name.viewGdiDeviceName),Qt::CaseInsensitive))continue;
        auto owned=path;
        const bool virt=owned.flags&DISPLAYCONFIG_PATH_SUPPORT_VIRTUAL_MODE;
        const auto copy=[&](UINT32 index, UINT32 invalid)->UINT32 {
            if(index==invalid||index>=live.modes.size())return invalid;
            out.modes.push_back(live.modes[index]);return UINT32(out.modes.size()-1);
        };
        UINT32 source;
        if(virt) {
            owned.sourceInfo.sourceModeInfoIdx=source=copy(path.sourceInfo.sourceModeInfoIdx,DISPLAYCONFIG_PATH_SOURCE_MODE_IDX_INVALID);
            owned.targetInfo.targetModeInfoIdx=copy(path.targetInfo.targetModeInfoIdx,DISPLAYCONFIG_PATH_TARGET_MODE_IDX_INVALID);
            owned.targetInfo.desktopModeInfoIdx=DISPLAYCONFIG_PATH_DESKTOP_IMAGE_IDX_INVALID;
        } else {
            owned.sourceInfo.modeInfoIdx=source=copy(path.sourceInfo.modeInfoIdx,DISPLAYCONFIG_PATH_MODE_IDX_INVALID);
            owned.targetInfo.modeInfoIdx=copy(path.targetInfo.modeInfoIdx,DISPLAYCONFIG_PATH_MODE_IDX_INVALID);
        }
        if(source>=out.modes.size()||out.modes[source].infoType!=DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE)return false;
        auto& mode=out.modes[source].sourceMode;
        mode.position=target.dmPosition;mode.width=target.dmPelsWidth;mode.height=target.dmPelsHeight;
        out.paths.push_back(owned);
        return true;
    }
    return false;
}

inline bool applyMode(const TopologyContext& ctx, DEVMODEW target) {
    if(!ctx.privateVirtual)return ChangeDisplaySettingsExW(reinterpret_cast<LPCWSTR>(ctx.output.utf16()),&target,nullptr,0,nullptr)==DISP_CHANGE_SUCCESSFUL;
    ActiveTopology after;
    const auto& before=ctx.sessionTopology;
    if(before.paths.empty()&&!ctx.headlessVirtual)return false;
    const auto changeResult=ChangeDisplaySettingsExW(reinterpret_cast<LPCWSTR>(ctx.output.utf16()),&target,nullptr,0,nullptr);
    if(changeResult!=DISP_CHANGE_SUCCESSFUL) {
        // When Windows' saved layout for this display combination leaves the
        // owned output detached, a dynamic change cannot attach it. Attaching
        // needs the registry mode followed by a single global apply.
        const auto staged=ChangeDisplaySettingsExW(reinterpret_cast<LPCWSTR>(ctx.output.utf16()),&target,nullptr,CDS_UPDATEREGISTRY|CDS_NORESET,nullptr);
        const auto attached=staged==DISP_CHANGE_SUCCESSFUL?ChangeDisplaySettingsExW(nullptr,nullptr,nullptr,0,nullptr):staged;
        std::cerr<<"GDI display change rejected ("<<changeResult<<"); attaching the owned output: "<<attached<<std::endl;
    }
    // An enabled indirect display can reject its initial GDI positioning even
    // though CCD exposes a valid active path. Re-query after either result and
    // let the topology-preserving CCD update below place the owned output.
    if(!after.read())return false;
    // Most drivers preserve the existing outputs themselves. Re-submitting
    // their complete CCD configuration is unnecessary and can be rejected by
    // physical GPUs while the display is locked or powered down. Only repair
    // the baseline or position the owned output when GDI did not establish it.
    if(preservesPhysicalSources(before,after)) {
        DEVMODEW actual{};
        if(currentMode(ctx.output,actual)&&actual.dmPelsWidth==target.dmPelsWidth&&actual.dmPelsHeight==target.dmPelsHeight&&
           actual.dmPosition.x==target.dmPosition.x&&actual.dmPosition.y==target.dmPosition.y)return true;
    }
    auto sameAdapter=[](LUID a,LUID b){return a.LowPart==b.LowPart&&a.HighPart==b.HighPart;};
    bool found=false;
    // Any mismatch with the pre-sharing topology (a retired panel, a split
    // duplicate group) is resolved by the full rebuild below, not by failing.
    const char* mismatch=nullptr;
    for(auto& path:after.paths) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME name{};
        name.header.type=DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        name.header.size=sizeof(name);name.header.adapterId=path.sourceInfo.adapterId;name.header.id=path.sourceInfo.id;
        if(DisplayConfigGetDeviceInfo(&name.header)){mismatch="source name";break;}
        const bool owned=ctx.output.compare(QString::fromWCharArray(name.viewGdiDeviceName),Qt::CaseInsensitive)==0;
        if(owned) {
            const auto index=(path.flags&DISPLAYCONFIG_PATH_SUPPORT_VIRTUAL_MODE)?path.sourceInfo.sourceModeInfoIdx:path.sourceInfo.modeInfoIdx;
            if(index>=after.modes.size()||after.modes[index].infoType!=DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE){mismatch="owned source mode";break;}
            auto& source=after.modes[index].sourceMode;
            source.position=target.dmPosition;source.width=target.dmPelsWidth;source.height=target.dmPelsHeight;
            // The queried desktop-image rectangle describes the old source
            // geometry. Let CCD derive it again after moving/resizing our VDD;
            // retaining it can make SetDisplayConfig reject the path with 87.
            if(path.flags&DISPLAYCONFIG_PATH_SUPPORT_VIRTUAL_MODE)
                path.targetInfo.desktopModeInfoIdx=DISPLAYCONFIG_PATH_DESKTOP_IMAGE_IDX_INVALID;
            found=true;
        } else {
            const auto oldPath=std::find_if(before.paths.begin(),before.paths.end(),[&](const DISPLAYCONFIG_PATH_INFO& p){return sameAdapter(p.sourceInfo.adapterId,path.sourceInfo.adapterId)&&p.sourceInfo.id==path.sourceInfo.id&&sameAdapter(p.targetInfo.adapterId,path.targetInfo.adapterId)&&p.targetInfo.id==path.targetInfo.id;});
            if(oldPath==before.paths.end()){mismatch="physical path changed";break;}
            path.targetInfo.rotation=oldPath->targetInfo.rotation;
            path.targetInfo.scaling=oldPath->targetInfo.scaling;
            path.targetInfo.refreshRate=oldPath->targetInfo.refreshRate;
            path.targetInfo.scanLineOrdering=oldPath->targetInfo.scanLineOrdering;
            // Copy mode payloads by stable adapter/type/id, retaining the new
            // array indices referenced by the queried paths.
            for(auto& mode:after.modes) {
                if(!sameAdapter(mode.adapterId,path.sourceInfo.adapterId)&&!sameAdapter(mode.adapterId,path.targetInfo.adapterId))continue;
                auto old=std::find_if(before.modes.begin(),before.modes.end(),[&](const DISPLAYCONFIG_MODE_INFO& m){return sameAdapter(m.adapterId,mode.adapterId)&&m.id==mode.id&&m.infoType==mode.infoType;});
                if(old!=before.modes.end())mode=*old;
            }
        }
    }
    if(!found&&!mismatch)mismatch="owned output missing";
    // Every physical source of the pre-sharing topology must still be present.
    if(!mismatch&&after.paths.size()<before.paths.size()+1)mismatch="physical path retired";
    const auto flags=SDC_USE_SUPPLIED_DISPLAY_CONFIG|SDC_VIRTUAL_MODE_AWARE|SDC_ALLOW_CHANGES;
    LONG rc=ERROR_INVALID_PARAMETER;
    if(mismatch)std::cerr<<"Live topology differs from the pre-sharing layout ("<<mismatch<<")"<<std::endl;
    else {
        rc=SetDisplayConfig(UINT32(after.paths.size()),after.paths.data(),UINT32(after.modes.size()),after.modes.data(),SDC_VALIDATE|flags);
        if(!rc)rc=SetDisplayConfig(UINT32(after.paths.size()),after.paths.data(),UINT32(after.modes.size()),after.modes.data(),SDC_APPLY|flags);
    }
    if(rc) {
        if(!mismatch){std::cerr<<"Preserving display topology failed: "<<rc<<std::endl;dumpTopology("submitted",after);}
        dumpTopology("before",before);
        // Windows can retire a physical path when the indirect display
        // arrives, e.g. a built-in panel beside an external monitor, and pick
        // its own defaults for the rest. Patching only the surviving paths then
        // leaves no source at the origin (87). Rebuild from the complete
        // pre-sharing topology and append the owned path at its target place.
        ActiveTopology desired;
        if(!rebuildWithOwned(before,after,ctx.output,target,desired))return false;
        dumpTopology("rebuilt",desired);
        rc=SetDisplayConfig(UINT32(desired.paths.size()),desired.paths.data(),UINT32(desired.modes.size()),desired.modes.data(),SDC_VALIDATE|flags);
        if(!rc)rc=SetDisplayConfig(UINT32(desired.paths.size()),desired.paths.data(),UINT32(desired.modes.size()),desired.modes.data(),SDC_APPLY|flags);
        std::cerr<<"Pre-sharing topology with owned output: "<<rc<<std::endl;
        if(rc)return false;
    }
    ActiveTopology verified;
    if(!verified.read())return false;
    DEVMODEW actual{};
    const bool physical=preservesPhysicalSources(before,verified),readable=currentMode(ctx.output,actual);
    if(physical && readable &&
        actual.dmPelsWidth==target.dmPelsWidth && actual.dmPelsHeight==target.dmPelsHeight &&
        actual.dmPosition.x==target.dmPosition.x && actual.dmPosition.y==target.dmPosition.y)return true;
    std::cerr<<"Owned output verification failed: physical="<<physical<<" readable="<<readable
             <<" requested="<<target.dmPelsWidth<<"x"<<target.dmPelsHeight<<"@"<<target.dmPosition.x<<","<<target.dmPosition.y
             <<" actual="<<actual.dmPelsWidth<<"x"<<actual.dmPelsHeight<<"@"<<actual.dmPosition.x<<","<<actual.dmPosition.y<<std::endl;
    dumpTopology("verified",verified);
    return false;
}

// Build every policy from the immutable sharing baseline, never from the
// previous session's clone/exclusive topology. The elevated guardian retains
// the pre-sharing snapshot independently for crashes and final release.
template <typename WriteStateFn>
inline bool applyPolicy(const TopologyContext& ctx, DEVMODEW target, int policy, WriteStateFn writeState) {
    if (!ctx.privateVirtual) return policy == 0 && applyMode(ctx, target);
    ctx.captureOutput.clear();
    ActiveTopology desired = ctx.idleTopology;
    size_t ownedIndex = desired.paths.size();
    for (size_t i=0; i<desired.paths.size(); ++i) {
        const auto& p=desired.paths[i];
        DISPLAYCONFIG_SOURCE_DEVICE_NAME name{};
        name.header.type=DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        name.header.size=sizeof(name);name.header.adapterId=p.sourceInfo.adapterId;name.header.id=p.sourceInfo.id;
        if (DisplayConfigGetDeviceInfo(&name.header)) return false;
        if (ctx.output.compare(QString::fromWCharArray(name.viewGdiDeviceName),Qt::CaseInsensitive)==0) ownedIndex=i;
    }
    if (ownedIndex==desired.paths.size()) return false;
    auto sourceIndex=[](const DISPLAYCONFIG_PATH_INFO& p) -> UINT32 {
        return (p.flags&DISPLAYCONFIG_PATH_SUPPORT_VIRTUAL_MODE) ? p.sourceInfo.sourceModeInfoIdx : p.sourceInfo.modeInfoIdx;
    };
    const auto ownedMode=sourceIndex(desired.paths[ownedIndex]);
    if (ownedMode>=desired.modes.size()) return false;
    auto& ownedSource=desired.modes[ownedMode].sourceMode;
    ownedSource.width=target.dmPelsWidth;ownedSource.height=target.dmPelsHeight;
    ownedSource.position=policy==2 ? ctx.original.dmPosition : POINTL{0,0};
    for (size_t i=0; i<desired.paths.size(); ++i) {
        auto& p=desired.paths[i];
        if (i!=ownedIndex && policy!=0) continue;
        const auto index=sourceIndex(p);
        if(index>=desired.modes.size())return false;
        if(policy==0) {
            // Virtual clone paths share source geometry across adapters.
            // Never silently substitute extension if a driver cannot clone.
            if(!(p.flags&DISPLAYCONFIG_PATH_SUPPORT_VIRTUAL_MODE))return false;
            desired.modes[index].sourceMode=ownedSource;
            p.sourceInfo.cloneGroupId=DISPLAYCONFIG_PATH_CLONE_GROUP_INVALID;
            p.targetInfo.rotation=DISPLAYCONFIG_ROTATION_IDENTITY;
            p.targetInfo.targetModeInfoIdx=DISPLAYCONFIG_PATH_TARGET_MODE_IDX_INVALID;
        }
        if(p.flags&DISPLAYCONFIG_PATH_SUPPORT_VIRTUAL_MODE) {
            p.targetInfo.desktopModeInfoIdx=DISPLAYCONFIG_PATH_DESKTOP_IMAGE_IDX_INVALID;
            // Retain the supported signal mode; vary the virtual desktop source.
        } else p.targetInfo.modeInfoIdx=DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
    }
    if(policy==1) {
        const auto ownedPath=desired.paths[ownedIndex];
        desired.paths.assign(1,ownedPath);
    }
    const auto flags=SDC_USE_SUPPLIED_DISPLAY_CONFIG|SDC_VIRTUAL_MODE_AWARE|SDC_ALLOW_CHANGES;
    auto rc=SetDisplayConfig(UINT32(desired.paths.size()),desired.paths.data(),UINT32(desired.modes.size()),desired.modes.data(),SDC_VALIDATE|flags);
    if(!rc)rc=SetDisplayConfig(UINT32(desired.paths.size()),desired.paths.data(),UINT32(desired.modes.size()),desired.modes.data(),SDC_APPLY|flags);
    if(rc){std::cerr<<"Display policy "<<policy<<" failed: "<<rc<<std::endl;return false;}
    ActiveTopology verified;
    DEVMODEW actual{};
    if(!verified.read())return false;
    const auto ownedTarget=ctx.idleTopology.paths[ownedIndex].targetInfo;
    for(const auto& p:verified.paths) {
        if(p.targetInfo.id!=ownedTarget.id||p.targetInfo.adapterId.LowPart!=ownedTarget.adapterId.LowPart||p.targetInfo.adapterId.HighPart!=ownedTarget.adapterId.HighPart)continue;
        DISPLAYCONFIG_SOURCE_DEVICE_NAME name{};name.header.type=DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;name.header.size=sizeof(name);name.header.adapterId=p.sourceInfo.adapterId;name.header.id=p.sourceInfo.id;
        if(!DisplayConfigGetDeviceInfo(&name.header)){ctx.output=QString::fromWCharArray(name.viewGdiDeviceName);std::cerr<<"Capture output after policy: "<<ctx.output.toStdString()<<std::endl;}
    }
    if(policy==0) {
        for(const auto& p:verified.paths) {
            DISPLAYCONFIG_SOURCE_DEVICE_NAME name{};name.header.type=DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;name.header.size=sizeof(name);name.header.adapterId=p.sourceInfo.adapterId;name.header.id=p.sourceInfo.id;
            if(DisplayConfigGetDeviceInfo(&name.header))continue;
            DEVMODEW mode{};mode.dmSize=sizeof(mode);
            if(EnumDisplaySettingsExW(name.viewGdiDeviceName,ENUM_CURRENT_SETTINGS,&mode,0)) {ctx.captureOutput=QString::fromWCharArray(name.viewGdiDeviceName);break;}
        }
    }
    actual.dmSize=sizeof(actual);
    const bool haveCurrent=ctx.captureOutput.isEmpty()?currentMode(ctx.output,actual):EnumDisplaySettingsExW(reinterpret_cast<LPCWSTR>(ctx.captureOutput.utf16()),ENUM_CURRENT_SETTINGS,&actual,0);
    std::cerr<<"Policy verification "<<policy<<" output="<<ctx.output.toStdString()<<" readable="<<haveCurrent<<" requested="<<target.dmPelsWidth<<"x"<<target.dmPelsHeight<<" actual="<<actual.dmPelsWidth<<"x"<<actual.dmPelsHeight<<" paths="<<verified.paths.size()<<std::endl;
    for(const auto& p:verified.paths) {
        const auto n=sourceIndex(p);
        if(n<verified.modes.size())std::cerr<<"source "<<p.sourceInfo.id<<" flags="<<p.flags<<" size="<<verified.modes[n].sourceMode.width<<"x"<<verified.modes[n].sourceMode.height<<" pos="<<verified.modes[n].sourceMode.position.x<<","<<verified.modes[n].sourceMode.position.y<<std::endl;
    }
    if(!haveCurrent||actual.dmPelsWidth!=target.dmPelsWidth||actual.dmPelsHeight!=target.dmPelsHeight)return false;
    if(policy==2)return preservesPhysicalSources(ctx.sessionTopology,verified)&&actual.dmPosition.x==ctx.original.dmPosition.x&&actual.dmPosition.y==ctx.original.dmPosition.y&&writeState(true);
    if(actual.dmPosition.x||actual.dmPosition.y)return false;
    if(policy==1)return verified.paths.size()==1&&writeState(true);
    if(verified.paths.size()!=ctx.idleTopology.paths.size())return false;
    for(const auto& p:verified.paths) {
        const auto index=sourceIndex(p);
        if(index>=verified.modes.size())return false;
        const auto& m=verified.modes[index].sourceMode;
        const bool rotated=p.targetInfo.rotation==DISPLAYCONFIG_ROTATION_ROTATE90||p.targetInfo.rotation==DISPLAYCONFIG_ROTATION_ROTATE270;
        if(m.position.x||m.position.y||
           !((m.width==target.dmPelsWidth&&m.height==target.dmPelsHeight)||
             (rotated&&m.height==target.dmPelsWidth&&m.width==target.dmPelsHeight)))return false;
    }
    return writeState(true);
}

}  // namespace deskport::display_topology
