#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QObject>
#include <QHash>
#include <QProcess>
#include <QString>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <QWindow>
#include <QVariantList>
#include <QVariantMap>

#include <cstdint>

#include "drama/services/EditorService.h"
#include "ProjectPlayback.h"

// QML-facing adaptor. This is the only place that turns domain values into QML
// values, and it only ever forwards *checked* numbers: frame indices are clamped
// to the project range before they reach QML, so the view never sees a negative
// or out-of-range coordinate (spec section 3, last paragraph).
class EditorViewModel : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString projectName READ projectName NOTIFY changed)
    Q_PROPERTY(QString fpsText READ fpsText NOTIFY changed)
    Q_PROPERTY(QString durationText READ durationText NOTIFY changed)
    Q_PROPERTY(QString timecodeText READ timecodeText NOTIFY changed)
    Q_PROPERTY(QString statusText READ statusText NOTIFY changed)
    Q_PROPERTY(QVariantList clips READ clips NOTIFY changed)
    Q_PROPERTY(QVariantMap selectedClip READ selectedClip NOTIFY changed)
    Q_PROPERTY(int selectedIndex READ selectedIndex NOTIFY changed)
    Q_PROPERTY(int playhead READ playhead NOTIFY changed)
    Q_PROPERTY(int durationFrames READ durationFrames NOTIFY changed)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY changed)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY changed)
    Q_PROPERTY(bool backendReady READ backendReady NOTIFY changed)
    Q_PROPERTY(QVariantList savedProjects READ savedProjects NOTIFY changed)
    Q_PROPERTY(bool libraryOpen READ libraryOpen NOTIFY changed)
    Q_PROPERTY(bool savedProject READ savedProject NOTIFY changed)
    Q_PROPERTY(bool exportBusy READ exportBusy NOTIFY changed)
    Q_PROPERTY(bool exportAvailable READ exportAvailable NOTIFY changed)
    Q_PROPERTY(QString exportStatus READ exportStatus NOTIFY changed)
    Q_PROPERTY(QUrl previewImage READ previewImage NOTIFY previewChanged)
    Q_PROPERTY(QString previewStatus READ previewStatus NOTIFY previewChanged)
    Q_PROPERTY(QWindow* playbackWindow READ playbackWindow CONSTANT)
    Q_PROPERTY(bool playbackSupported READ playbackSupported CONSTANT)
    Q_PROPERTY(bool playbackAvailable READ playbackAvailable NOTIFY playbackChanged)
    Q_PROPERTY(bool playbackPreparing READ playbackPreparing NOTIFY playbackChanged)
    Q_PROPERTY(bool playbackPlaying READ playbackPlaying NOTIFY playbackChanged)
    Q_PROPERTY(bool playbackVideoVisible READ playbackPlaying NOTIFY playbackChanged)
    Q_PROPERTY(QString playbackStatus READ playbackStatus NOTIFY playbackChanged)
    Q_PROPERTY(bool importBusy READ importBusy NOTIFY changed)
    Q_PROPERTY(bool importAvailable READ importAvailable NOTIFY changed)
    Q_PROPERTY(QString importStatus READ importStatus NOTIFY changed)

public:
    explicit EditorViewModel(QObject* parent = nullptr);
    ~EditorViewModel() override;

    QString projectName() const { return projectName_; }
    QString fpsText() const;
    QString durationText() const;
    QString timecodeText() const { return timecodeText_; }
    QString statusText() const { return statusText_; }
    QVariantList clips() const { return clips_; }
    QVariantMap selectedClip() const { return selectedClip_; }
    int selectedIndex() const { return selectedIndex_; }
    int playhead() const { return playhead_; }
    int durationFrames() const;
    bool canUndo() const { return canUndo_; }
    bool canRedo() const { return canRedo_; }
    bool backendReady() const { return backendReady_; }
    QVariantList savedProjects() const { return savedProjects_; }
    bool libraryOpen() const { return !selectedLibrary_.isEmpty(); }
    bool savedProject() const { return !projectLibrary_.isEmpty(); }
    bool exportBusy() const { return exportBusy_; }
    bool exportAvailable() const;
    QString exportStatus() const { return exportStatus_; }
    QUrl previewImage() const { return previewImage_; }
    QString previewStatus() const { return previewStatus_; }
    QWindow* playbackWindow() const { return playback_.window(); }
    bool playbackSupported() const { return playbackWindow() != nullptr; }
    bool playbackAvailable() const { return playback_.available(); }
    bool playbackPreparing() const { return playback_.preparing(); }
    bool playbackPlaying() const { return playback_.playing(); }
    QString playbackStatus() const { return playback_.status(); }
    bool importBusy() const { return importBusy_; }
    bool importAvailable() const;
    QString importStatus() const { return importStatus_; }

    // --- commands -----------------------------------------------------------
    Q_INVOKABLE void bootstrap();
    Q_INVOKABLE void appendClip();
    Q_INVOKABLE void insertGap();
    Q_INVOKABLE void splitAtPlayhead();
    Q_INVOKABLE void removeSelected();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE void selectClip(int index);
    Q_INVOKABLE void setPlayhead(int frame);
    Q_INVOKABLE void stepFrames(int delta);
    Q_INVOKABLE bool openSavedLibrary(const QUrl& directory);
    Q_INVOKABLE bool openSavedProject(const QString& id);
    Q_INVOKABLE void configureFfmpeg(const QUrl& executable);
    Q_INVOKABLE void exportSavedProject(const QUrl& destination);
    Q_INVOKABLE void togglePlayback();
    Q_INVOKABLE bool createProject(const QUrl& parentDirectory, const QString& name);
    Q_INVOKABLE void importMedia(const QUrl& source);

signals:
    void changed();
    void previewChanged();
    void playbackChanged();

private:
    void refresh();
    void reportError(const de::Error& error);
    void finishExport(const QString& message);
    bool execute(de::EditCommand command);
    bool executeSavedEdit(const de::EditCommand& command);
    void schedulePreview();
    void startPreview();
    void finishPreview(int exitCode);
    void configurePlayback();
    bool updatePlayhead(int frame);
    void finishImport(int code);

    de::EditorService service_{};
    de::Uuid projectId_{};
    de::ProjectState state_{};
    de::Principal principal_{"desktop-ui", "桌面编辑器", "ui"};
    std::int64_t revision_{0};
    std::int64_t historyId_{0};
    std::int64_t appliedHistory_{0};

    QString projectName_{};
    QString statusText_{"就绪"};
    QString timecodeText_{"00:00:00:00"};
    QVariantList clips_{};
    QVariantMap selectedClip_{};
    int selectedIndex_{-1};
    int playhead_{0};
    bool canUndo_{false};
    bool canRedo_{false};
    bool backendReady_{false};
    QString selectedLibrary_;
    QString projectLibrary_;
    QVariantList savedProjects_;
    QHash<QString, QString> assetPaths_;
    QString ffmpeg_;
    QProcess exportWorker_;
    QByteArray exportDiagnostics_;
    QString exportStatus_;
    bool exportBusy_{false};
    QTemporaryDir previewDirectory_;
    QProcess previewWorker_;
    QTimer previewTimer_;
    QUrl previewImage_;
    QString previewStatus_;
    QString previewJobPath_;
    std::uint64_t requestedPreview_{0};
    std::uint64_t runningPreview_{0};
    ProjectPlayback playback_;
    bool wasPlaying_{false};
    QProcess importWorker_;
    QString importPath_;
    QString importStatus_;
    QDateTime importMtime_;
    qint64 importSize_{0};
    bool importBusy_{false};
};
