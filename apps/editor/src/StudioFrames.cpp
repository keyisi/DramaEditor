#include "StudioModel.h"

#include <QCache>
#include <QMutex>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickImageProvider>
#include <QThreadPool>

namespace {

using namespace de::media;

class FrameResponse final : public QQuickImageResponse {
public:
    const CancelFlag cancelled = std::make_shared<std::atomic_bool>(false);

    void cancel() override { *cancelled = true; }
    QQuickTextureFactory* textureFactory() const override {
        return QQuickTextureFactory::textureFactoryForImage(image_);
    }
    void complete(QImage picture) {
        if (picture.isNull()) {
            picture = QImage(2, 2, QImage::Format_RGB32);
            picture.fill(QColor("#1a1c20"));
        }
        image_ = std::move(picture);
        emit finished();
    }

private:
    QImage image_;
};

class FrameProvider final : public QQuickAsyncImageProvider {
public:
    FrameProvider() {
        pool_.setMaxThreadCount(2);
        pool_.setExpiryTimeout(5000);
    }
    ~FrameProvider() override {
        {
            QMutexLocker lock(&mutex_);
            for (auto* response : pending_) response->cancel();
        }
        pool_.waitForDone();
    }

    void update(const QList<Asset>& assets, const MediaTools& tools, de::Rational rate) {
        QHash<QString, Asset> videos;
        for (const auto& asset : assets)
            if (asset.kind == "video") videos.insert(asset.key, asset);
        QMutexLocker lock(&mutex_);
        sources_.swap(videos);
        tools_ = tools;
        fps_ = rate;
    }

    QQuickImageResponse* requestImageResponse(const QString& id, const QSize&) override {
        // QML supplies an opaque media ID and frame number only. Never resolve a URL as a file path.
        const auto slash = id.indexOf('/');
        bool ok = false;
        const int frame = id.mid(slash + 1).toInt(&ok);
        QMutexLocker lock(&mutex_);
        const auto asset = sources_.value(id.left(slash));
        const bool valid = ok && slash > 0 && frame >= 0 && frame < asset.frames && fps_.num > 0;
        const double seconds = valid ? double(frame) * fps_.den / fps_.num : 0;
        const auto tools = tools_;
        auto* response = new FrameResponse;
        pending_.insert(response);
        pool_.start([this, asset, tools, seconds, valid, response] {
            QImage picture;
            if (valid && !*response->cancelled) {
                const auto key = asset.path + QChar::Null + QString::number(asset.modified)
                    + "/" + QString::number(asset.bytes) + "/" + QString::number(seconds, 'f', 7);
                {
                    QMutexLocker guard(&mutex_);
                    if (const auto* hit = cache_.object(key)) picture = *hit;
                }
                if (picture.isNull()) {
                    picture = decodeStill(tools, asset.path, seconds, 256, response->cancelled);
                    if (!picture.isNull() && !*response->cancelled) {
                        QMutexLocker guard(&mutex_);
                        cache_.insert(key, new QImage(picture), picture.sizeInBytes());
                    } else if (!*response->cancelled && !asset.thumbnail.isEmpty()) {
                        picture = readStill(asset.thumbnail, QSize(256, 256));
                    }
                }
            }
            {
                QMutexLocker guard(&mutex_);
                pending_.remove(response);
            }
            response->complete(std::move(picture));
        });
        return response;
    }

private:
    QMutex mutex_;
    QHash<QString, Asset> sources_;
    MediaTools tools_;
    de::Rational fps_{30, 1};
    QCache<QString, QImage> cache_{16 * 1024 * 1024};
    QSet<FrameResponse*> pending_;
    QThreadPool pool_;
};

} // namespace

void StudioModel::bind(QQmlEngine& engine) {
    auto* provider = new FrameProvider;
    engine.addImageProvider(QStringLiteral("studioframes"), provider);
    const auto refreshSources = [this, provider] {
        provider->update(document_.assets, tools_, document_.state.profile.fps);
    };
    connect(this, &StudioModel::assetsChanged, &engine, refreshSources);
    connect(this, &StudioModel::documentChanged, &engine, [this, refreshSources, last = fps()]() mutable {
        if (fps() != last) { last = fps(); refreshSources(); }
    });
    connect(this, &StudioModel::toolsChanged, &engine, refreshSources);
    refreshSources();
    engine.rootContext()->setContextProperty(QStringLiteral("studio"), this);
}
