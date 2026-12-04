#pragma once

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSize>
#include <QStandardPaths>
#include <QString>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <wayland-client.h>
#include "kde-output-device-v2.h"

struct KwinMode {
    QSize size;
    int refresh = 0;
    bool removed = false;
};

struct KwinOutput {
    std::function<void(KwinOutput*)> onRemoved;
    kde_output_device_v2* proxy = nullptr;
    QString name, uuid, replication;
    uint32_t priority = 0;
    bool enabled = false;
    int x = 0, y = 0, transform = 0;
    std::map<kde_output_device_mode_v2*, KwinMode> modes;
    kde_output_device_mode_v2* current = nullptr;
    double scale = 1;
    bool removed = false;
};

inline void kwinDestroyOutputs(std::map<uint64_t, std::unique_ptr<KwinOutput>>& outputs) {
    for (auto& pair : outputs) {
        for (auto& mode : pair.second->modes) wl_proxy_destroy(reinterpret_cast<wl_proxy*>(mode.first));
        if (!pair.second->proxy) continue;
        if (wl_proxy_get_version(reinterpret_cast<wl_proxy*>(pair.second->proxy)) >= KDE_OUTPUT_DEVICE_V2_RELEASE_SINCE_VERSION)
            kde_output_device_v2_release(pair.second->proxy);
        else wl_proxy_destroy(reinterpret_cast<wl_proxy*>(pair.second->proxy));
    }
    outputs.clear();
}

inline QJsonArray kwinLayoutSnapshot(const std::map<uint64_t, std::unique_ptr<KwinOutput>>& outputs, const KwinOutput* owned) {
    QJsonArray state;
    for (const auto& entry : outputs) {
        const auto& out = *entry.second;
        if (out.removed || &out == owned) continue;
        QJsonObject saved{{"uuid", out.uuid}, {"replication", out.replication},
            {"priority", double(out.priority)}, {"enabled", out.enabled},
            {"x", out.x}, {"y", out.y}, {"transform", out.transform}, {"scale", out.scale}};
        const auto mode = out.modes.find(out.current);
        if (mode != out.modes.end()) {
            saved["width"] = mode->second.size.width(); saved["height"] = mode->second.size.height();
            saved["refresh"] = mode->second.refresh;
        }
        state.append(saved);
    }
    return state;
}

inline void kwinRecordLayoutEvent(const QString& reason, int sessionPolicy, const QJsonArray& baseline,
                                  const QJsonArray& observed, const QString& outputName) {
    const QString directory = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/DeskPort";
    QDir().mkpath(directory);
    const QString path = directory + "/display-layout-events.jsonl";
    QFile file(path);
    if (file.size() > 1024 * 1024) { QFile::remove(path + ".previous"); QFile::rename(path, path + ".previous"); }
    QJsonObject event{{"time", QDateTime::currentDateTimeUtc().toString(Qt::ISODate)},
        {"reason", reason}, {"policy", sessionPolicy}, {"original", baseline}, {"observed", observed},
        {"workspace", outputName}};
    if (file.open(QIODevice::WriteOnly | QIODevice::Append)) {
        file.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
        file.write(QJsonDocument(event).toJson(QJsonDocument::Compact) + '\n');
    }
    fprintf(stderr, "DeskPort local layout: %s; original and observed layouts recorded\n", reason.toUtf8().constData());
}

inline int kwinModeEvent(const void*, void* target, uint32_t, const wl_message* message, wl_argument* args) {
    auto out = static_cast<KwinOutput*>(wl_proxy_get_user_data(static_cast<wl_proxy*>(target)));
    auto& mode = out->modes[static_cast<kde_output_device_mode_v2*>(target)];
    if (!strcmp(message->name, "size")) mode.size = QSize(args[0].i, args[1].i);
    else if (!strcmp(message->name, "refresh")) mode.refresh = args[0].i;
    else if (!strcmp(message->name, "removed")) mode.removed = true;
    return 0;
}

inline int kwinOutputEvent(const void*, void* target, uint32_t, const wl_message* message, wl_argument* args) {
    auto out = static_cast<KwinOutput*>(wl_proxy_get_user_data(static_cast<wl_proxy*>(target)));
    if (!strcmp(message->name, "name")) out->name = QString::fromUtf8(args[0].s);
    else if (!strcmp(message->name, "uuid")) out->uuid = QString::fromUtf8(args[0].s);
    else if (!strcmp(message->name, "replication_source")) out->replication = QString::fromUtf8(args[0].s);
    else if (!strcmp(message->name, "priority")) out->priority = args[0].u;
    else if (!strcmp(message->name, "enabled")) out->enabled = args[0].i;
    else if (!strcmp(message->name, "geometry")) { out->x = args[0].i; out->y = args[1].i; out->transform = args[7].i; }
    else if (!strcmp(message->name, "scale")) out->scale = wl_fixed_to_double(args[0].f);
    else if (!strcmp(message->name, "current_mode")) out->current = reinterpret_cast<kde_output_device_mode_v2*>(args[0].o);
    else if (!strcmp(message->name, "mode")) {
        auto mode = reinterpret_cast<kde_output_device_mode_v2*>(args[0].o);
        out->modes.emplace(mode, KwinMode{});
        wl_proxy_add_dispatcher(reinterpret_cast<wl_proxy*>(mode), kwinModeEvent, nullptr, out);
    } else if (!strcmp(message->name, "removed")) {
        if (out->onRemoved) out->onRemoved(out);
        if (out->proxy) {
            kde_output_device_v2_release(out->proxy);
            out->proxy = nullptr;
        }
    }
    return 0;
}
