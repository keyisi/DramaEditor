#include "StudioPlayer.h"

#include <QAudioOutput>
#include <QMediaPlayer>
#include <QPainter>
#include <QSet>
#include <QVideoFrame>
#include <QVideoSink>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <cmath>

using namespace de::media;

void StudioCanvas::setPicture(const QImage& image) {
    if (picture_.cacheKey() == image.cacheKey()) return;
    picture_ = image;
    update();
    emit pictureChanged();
}

void StudioCanvas::paint(QPainter* painter) {
    if (picture_.isNull()) return;
    painter->setRenderHint(QPainter::SmoothPixmapTransform, true);
    auto target = QRectF(QPointF(), QSizeF(picture_.size()).scaled(boundingRect().size(), Qt::KeepAspectRatio));
    target.moveCenter(boundingRect().center());
    painter->drawImage(target, picture_);
}

struct StudioPlayer::Transport {
    QAudioOutput audio;
    QVideoSink sink;
    QMediaPlayer player;
    QImage frame;
    QString path;
    qint64 target{0};
    bool wanted{false};
};

StudioPlayer::StudioPlayer(QObject* parent) : QObject(parent) {
    timer_.setTimerType(Qt::PreciseTimer);
    timer_.setInterval(12);
    connect(&timer_, &QTimer::timeout, this, &StudioPlayer::tick);
    settle_.setSingleShot(true);
    settle_.setInterval(70);
    connect(&settle_, &QTimer::timeout, this, &StudioPlayer::renderPaused);
    connect(&decoded_, &QFutureWatcherBase::finished, this, [this] {
        if (playing()) return;
        if (generation_ != jobGeneration_) {
            settle_.start();
            return;
        }
        precise_ = decoded_.result();
        render();
    });
}

StudioPlayer::~StudioPlayer() {
    timer_.stop();
    settle_.stop();
    streams_.clear();
}

void StudioPlayer::load(const Composition& plan, int frame, const MediaTools& tools) {
    pause();
    plan_ = plan;
    // The monitor uses square display pixels. The encoder uses the coded raster.
    plan_.size.setWidth(qRound(plan_.size.width() * de::toDouble(plan_.pixelAspect)));
    plan_.pixelAspect = {1, 1};
    tools_ = tools;
    composer_.clear();
    seek(frame);
}

void StudioPlayer::setOutputDevice(const QAudioDevice& device) {
    if (device == outputDevice_) return;
    outputDevice_ = device;
    for (const auto& [id, stream] : streams_) stream->audio.setDevice(device);
}

void StudioPlayer::setPreviewWidth(int width) {
    if (previewWidth_ == width) return;
    previewWidth_ = width;
    if (plan_.size.isEmpty()) return;
    ++generation_;
    composer_.clear();
    stills_.clear();
    precise_.clear();
    synchronize(false);
    render();
    if (!playing()) settle_.start();
}

void StudioPlayer::setMuted(bool value) {
    muted_ = value;
    for (const auto& [id, stream] : streams_) stream->audio.setMuted(value);
}

void StudioPlayer::updateFrame(int frame) {
    const auto next = std::clamp(frame, 0, plan_.frames);
    if (next == frame_) return;
    frame_ = next;
    emit frameChanged();
}

void StudioPlayer::seek(int frame) {
    pause();
    ++generation_;
    precise_.clear();
    updateFrame(frame);
    synchronize(true);
    render();
    if (!streams_.empty()) settle_.start();
}

void StudioPlayer::pause() {
    if (!playing()) return;
    timer_.stop();
    for (const auto& [id, stream] : streams_) {
        stream->wanted = false;
        stream->player.pause();
    }
    ++generation_;
    settle_.start();
    emit playingChanged();
}

void StudioPlayer::toggle() {
    if (playing()) { pause(); return; }
    if (plan_.frames <= 0) return;
    if (frame_ >= plan_.frames) seek(0);
    first_ = frame_;
    stopAt_ = -1;
    ++generation_;
    precise_.clear();
    settle_.stop();
    elapsed_.restart();
    timer_.start();
    synchronize(true);
    emit playingChanged();
}

void StudioPlayer::playRange(int firstFrame, int endFrame) {
    if (firstFrame < 0 || endFrame <= firstFrame || endFrame > plan_.frames) return;
    seek(firstFrame);
    toggle();
    stopAt_ = endFrame;
}

void StudioPlayer::tick() {
    const auto target = first_ + int(std::floor(double(elapsed_.nsecsElapsed()) * plan_.rate() / 1e9));
    if (target == frame_) return;
    if (stopAt_ > 0 && target >= stopAt_) {
        seek(stopAt_ - 1);
        return;
    }
    updateFrame(target);
    if (frame_ >= plan_.frames) pause();
    synchronize(false);
    render();
}

