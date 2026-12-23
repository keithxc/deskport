// Link against the real desktop objects, with an isolated application identity.
#include "backend/computermanager.h"
#include "backend/hostliststate.h"
#include "backend/hostalias.h"
#include "gui/computermodel.h"
#include <QApplication>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QFile>
#include <QProcess>
#include <cstdio>
#include <cstdlib>
static void check(bool value, const char* message) {
    if (!value) { std::fprintf(stderr,"FAIL: %s\n",message); std::exit(1); }
}
int main(int argc,char** argv) {
    QApplication app(argc,argv);
    QCoreApplication::setOrganizationName("DeskPortRemovalTest");
    QCoreApplication::setApplicationName("ProductionManager");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    if (argc != 3) {
        QTemporaryDir dir;
        for (const auto action : {"remove","restart","readd"})
            check(QProcess::execute(QCoreApplication::applicationFilePath(),{action,dir.path()})==0,action);
        QTemporaryDir addressDir;
        for (const auto action : {"addresses","addresses-restart"})
            check(QProcess::execute(QCoreApplication::applicationFilePath(),{action,addressDir.path()})==0,action);
        std::puts("PASS: real manager and two models; offline removal, stale callbacks, settings cleanup, restart/rebind and ordered fallback addresses");
        return 0;
    }
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,argv[2]);
    QSettings::setPath(QSettings::IniFormat,QSettings::SystemScope,argv[2]);
    auto prefs=StreamingPreferences::get(); prefs->enableMdns=false;
    QFile cert(qEnvironmentVariable("TEST_CERT_A")); check(cert.open(QIODevice::ReadOnly),"test certificate");
    QVariantMap peer{{"hostId","fixture-device"},{"name","Offline fixture"},{"address","192.0.2.1"},{"hostPort",48989},{"hostCert",QString::fromUtf8(cert.readAll())}};
    ComputerManager manager(prefs);
    ComputerModel first,second; first.initialize(&manager); second.initialize(&manager);
    const QString action=argv[1];
    // Configured endpoints keep their order ahead of discovered ones and persist.
    auto expectOrder=[&](const char* message) {
        check(manager.getComputers().size()==1,"addressed host present");
        const auto addresses=manager.getComputers().first()->uniqueAddresses();
        check(addresses.size()>=3 && addresses[0]==NvAddress("192.0.2.1",48989) &&
              addresses[1]==NvAddress("198.51.100.7",48989) && addresses[2]==NvAddress("desktop.example",48989),message);
    };
    if(action=="addresses") {
        auto listed=peer; listed["addresses"]=QVariantList{"192.0.2.1","198.51.100.7","bad host","desktop.example","198.51.100.7"};
        check(manager.addBoundHost(listed,true),"seed host with fallback addresses");
        expectOrder("configured addresses tried first, in order, without duplicates or invalid names");
        auto single=peer; single["address"]="192.0.2.1";
        check(manager.addBoundHost(single),"edit back to one address");
        check(manager.getComputers().first()->alternateAddresses.isEmpty(),"removed fallbacks are forgotten");
        check(manager.addBoundHost(listed),"restore fallback addresses");
        QThreadPool::globalInstance()->waitForDone();
        return 0;
    }
    if(action=="addresses-restart") {
        expectOrder("fallback addresses persist across restart");
        QThreadPool::globalInstance()->waitForDone();
        return 0;
    }
    if(action=="remove") {
        check(manager.addBoundHost(peer,true),"seed offline host");
        check(manager.getComputers().size()==1,"host imported");
        auto host=manager.getComputers().first();
        HostAlias::set("fixture-device","custom alias");
        auto device=prefs->forDevice("fixture-device"); device->fps=30; device->save(); delete device;
        // A viewer can retain an older registry snapshot while the shell removes
        // a device. It must not clear the tombstone or persist that snapshot,
        // and its session snapshot must probe only the shell-selected endpoint
        // rather than stalling on stale LAN/WAN/IPv6 addresses from QSettings.
        host->localAddress = NvAddress("100.64.0.9", 48989);
        host->remoteAddress = NvAddress("198.51.100.42", 48989);
        host->ipv6Address = NvAddress("2001:db8::9", 48989);
        ComputerManager viewer(prefs, true);
        check(viewer.addBoundHost(peer,false,true),"worker imports an in-memory binding before a settings flush");
        check(viewer.getComputers().size()==1,"worker snapshot loaded");
        {
            auto snapshotHost = viewer.getComputers().first();
            snapshotHost->localAddress = NvAddress("100.64.0.9", 48989);
            snapshotHost->remoteAddress = NvAddress("198.51.100.42", 48989);
            snapshotHost->ipv6Address = NvAddress("2001:db8::9", 48989);
            auto directPeer = peer;
            directPeer["address"] = "100.64.0.9";
            check(viewer.addBoundHost(directPeer, false, true), "worker refreshes existing host with shell-selected endpoint");
            const auto addrs = snapshotHost->uniqueAddresses();
            check(addrs.size() == 1 && addrs.first() == NvAddress("100.64.0.9", 48989),
                  "worker session snapshot clears stale local/remote/ipv6 endpoints");

            // Shell onlineSnapshot fast-path: verified HTTPS state and app list
            // transfer into the worker without requiring a fresh /serverinfo poll.
            host->state = NvComputer::CS_ONLINE;
            host->pairState = NvComputer::PS_PAIRED;
            host->activeAddress = NvAddress("100.64.0.9", 48989);
            host->activeHttpsPort = 48984;
            host->currentGameId = 0;
            host->appVersion = "7.1.431.-1";
            host->gfeVersion = "3.23.0.74";
            host->serverCodecModeSupport = 0x101;
            host->isSupportedServerVersion = true;
            host->deskportSessionSettingsVerified = true;
            host->deskportSessionSettings = true;
            NvApp desktop; desktop.id = 881448767; desktop.name = "Desktop";
            host->appList = {desktop};
            const auto snap = manager.sessionSnapshotForHost("fixture-device", "100.64.0.9", "Desktop");
            check(!snap.isEmpty(), "shell produces verified onlineSnapshot for online host");
            check(manager.sessionSnapshotForHost("fixture-device", "192.0.2.1", "Desktop").isEmpty(),
                  "shell omits onlineSnapshot when address does not match activeAddress");
            auto fastPeer = directPeer;
            fastPeer["onlineSnapshot"] = snap.toVariantMap();
            check(viewer.addBoundHost(fastPeer, false, true), "worker imports verified onlineSnapshot");
            check(snapshotHost->state == NvComputer::CS_ONLINE && snapshotHost->pairState == NvComputer::PS_PAIRED &&
                  snapshotHost->activeHttpsPort == 48984 && snapshotHost->deskportSessionSettingsVerified &&
                  snapshotHost->deskportSessionSettings && snapshotHost->appList.size() == 1 &&
                  snapshotHost->appList.first().name == "Desktop",
                  "worker onlineSnapshot seeds CS_ONLINE, PS_PAIRED, HTTPS port, capabilities, and appList");
        }
        manager.deleteHostById("fixture-device");
        check(!viewer.addBoundHost(peer,true),"viewer cannot write bindings or clear deletion tombstones");
        check(manager.getComputers().isEmpty(),"manager detached host synchronously");
        for(auto model:{&first,&second}) for(int i=0;i<model->rowCount({});++i)
            check(model->data(model->index(i),model->roleNames().key("hostId")).toString()!="fixture-device","every model detached retired host");
        QThreadPool::globalInstance()->waitForDone();
        check(QMetaObject::invokeMethod(&manager,"handleComputerStateChanged",Qt::DirectConnection,Q_ARG(NvComputer*,host)),"late callback delivered");
        check(manager.getComputers().isEmpty(),"late callback cannot resurrect freed host");
        check(HostAlias::get("fixture-device").isEmpty(),"alias deleted");
        QSettings settings;
        for(const auto& key:settings.allKeys()) check(!key.startsWith("devices/"),"device profile deleted");
        check(!manager.addBoundHost(peer),"background binding replay blocked immediately");
    } else {
        check(manager.getComputers().isEmpty(),"restart stays empty");
        check(!manager.addBoundHost(peer),"offline startup binding replay blocked");
        if(action=="readd") check(manager.addBoundHost(peer,true),"explicit new binding allowed");
    }
    QThreadPool::globalInstance()->waitForDone();
    return 0;
}
