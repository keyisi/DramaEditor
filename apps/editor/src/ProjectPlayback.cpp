#include "ProjectPlayback.h"

#include <QFile>
#include <QGuiApplication>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <QWindow>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <utility>

#if defined(Q_OS_WIN)
#include <windows.h>
#include <mfplay.h>
#endif

#if defined(Q_OS_WIN)
namespace {

class PlayerEventCallback final : public IMFPMediaPlayerCallback {
public:
    explicit PlayerEventCallback(std::function<void(MFP_EVENT_TYPE, HRESULT)> handler)
        : handler_(std::move(handler)) {}

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** object) override {
        if (!object) return E_POINTER;
        *object = nullptr;
        if (iid != __uuidof(IUnknown) && iid != __uuidof(IMFPMediaPlayerCallback)) return E_NOINTERFACE;
        *object = static_cast<IMFPMediaPlayerCallback*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&refs_)); }
    ULONG STDMETHODCALLTYPE Release() override {
        const auto count = InterlockedDecrement(&refs_);
        if (count == 0) delete this;
        return static_cast<ULONG>(count);
    }
    void STDMETHODCALLTYPE OnMediaPlayerEvent(MFP_EVENT_HEADER* event) override {
        if (event) handler_(event->eEventType, event->hrEvent);
    }

private:
    LONG refs_{1};
    std::function<void(MFP_EVENT_TYPE, HRESULT)> handler_;
};

constexpr qint64 kTicksPerSecond = 10'000'000;
constexpr qint64 kFps = 30;

}  // namespace
#endif

struct ProjectPlayback::Impl {
    explicit Impl(ProjectPlayback& owner) : view(owner) {
#if defined(Q_OS_WIN)
        if (qobject_cast<QGuiApplication*>(QCoreApplication::instance())) {
            const auto result = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            uninitializeCom = SUCCEEDED(result);
            if (uninitializeCom || result == RPC_E_CHANGED_MODE) {
                window = std::make_unique<QWindow>();
                window->setFlags(Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
                QObject::connect(window.get(), &QWindow::widthChanged, &view, [this] { redraw(); });
                QObject::connect(window.get(), &QWindow::heightChanged, &view, [this] { redraw(); });
            }
        }
        clock.setInterval(33);
        QObject::connect(&clock, &QTimer::timeout, &view, [this] { publishPosition(); });
        loadTimeout.setSingleShot(true);
        loadTimeout.setInterval(10'000);
        QObject::connect(&loadTimeout, &QTimer::timeout, &view, [this] { fail(QStringLiteral("播放器启动超时")); });
#endif
        encode.setStandardOutputFile(QProcess::nullDevice());
        encode.setStandardErrorFile(QProcess::nullDevice());
        QObject::connect(&encode, &QProcess::finished, &view, [this](int code, QProcess::ExitStatus status) {
            encoded(status == QProcess::NormalExit ? code : -1);
        });
        QObject::connect(&encode, &QProcess::errorOccurred, &view, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart) encoded(-1);
        });
    }

