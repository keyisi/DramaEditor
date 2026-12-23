#pragma once

#include "drama/TimeMath.h"

#include <QHash>
#include <QImage>
#include <QList>
#include <QSize>
#include <QString>
#include <QVariantMap>
#include <atomic>
#include <functional>
#include <memory>

namespace de::media {

struct MediaTools {
    QString ffmpeg;
    QString ffprobe;
};

struct Asset {
    QString key;
    QString name;
    QString path;
    QString kind;
    QString thumbnail;
    QString group;
    QSize size;
    int frames{0};
    bool audio{false};
    bool internal{false};
    bool sample{false};
    QVariantList peaks;
    qint64 bytes{-1};
    qint64 modified{-1};
};

struct ImportBatch {
    QList<Asset> assets;
    QStringList failures;
};

using CancelFlag = std::shared_ptr<std::atomic_bool>;
using Progress = std::function<void(int)>;

ImportBatch inspectMedia(const MediaTools& tools, const QStringList& paths, const QString& cache,
                         Rational fps, const CancelFlag& cancel, const Progress& progress);
QString cacheKey(const Asset& asset);
QVariantList loadPeaks(const QString& path);
QImage readStill(const QString& path, QSize target);
QImage decodeStill(const MediaTools& tools, const QString& path, double time, int width,
                   const CancelFlag& cancel = {});

struct Layer {
    QString id;
    QString track;
    QString kind;
    QString name;
    Asset asset;
    int start{0};
    int length{0};
    int sourceIn{0};
    int sourceFrames{0};
    QVariantMap settings;
    bool contains(int frame) const { return frame >= start && frame < start + length; }
    bool visual() const { return kind == "video" || kind == "image"; }
    bool audible() const { return asset.audio && !settings.value("muted").toBool(); }
    double speed() const { return length > 0 && sourceFrames > 0 ? double(sourceFrames) / length : 1.0; }
    int sourceFrame(int frame) const;
    qreal volume(int frame, double fps) const;
};

struct Composition {
    QSize size{1920, 1080};
    Rational fps{30, 1};
    int frames{0};
    QList<Layer> layers;
    Rational pixelAspect{1, 1};
    QString fieldOrder{"progressive"};
    int audioRate{48000};
    double rate() const { return double(fps.num) / fps.den; }
    QList<const Layer*> visibleLayers(int frame) const;
};

class FrameComposer {
public:
    using Source = std::function<QImage(const Layer&, int)>;
    QImage render(const Composition& plan, QSize size, int frame, const Source& source);
    void clear();

private:
    struct Prepared {
        qint64 imageKey{0};
        QVariantMap settings;
        QImage pixels;
    };
    QHash<QString, Prepared> prepared_;
    QImage lastFrame_;
    QString lastStillKey_;
};

// On success the result is empty and a verified file has been published.
QString reverseClip(const MediaTools& tools, const Asset& asset, int first, int count,
                    Rational fps, const QString& output, const CancelFlag& cancel, const Progress& progress);

QString writeMp4(const Composition& plan, const MediaTools& tools, const QString& output,
                 int shortSide, int quality, const CancelFlag& cancel, const Progress& progress,
                 int firstFrame = 0, int endFrame = -1);

} // namespace de::media
