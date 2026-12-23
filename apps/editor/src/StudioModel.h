#pragma once

#include "StudioDocument.h"
#include "StudioPlayer.h"
#include <QDateTime>
#include <QFutureWatcher>
#include <QSettings>

class QQmlEngine;

class StudioModel final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString projectName READ projectName NOTIFY documentChanged)
    Q_PROPERTY(QString projectPath READ projectPath NOTIFY documentChanged)
    Q_PROPERTY(QString saveTime READ saveTime NOTIFY documentChanged)
    Q_PROPERTY(QString ratio READ ratio NOTIFY documentChanged)
    Q_PROPERTY(double fps READ fps NOTIFY documentChanged)
    Q_PROPERTY(QVariantMap projectSettings READ projectSettings NOTIFY documentChanged)
    Q_PROPERTY(QString timeDisplay READ timeDisplay NOTIFY documentChanged)
    Q_PROPERTY(int minimumScale READ minimumScale CONSTANT)
    Q_PROPERTY(int maximumScale READ maximumScale CONSTANT)
    Q_PROPERTY(int frames READ frames NOTIFY documentChanged)
    Q_PROPERTY(int frame READ frame NOTIFY frameChanged)
    Q_PROPERTY(QVariantList assets READ assets NOTIFY assetsChanged)
    Q_PROPERTY(QStringList bins READ bins NOTIFY documentChanged)
    Q_PROPERTY(QVariantList clips READ clips NOTIFY documentChanged)
    Q_PROPERTY(QVariantList markers READ markers NOTIFY documentChanged)
    Q_PROPERTY(QVariantMap tracks READ tracks NOTIFY documentChanged)
    Q_PROPERTY(QString activeTrack READ activeTrack NOTIFY activeTrackChanged)
    Q_PROPERTY(QStringList trackOrder READ trackOrder NOTIFY documentChanged)
    Q_PROPERTY(QVariantMap selection READ selection NOTIFY selectionChanged)
    Q_PROPERTY(QStringList selectedIds READ selectedIds NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedId READ selectedId NOTIFY selectionChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY documentChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY documentChanged)
    Q_PROPERTY(bool playing READ playing NOTIFY playingChanged)
    Q_PROPERTY(bool muted READ muted NOTIFY mutedChanged)
    Q_PROPERTY(bool snapping READ snapping NOTIFY snappingChanged)
    Q_PROPERTY(QString sourceId READ sourceId NOTIFY sourceChanged)
    Q_PROPERTY(QString sourceName READ sourceName NOTIFY sourceChanged)
    Q_PROPERTY(int sourceIn READ sourceIn NOTIFY sourceRangeChanged)
    Q_PROPERTY(int sourceOut READ sourceOut NOTIFY sourceRangeChanged)
    Q_PROPERTY(int timelineIn READ timelineIn NOTIFY timelineRangeChanged)
    Q_PROPERTY(int timelineOut READ timelineOut NOTIFY timelineRangeChanged)
    Q_PROPERTY(bool hasTimelineRange READ hasTimelineRange NOTIFY timelineRangeChanged)
    Q_PROPERTY(int monitorFrame READ monitorFrame NOTIFY frameChanged)
    Q_PROPERTY(int monitorFrames READ monitorFrames NOTIFY frameChanged)
    Q_PROPERTY(QImage picture READ picture NOTIFY pictureChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY jobChanged)
    Q_PROPERTY(QString job READ job NOTIFY jobChanged)
    Q_PROPERTY(int progress READ progress NOTIFY jobChanged)
    Q_PROPERTY(QVariantMap performance READ performance NOTIFY performanceChanged)
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString lastOutput READ lastOutput NOTIFY statusChanged)
    Q_PROPERTY(QString ffmpegPath READ ffmpegPath NOTIFY toolsChanged)
    Q_PROPERTY(QStringList mediaFilters READ mediaFilters CONSTANT)
    Q_PROPERTY(QString ffprobePath READ ffprobePath NOTIFY toolsChanged)
    Q_PROPERTY(QVariantList projects READ projects NOTIFY projectsChanged)
    Q_PROPERTY(QStringList recent READ recent NOTIFY projectsChanged)
    Q_PROPERTY(bool sample READ sample NOTIFY documentChanged)
