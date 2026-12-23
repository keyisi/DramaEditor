#pragma once

#include "StudioMedia.h"
#include <QAudioDevice>
#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QQuickPaintedItem>
#include <QTimer>

#include <map>
#include <memory>

class StudioCanvas : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QImage picture READ picture WRITE setPicture NOTIFY pictureChanged)
public:
    using QQuickPaintedItem::QQuickPaintedItem;
    QImage picture() const { return picture_; }
    void setPicture(const QImage& image);
    void paint(QPainter* painter) override;
signals:
    void pictureChanged();
private:
    QImage picture_;
};

class StudioPlayer final : public QObject {
    Q_OBJECT
public:
    explicit StudioPlayer(QObject* parent = nullptr);
    ~StudioPlayer() override;
    void load(const de::media::Composition& plan, int frame, const de::media::MediaTools& tools);
    void seek(int frame);
    void pause();
    void toggle();
    void playRange(int firstFrame, int endFrame);
    void setOutputDevice(const QAudioDevice& device);
    void setPreviewWidth(int width);
    void setMuted(bool value);
    bool muted() const { return muted_; }
    bool playing() const { return timer_.isActive(); }
    int frame() const { return frame_; }
    int length() const { return plan_.frames; }
    QImage picture() const { return picture_; }
    QImage capture() const;
    const de::media::Composition& plan() const { return plan_; }

signals:
    void frameChanged();
    void playingChanged();
    void pictureChanged();
    void failed(const QString& error);

private:
    struct Transport;
    void tick();
    void synchronize(bool forceSeek);
    void render();
    void renderPaused();
    void updateFrame(int frame);
    de::media::Composition plan_;
    de::media::MediaTools tools_;
    de::media::FrameComposer composer_;
    std::map<QString, std::unique_ptr<Transport>> streams_;
    QHash<QString, QImage> stills_;
    QHash<QString, QImage> precise_;
    QImage picture_;
    QTimer timer_;
    QTimer settle_;
    QElapsedTimer elapsed_;
    QFutureWatcher<QHash<QString, QImage>> decoded_;
    quint64 generation_{0};
    quint64 jobGeneration_{0};
    int frame_{0};
    int first_{0};
    int stopAt_{-1};
    QAudioDevice outputDevice_;
    int previewWidth_{1100};
    bool muted_{false};
};
