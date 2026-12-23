#include "StudioModel.h"

#include <QCryptographicHash>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QMediaDevices>
#include <QTemporaryFile>

namespace {
QString deviceKey(const QAudioDevice& device) {
    return QString::fromLatin1(device.id().toHex());
}

bool validWidth(int value) { return value == 640 || value == 1100 || value == 1920; }

bool linked(const QFileInfo& info) { return info.isSymLink() || info.isJunction(); }

bool safeDirectory(const QString& path) {
    return !path.isEmpty() && !linked(QFileInfo(path)) && !linked(QFileInfo(QFileInfo(path).absolutePath()));
}

bool writableDirectory(const QString& path) {
    if (!safeDirectory(path) || !QDir().mkpath(path)) return false;
    QTemporaryFile probe(QDir(path).filePath(".drama-XXXXXX"));
    return probe.open();
}
} // namespace

QString StudioModel::cacheDirectory(const QString& root) const {
    if (projectPath().isEmpty()) return {};
    if (root.isEmpty()) return QDir(projectPath()).filePath("cache");
    // A saved copy can share the original UUID. Isolate by library location.
    const auto path = QFileInfo(projectPath()).absoluteFilePath().toUtf8();
    const auto hash = QCryptographicHash::hash(path, QCryptographicHash::Sha256).toHex().left(24);
    return QDir(root).filePath("DramaEditorCache/" + QString::fromLatin1(hash));
}

QString StudioModel::cacheDirectory() const {
    return cacheDirectory(preferences_.value("performance/cacheRoot").toString());
}

// Only consider exact derivatives of registered media. Never recursively clean a directory.
QStringList StudioModel::cacheFiles(const QString& path) const {
    if (!safeDirectory(path)) return {};
    const QDir dir(path);
    QSet<QString> sources, names;
    for (const auto& asset : document_.assets) {
        sources.insert(QFileInfo(asset.path).absoluteFilePath().toCaseFolded());
        if (asset.sample || asset.kind == "image") continue;
        const auto key = de::media::cacheKey(asset);
        if (asset.kind == "video") names.insert(key + ".jpg");
        if (asset.audio) names.insert(key + ".json");
    }
    QStringList present;
    for (const auto& name : std::as_const(names)) {
        const QFileInfo info(dir.filePath(name));
        if (!linked(info) && info.isFile() && !sources.contains(info.absoluteFilePath().toCaseFolded()) &&
            !sources.contains(info.canonicalFilePath().toCaseFolded())) present.append(name);
    }
    return present;
}

bool StudioModel::prepareCache() {
    if (writableDirectory(cacheDirectory())) return true;
    notify(QStringLiteral("无法写入缓存，请在性能设置中更换目录或恢复默认位置"));
    return false;
}

void StudioModel::initializeCache() {
    const auto path = cacheDirectory();
    const auto original = cacheDirectory({});
    if (path == original) return;
    // Seed an existing library or Save As copy the first time it uses this root.
    // An emptied but existing cache stays empty across restarts.
    if (!QFileInfo::exists(path) && writableDirectory(path)) {
        for (const auto& name : cacheFiles(original))
            QFile::copy(QDir(original).filePath(name), QDir(path).filePath(name));
    }
    bindCache();
}

void StudioModel::bindCache() {
    const QDir dir(cacheDirectory());
    for (auto& asset : document_.assets) {
        if (asset.sample || asset.kind == "image") continue;
        const auto base = dir.filePath(de::media::cacheKey(asset));
        if (asset.kind == "video")
            asset.thumbnail = QFileInfo::exists(base + ".jpg") ? base + ".jpg" : QString{};
        if (asset.audio) asset.peaks = de::media::loadPeaks(base + ".json");
    }
}