public:
    explicit StudioModel(QObject* parent = nullptr, const QString& projectsRoot = {});
    ~StudioModel() override;
    void start(const QString& folder = {});
    void bind(QQmlEngine& engine);
    QString projectName() const;
    QString projectPath() const { return library_.directory; }
    QString saveTime() const { return saveTime_; }
    QString ratio() const;
    QString timeDisplay() const { return document_.display; }
    QVariantMap projectSettings() const { return document_.projectSettings(); }
    Q_INVOKABLE QString applyProjectSettings(const QVariantMap& input);
    double fps() const { return de::toDouble(document_.state.profile.fps); }
    int minimumScale() const { return studio::kMinimumScale; }
    int maximumScale() const { return studio::kMaximumScale; }
    int frames() const { return document_.duration(); }
    int frame() const { return document_.cursor; }
    QVariantList assets() const { return assetList_; }
    QStringList bins() const { return document_.bins; }
    QVariantList clips() const { return clipList_; }
    QVariantList markers() const;
    QVariantMap tracks() const { return document_.tracks; }
    QStringList trackOrder() const { return document_.trackOrder(); }
    QVariantMap selection() const;
    QStringList selectedIds() const {
        return document_.selected.isEmpty() ? document_.multiSelected : QStringList{document_.selected};
    }
    QString selectedId() const { return document_.selected; }
    bool canUndo() const { return !undo_.isEmpty(); }
    bool canRedo() const { return !redo_.isEmpty(); }
    bool playing() const { return player_.playing(); }
    bool muted() const { return player_.muted(); }
    QString sourceId() const { return source_; }
    QString sourceName() const;
    int sourceIn() const { return sourceIn_; }
    int sourceOut() const { return sourceOut_; }
    int timelineIn() const { return timelineIn_; }
    int timelineOut() const { return timelineOut_ < 0 ? frames() : timelineOut_; }
    bool hasTimelineRange() const { return timelineIn_ > 0 || timelineOut_ >= 0; }
    int monitorFrame() const { return player_.frame(); }
    int monitorFrames() const { return player_.length(); }
    QImage picture() const { return player_.picture(); }
    bool busy() const { return !job_.isEmpty(); }
    QVariantMap performance() const { return performance_; }
    Q_INVOKABLE void refreshPerformance();
    Q_INVOKABLE void setPreviewWidth(int width);
    Q_INVOKABLE void setOutputDevice(const QString& id);
    Q_INVOKABLE void setCacheRoot(const QUrl& root);
    Q_INVOKABLE void revealCache();
    Q_INVOKABLE void clearCache();
    QString job() const { return job_; }
    int progress() const { return progress_; }
    QString status() const { return status_; }
    QString lastOutput() const { return lastOutput_; }
    QString ffmpegPath() const { return tools_.ffmpeg; }
    QStringList mediaFilters() const;
    QString ffprobePath() const { return tools_.ffprobe; }
    QVariantList projects() const { return projects_; }
    QStringList recent() const { return preferences_.value("recentLibraries").toStringList(); }
    bool sample() const { return document_.sample; }

    Q_INVOKABLE bool newProject(const QUrl& parentFolder, const QString& title, bool includeSample = false);
    Q_INVOKABLE bool openLibrary(const QUrl& directory);
    Q_INVOKABLE bool openRecent(const QString& directory);
    Q_INVOKABLE bool openProject(const QString& id);
    Q_INVOKABLE bool openSample();
    Q_INVOKABLE bool saveCopy(const QUrl& parentFolder, const QString& title);
    Q_INVOKABLE bool renameProject(const QString& title);
    Q_INVOKABLE bool setRatio(const QString& value);
    Q_INVOKABLE bool save();
    Q_INVOKABLE void revealProject();
    Q_INVOKABLE void revealOutput();
    Q_INVOKABLE void loadSamples();
    Q_INVOKABLE void configureTool(const QString& name, const QUrl& executable);
    Q_INVOKABLE void select(const QString& id);
    Q_INVOKABLE void selectClips(const QStringList& ids);
    Q_INVOKABLE void moveSelection(int delta);
    Q_INVOKABLE void seek(int frame);
    Q_INVOKABLE void seekMonitor(int frame);
    Q_INVOKABLE void step(int delta);
    Q_INVOKABLE void togglePlay();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void toggleMute();
    Q_INVOKABLE void previewAsset(const QString& id);
    Q_INVOKABLE void markSourceIn();
    Q_INVOKABLE void markSourceOut();
    Q_INVOKABLE void clearSourceRange();
    Q_INVOKABLE void markIn();
    Q_INVOKABLE void markOut();
    Q_INVOKABLE void clearRange();
    Q_INVOKABLE void playRange();
    Q_INVOKABLE void appendSource();
    Q_INVOKABLE void backToProject();
    Q_INVOKABLE QString timecode(int frame) const;
    Q_INVOKABLE void split();
    Q_INVOKABLE void trimAtPlayhead(bool removeLeft);
    Q_INVOKABLE void toggleMirror();
    Q_INVOKABLE void addMarker();
    Q_INVOKABLE void removeMarker(const QString& id);
    Q_INVOKABLE void freezeFrame() { deriveVideo(false); }
    Q_INVOKABLE void reverseClip() { deriveVideo(true); }
    Q_INVOKABLE void duplicate();
    Q_INVOKABLE void remove();
    Q_INVOKABLE void removeConfirmed(bool keepGap);
    bool snapping() const { return snapping_; }
    Q_INVOKABLE void toggleSnapping();
    Q_INVOKABLE void moveClip(const QString& id, int start, bool bypassSnap = false);
    Q_INVOKABLE void trimClip(const QString& id, int left, int right, bool pinOrphans = false,
                              bool bypassSnap = false);
    Q_INVOKABLE void toggleVisibility(const QString& track);
    Q_INVOKABLE void toggleLock(const QString& track);
    QString activeTrack() const;
    Q_INVOKABLE QString trackLabel(const QString& track) const;
    Q_INVOKABLE void selectTrack(const QString& track);
    Q_INVOKABLE void addTrack();
    Q_INVOKABLE void removeTrack(const QString& track, bool confirmed = false);
    Q_INVOKABLE void moveToTrack(const QString& id, const QString& track, int start);
    Q_INVOKABLE void addPictureInPicture(const QString& id);
    Q_INVOKABLE void linkAudio();
    Q_INVOKABLE void appendAssets(const QStringList& ids, const QString& track, bool audioOnly = false);
    Q_INVOKABLE void addAsset(const QString& id, const QString& track, int frame, bool audioOnly = false);
    Q_INVOKABLE void removeAsset(const QString& id);
    Q_INVOKABLE bool editBin(const QString& previous, const QString& name);
    Q_INVOKABLE bool organizeAsset(const QString& id, const QString& bin,
                                   const QString& keywords, bool favorite);
    Q_INVOKABLE void relinkAsset(const QString& id, const QUrl& source);
    Q_INVOKABLE void revealAsset(const QString& id);
    Q_INVOKABLE void addCaption(const QString& text);
    Q_INVOKABLE void editCaption(const QString& id, const QString& text);
    Q_INVOKABLE void addSticker(const QString& symbol);
    Q_INVOKABLE void adjust(const QString& field, const QVariant& value, bool commit);
    Q_INVOKABLE void resetGroup(const QString& group);
    Q_INVOKABLE void applyPreset(const QString& category, const QString& id);
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE void importFiles(const QList<QUrl>& urls, const QString& group, const QString& bin = {});
    Q_INVOKABLE void importFolder(const QUrl& folder, const QString& group, const QString& bin = {});
    Q_INVOKABLE void dropFiles(const QList<QUrl>& urls, const QString& track, int frame);
    Q_INVOKABLE bool snapshot(const QUrl& destination);
    Q_INVOKABLE bool importSubtitles(const QUrl& source);
    Q_INVOKABLE bool exportMp4(const QUrl& destination, int shortSide, int quality, bool markedOnly = false);
    Q_INVOKABLE bool exportSubtitles(const QUrl& destination, bool markedOnly = false);
    Q_INVOKABLE void cancelJob();
    Q_INVOKABLE void notify(const QString& message);