void StudioPlayer::synchronize(bool forceSeek) {
    const auto position = std::clamp(frame_, 0, std::max(0, plan_.frames - 1));
    QSet<QString> live;
    for (const auto& layer : std::as_const(plan_.layers)) {
        if (!layer.contains(position)) continue;
        if (layer.kind == "image") {
            if (!stills_.contains(layer.asset.path)) {
                if (stills_.size() >= 10) stills_.clear();
                stills_[layer.asset.path] = readStill(layer.asset.path, QSize(previewWidth_, previewWidth_));
            }
            continue;
        }
        if (layer.kind != "video" && (layer.kind != "audio" || !layer.audible())) continue;
        live.insert(layer.id);
        auto& holder = streams_[layer.id];
        const bool changed = !holder || holder->path != layer.asset.path;
        if (changed) {
            holder = std::make_unique<Transport>();
            auto* transport = holder.get();
            transport->path = layer.asset.path;
            transport->audio.setDevice(outputDevice_);
            transport->player.setAudioOutput(&transport->audio);
            if (layer.kind == "video") {
                transport->player.setVideoSink(&transport->sink);
                connect(&transport->sink, &QVideoSink::videoFrameChanged, &transport->player,
                        [this, transport](const QVideoFrame& video) {
                    if (!video.isValid()) return;
                    const auto image = video.toImage();
                    if (image.isNull()) return;
                    transport->frame = image.width() > previewWidth_ ? image.scaledToWidth(previewWidth_) : image;
                    render();
                });
            }
            connect(&transport->player, &QMediaPlayer::mediaStatusChanged, &transport->player,
                    [transport](QMediaPlayer::MediaStatus status) {
                if (status != QMediaPlayer::LoadedMedia) return;
                transport->player.setPosition(transport->target);
                if (transport->wanted) transport->player.play();
            });
            connect(&transport->player, &QMediaPlayer::errorOccurred, &transport->player,
                    [this](QMediaPlayer::Error, const QString& message) {
                emit failed(QStringLiteral("媒体播放失败 · ") + message.left(120));
            });
        }
        auto& stream = *holder;
        stream.target = qRound64(1000.0 * layer.sourceFrame(position) / plan_.rate());
        stream.wanted = playing();
        stream.audio.setVolume(float(std::min(1.0, layer.volume(position, plan_.rate()))));
        stream.audio.setMuted(muted_);
        if (changed) stream.player.setSource(QUrl::fromLocalFile(stream.path));
        if (changed || forceSeek) stream.player.setPlaybackRate(layer.speed());
        if (changed || forceSeek || (playing() && std::abs(stream.player.position() - stream.target) > 220))
            stream.player.setPosition(stream.target);
        if (playing() && !stream.player.isPlaying()) stream.player.play();
    }
    std::erase_if(streams_, [&](const auto& entry) { return !live.contains(entry.first); });
}

void StudioPlayer::render() {
    const QSize canvas = plan_.size.scaled(previewWidth_, qRound(previewWidth_ * 830.0 / 1100), Qt::KeepAspectRatio);
    const auto source = [this](const Layer& layer, int) {
        if (layer.kind == "image") return stills_.value(layer.asset.path);
        if (precise_.contains(layer.id)) return precise_.value(layer.id);
        const auto it = streams_.find(layer.id);
        return it == streams_.end() || !it->second ? QImage{} : it->second->frame;
    };
    auto next = composer_.render(plan_, canvas, frame_, source);
    if (picture_.cacheKey() == next.cacheKey()) return;
    picture_ = std::move(next);
    emit pictureChanged();
}

void StudioPlayer::renderPaused() {
    if (playing() || decoded_.isRunning()) return;
    QList<QPair<QString, QPair<QString, double>>> jobs;
    const int position = std::clamp(frame_, 0, std::max(0, plan_.frames - 1));
    for (const auto* layer : plan_.visibleLayers(position)) {
        if (layer->kind == "video")
            jobs.append({layer->id, {layer->asset.path, layer->sourceFrame(position) / plan_.rate()}});
    }
    if (jobs.isEmpty()) return;
    jobGeneration_ = generation_;
    decoded_.setFuture(QtConcurrent::run([jobs, tools = tools_, width = previewWidth_] {
        QHash<QString, QImage> stills;
        for (const auto& [id, job] : jobs) {
            auto image = decodeStill(tools, job.first, job.second, width);
            if (!image.isNull()) stills.insert(id, image);
        }
        return stills;
    }));
}

QImage StudioPlayer::capture() const {
    return picture_;
}