void StudioModel::refreshPerformance() {
    int width = preferences_.value("performance/previewWidth", 1100).toInt();
    if (!validWidth(width)) width = 1100;
    player_.setPreviewWidth(width);
    const auto preferred = preferences_.value("performance/output").toString();
    QVariantList devices{QVariantMap{{"id", QString{}}, {"name", QStringLiteral("系统默认")}}};
    QString selected;
    auto output = QMediaDevices::defaultAudioOutput();
    for (const auto& device : QMediaDevices::audioOutputs()) {
        const auto id = deviceKey(device);
        devices.append(QVariantMap{{"id", id}, {"name", device.description()}});
        if (id == preferred) {
            selected = id;
            output = device;
        }
    }
    player_.setOutputDevice(output);
    const auto path = cacheDirectory();
    const auto files = cacheFiles(path);
    qint64 size = 0;
    for (const auto& file : files) size += QFileInfo(QDir(path).filePath(file)).size();
    performance_ = {{"previewWidth", width}, {"deviceId", selected}, {"devices", devices},
                    {"customCache", !preferences_.value("performance/cacheRoot").toString().isEmpty()},
                    {"cachePath", path}, {"cacheSize", QLocale().formattedDataSize(size)},
                    {"cacheCount", int(files.size())}};
    emit performanceChanged();
}

void StudioModel::setPreviewWidth(int width) {
    if (!validWidth(width)) { notify(QStringLiteral("请选择有效的预览清晰度")); return; }
    preferences_.setValue("performance/previewWidth", width);
    refreshPerformance();
    notify(QStringLiteral("预览清晰度已更新，导出画质保持不变"));
}

void StudioModel::setOutputDevice(const QString& id) {
    bool valid = id.isEmpty();
    for (const auto& device : QMediaDevices::audioOutputs()) valid |= deviceKey(device) == id;
    if (!valid) { refreshPerformance(); notify(QStringLiteral("设备不可用，请重新选择")); return; }
    preferences_.setValue("performance/output", id);
    refreshPerformance();
    notify(QStringLiteral("已更新编辑器音频输出设备"));
}

void StudioModel::setCacheRoot(const QUrl& root) {
    if (busy() || projectPath().isEmpty()) return;
    if (!root.isEmpty() && (!root.isLocalFile() || !QFileInfo(root.toLocalFile()).isDir())) {
        notify(QStringLiteral("请选择可用的本地文件夹")); return;
    }
    const auto location = root.isEmpty() ? QString{} : QFileInfo(root.toLocalFile()).absoluteFilePath();
    const auto target = cacheDirectory(location);
    if (!writableDirectory(target)) { notify(QStringLiteral("无法写入缓存目录，已保留原设置")); return; }
    const QDir old(cacheDirectory());
    const QDir dest(target);
    if (old != dest) {
        for (const auto& file : cacheFiles(old.path())) {
            const QFileInfo next(dest.filePath(file));
            if (linked(next) || (next.exists() ? !next.isFile() : !QFile::copy(old.filePath(file), next.filePath()))) {
                notify(QStringLiteral("无法复制缓存，已保留原设置，可更换目录重试")); return;
            }
        }
    }
    preferences_.setValue("performance/cacheRoot", location);
    bindCache();
    refresh(false);
    refreshPerformance();
    notify(QStringLiteral("已更新缓存位置，原目录文件已保留"));
}

void StudioModel::revealCache() {
    const auto path = cacheDirectory();
    if (!safeDirectory(path) || !QDir().mkpath(path) || !QDesktopServices::openUrl(QUrl::fromLocalFile(path)))
        notify(QStringLiteral("无法打开缓存目录"));
}

void StudioModel::clearCache() {
    if (busy() || projectPath().isEmpty()) return;
    const QDir dir(cacheDirectory());
    const auto files = cacheFiles(dir.path());
    int removed = 0;
    for (const auto& file : files) {
        const QFileInfo info(dir.filePath(file));
        if (info.isFile() && !linked(info) && QFile::remove(info.filePath())) ++removed;
    }
    bindCache();
    refresh(false);
    refreshPerformance();
    notify(removed == files.size()
           ? QStringLiteral("已清理 %1 个文件，重新导入素材可重建缩略图和波形").arg(removed)
           : QStringLiteral("已清理 %1 个文件，其余文件无法删除，请稍后重试").arg(removed));
}