    ~Impl() {
        encode.disconnect(&view);
        if (encode.state() != QProcess::NotRunning) {
            encode.kill();
            encode.waitForFinished(2'000);
        }
        clearPlayer();
#if defined(Q_OS_WIN)
        window.reset();
        if (uninitializeCom) CoUninitialize();
#endif
    }

    void reset() {
        ++generation;
        if (encode.state() != QProcess::NotRunning) encode.kill();
        clearPlayer();
        if (!proxy.isEmpty()) QFile::remove(std::exchange(proxy, {}));
        preparing = false;
        playing = false;
        status.clear();
    }

    void fail(QString message) {
        clearPlayer();
        preparing = false;
        playing = false;
        status = std::move(message);
        emit view.changed();
    }

    void encoded(int code) {
        const auto output = std::exchange(rendering, {});
        if (output.isEmpty()) return;
        if (renderGeneration != generation) {
            QFile::remove(output);
            emit view.changed();
            return;
        }
        if (code != 0 || !QFile::exists(output)) {
            QFile::remove(output);
            fail(code == 75 ? QStringLiteral("项目已更新，请重新打开后播放") : QStringLiteral("无法准备播放文件"));
            return;
        }
        proxy = output;
        openPlayer();
    }

    void openPlayer() {
#if defined(Q_OS_WIN)
        const auto token = ++playerGeneration;
        auto* callback = new PlayerEventCallback([this, token](MFP_EVENT_TYPE type, HRESULT result) {
            QMetaObject::invokeMethod(&view, [this, token, type, result] {
                if (token == playerGeneration && player) onEvent(type, result);
            }, Qt::QueuedConnection);
        });
        const auto file = proxy.toStdWString();
        const auto result = MFPCreateMediaPlayer(file.c_str(), FALSE, 0, callback,
                                                 reinterpret_cast<HWND>(window->winId()), &player);
        callback->Release();
        if (FAILED(result)) { fail(QStringLiteral("Windows 音视频播放器无法打开项目")); return; }
        loadTimeout.start();
#endif
    }

    void clearPlayer() {
#if defined(Q_OS_WIN)
        ++playerGeneration;
        clock.stop();
        loadTimeout.stop();
        ready = false;
        playedBefore = false;
        seekPending = false;
        startAfterSeek = false;
        if (auto* old = std::exchange(player, nullptr)) {
            old->Shutdown();
            old->Release();
        }
#endif
    }

#if defined(Q_OS_WIN)
    void redraw() { if (player) player->UpdateVideo(); }

    void onEvent(MFP_EVENT_TYPE type, HRESULT result) {
        if (FAILED(result) || type == MFP_EVENT_TYPE_ERROR) {
            fail(QStringLiteral("播放失败（%1）").arg(static_cast<quint32>(result), 8, 16, QLatin1Char('0')));
            return;
        }
        switch (type) {
        case MFP_EVENT_TYPE_MEDIAITEM_SET:
            ready = true;
            positionAndPlay();
            break;
        case MFP_EVENT_TYPE_POSITION_SET:
            seekPending = false;
            if (const bool start = std::exchange(startAfterSeek, false); seekFrame != frameRequested) {
                seekTo(frameRequested, start);
            } else if (start) {
                play();
            }
            break;
        case MFP_EVENT_TYPE_PLAY:
            loadTimeout.stop();
            preparing = false;
            playing = true;
            status.clear();
            clock.start();
            emit view.changed();
            QTimer::singleShot(0, &view, [this] { redraw(); });
            break;
        case MFP_EVENT_TYPE_PAUSE:
        case MFP_EVENT_TYPE_PLAYBACK_ENDED:
            if (type == MFP_EVENT_TYPE_PLAYBACK_ENDED) emit view.frameChanged(std::max(0, frames - 1));
            else publishPosition();
            playing = false;
            clock.stop();
            status.clear();
            emit view.changed();
            break;
        default: break;
        }
    }

    void publishPosition() {
        if (!player || seekPending) return;
        PROPVARIANT position{};
        if (SUCCEEDED(player->GetPosition(MFP_POSITIONTYPE_100NS, &position)) && position.vt == VT_I8 &&
            position.hVal.QuadPart >= 0) {
            const auto ticks = position.hVal.QuadPart;
            const auto frame = (ticks / kTicksPerSecond) * kFps + (ticks % kTicksPerSecond) * kFps / kTicksPerSecond;
            emit view.frameChanged(static_cast<int>(std::min<qint64>(frame, std::max(0, frames - 1))));
        }
        PropVariantClear(&position);
    }

    void play() {
        if (FAILED(player->Play())) fail(QStringLiteral("无法开始播放"));
    }

    void positionAndPlay() {
        if (frameRequested == 0 && !playedBefore) play();
        else seekTo(frameRequested, true);
        playedBefore = true;
    }

    void seekTo(int frame, bool start) {
        PROPVARIANT position{};
        position.vt = VT_I8;
        position.hVal.QuadPart = (static_cast<qint64>(frame) * kTicksPerSecond + kFps - 1) / kFps;
        seekPending = true;
        seekFrame = frame;
        startAfterSeek = start;
        if (FAILED(player->SetPosition(MFP_POSITIONTYPE_100NS, &position))) {
            fail(QStringLiteral("无法跳转到指定帧"));
        }
    }

    IMFPMediaPlayer* player{nullptr};
    bool uninitializeCom{false};
    bool ready{false};
    bool seekPending{false};
    bool startAfterSeek{false};
    bool playedBefore{false};
    int seekFrame{0};
    std::uint64_t playerGeneration{0};
    QTimer clock;
    QTimer loadTimeout;
#endif

    ProjectPlayback& view;
    std::unique_ptr<QWindow> window;
    QTemporaryDir temporary;
    QProcess encode;
    QString worker;
    QStringList args;
    QString proxy;
    QString rendering;
    QString status;
    int frameRequested{0};
    int frames{0};
    bool preparing{false};
    bool playing{false};
    std::uint64_t generation{0};
    std::uint64_t renderGeneration{0};
};

ProjectPlayback::ProjectPlayback() : impl_(std::make_unique<Impl>(*this)) {}
ProjectPlayback::~ProjectPlayback() = default;
QWindow* ProjectPlayback::window() const { return impl_->window.get(); }
bool ProjectPlayback::available() const {
    return window() && !impl_->args.isEmpty() && impl_->frames > 0 && impl_->temporary.isValid() &&
           impl_->encode.state() == QProcess::NotRunning;
}
bool ProjectPlayback::preparing() const { return impl_->preparing; }
bool ProjectPlayback::playing() const { return impl_->playing; }
QString ProjectPlayback::status() const { return impl_->status; }

void ProjectPlayback::configure(QString worker, QStringList projectArgs, int frames) {
    if (impl_->worker == worker && impl_->args == projectArgs && impl_->frames == frames) return;
    impl_->reset();
    impl_->worker = std::move(worker);
    impl_->args = std::move(projectArgs);
    impl_->frames = frames;
    emit changed();
}

void ProjectPlayback::toggle(int frame) {
#if defined(Q_OS_WIN)
    if (impl_->playing) {
        if (FAILED(impl_->player->Pause())) impl_->fail(QStringLiteral("无法暂停播放"));
        return;
    }
    if (!available() || preparing()) return;
    impl_->frameRequested = frame >= impl_->frames - 1 ? 0 : std::max(0, frame);
    impl_->preparing = true;
    impl_->status = QStringLiteral("正在准备播放…");
    emit changed();
    if (impl_->ready) {
        impl_->loadTimeout.start();
        impl_->positionAndPlay();
    } else if (!impl_->proxy.isEmpty()) {
        impl_->openPlayer();
    } else {
        impl_->renderGeneration = impl_->generation;
        impl_->rendering = impl_->temporary.filePath(QString::number(static_cast<qulonglong>(impl_->generation)) +
                                                    QStringLiteral(".mp4"));
        auto command = impl_->args;
        command.insert(3, impl_->rendering);
        command.prepend(QStringLiteral("playback-project"));
        impl_->encode.start(impl_->worker, command);
    }
#else
    (void)frame;
#endif
}

void ProjectPlayback::seek(int frame) {
#if defined(Q_OS_WIN)
    if (impl_->frames <= 0) return;
    impl_->frameRequested = std::clamp(frame, 0, impl_->frames - 1);
    if (impl_->playing && impl_->player && !impl_->seekPending) impl_->seekTo(impl_->frameRequested, false);
#else
    (void)frame;
#endif
}