signals:
    void performanceChanged();
    void documentChanged();
    void assetsChanged();
    void assetsImported(const QString& group, const QString& firstId);
    void selectionChanged();
    void frameChanged();
    void playingChanged();
    void mutedChanged();
    void snappingChanged();
    void pictureChanged();
    void sourceChanged();
    void sourceRangeChanged();
    void timelineRangeChanged();
    void jobChanged();
    void statusChanged();
    void toolsChanged();
    void projectsChanged();
    void notification(const QString& message);
    void confirmRemoval(int count);
    void confirmTrackRemoval(const QString& track, int count);
    void activeTrackChanged();
    void trackAdded(const QString& track);
    void confirmTrim(const QString& id, int left, int right, bool bypassSnap);
    void projectOpened();

private:
    using Document = studio::Document;
    bool create(Document next, const QString& directory, bool sample);
    void adopt(Document next, studio::Library library);
    bool commit(Document next, const QString& operation);
    void refresh(bool reloadPlayer = true);
    void convertRange(de::Rational previous);
    void replay(QList<Document>& from, QList<Document>& to, const QString& name);
    void refreshPlayer();
    void toggleTrack(const QString& track, const QString& field);
    void discardAdjustment();
    std::optional<de::SequenceClip> editable(const QString& id);
    bool accept(const de::Result<de::Uuid>& result);
    void beginImport(const QList<QUrl>& urls, const QString& group, const QString& track, int frame,
                     const QString& relinkId = {}, const QString& bin = {});
    void finishRelink(const de::media::ImportBatch& batch);
    bool insert(Document& next, const studio::Asset& asset, const QString& track, int frame,
                int sourceIn = 0, int sourceOut = -1, bool audioOnly = false);
    QString targetRow(const QString& preferred) const;
    QString activeTrack_;
    void finishImport();
    void deriveVideo(bool reverse);
    void finishDerived();
    void finishExport();
    de::media::Progress beginJob(const QString& name);
    void endJob();

    const QString projectsRoot_;
    QSettings preferences_;
    QVariantMap performance_;
    QString cacheDirectory(const QString& root) const;
    QString cacheDirectory() const;
    void bindCache();
    QStringList cacheFiles(const QString& directory) const;
    bool prepareCache();
    void initializeCache();
    bool snapping_{true};
    Document document_;
    studio::Library library_;
    studio::MediaTools tools_;
    StudioPlayer player_;
    QList<Document> undo_;
    QList<Document> redo_;
    QVariantList assetList_;
    QVariantList clipList_;
    QString source_;
    int sourceIn_{0};
    int sourceOut_{0};
    int timelineIn_{0};
    int timelineOut_{-1};
    QString saveTime_;
    QString status_;
    QString lastOutput_;
    QString pendingFolder_;
    QVariantList projects_;
    std::optional<Document> adjustment_;
    QString job_;
    QString relinkId_;
    int progress_{0};
    de::media::CancelFlag cancel_;
    QFutureWatcher<de::media::ImportBatch> importer_;
    QFutureWatcher<de::media::ImportBatch> derived_;
    QString derivedClip_;
    int derivedFrame_{0};
    bool reversing_{false};
    QFutureWatcher<QString> exporter_;
    QString importGroup_;
    QString importBin_;
    QString dropTrack_;
    int dropFrame_{-1};
    QString exportPath_;
};
