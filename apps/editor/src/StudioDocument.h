#pragma once

#include "StudioMedia.h"
#include "drama/SequenceEdit.h"
#include "drama/storage/SqliteProjectRepository.h"
#include <QMap>
#include <QSet>
#include <QUrl>
#include <optional>
#include <utility>

namespace studio {

using de::media::Asset;
using de::media::Composition;
using de::media::Layer;
using de::media::MediaTools;

QString key(const de::Uuid& id);
de::Uuid uuid(const QString& value);
int trackDepth(const QString& name);
inline constexpr int kMaxTrackNumber = 99;
QVariantMap defaultTracks();
QString samplePath();
inline constexpr int kMinimumScale = 10;
inline constexpr int kMaximumScale = 300;
inline constexpr int kStickerScale = 24;
static_assert(kMinimumScale <= kStickerScale && kStickerScale <= kMaximumScale);
bool validSetting(const QString& name, const QVariant& value);

struct AssetNotes {
    QString bin;
    QStringList keywords;
    bool favorite{false};
    bool operator==(const AssetNotes&) const = default;
};

bool validLabel(const QString& value);

struct Document {
    de::ProjectState state;
    QList<Asset> assets;
    QStringList bins;
    QHash<QString, AssetNotes> notes;
    QMap<QString, QVariantMap> settings;
    QVariantMap tracks{defaultTracks()};
    // Workspace rows are independent of the engine's primary, media and title types.
    QHash<QString, QString> rows;
    QString rowFor(const de::SequenceClip& clip) const;
    QString selected;
    QStringList multiSelected; // Transient selection, retained by undo but never serialized.
    int cursor{0};
    bool sample{false};

    bool configured{false};
    QString preset{QStringLiteral("自定义")};
    de::Rational pixelAspect{1, 1};
    QString fieldOrder{"progressive"};
    QString display{"timecode"};
    QVariantMap projectSettings() const;
    QString configure(const QVariantMap& input);
    int duration() const;
    const Asset* asset(const QString& id) const;
    std::optional<de::SequenceClip> clip(const QString& id) const;
    bool locked(const QString& track) const;
    QStringList trackOrder() const;
    QVariantMap parameters(const de::SequenceClip& item) const;
    Composition composition() const;
    QVariantList clipList() const;
    QVariantList assetList() const;
    QByteArray metadata() const;
    QString fromStored(const de::StoredProject& stored, const QString& directory);
    QString addSamples(const QString& directory, bool createTimeline);
    static Document blank(const QString& name);
};

class Library {
public:
    Library() = default;
    explicit Library(QString path) : directory(std::move(path)) {}
    QString directory;
    qint64 revision{-1};
    QString save(const Document& document, const QString& operation, const QByteArray& before = {});
    QString load(const QString& folder, const QString& project, Document& target);
    QString checkRevision(const Document& document) const;

private:
    QSet<QString> knownAssets_;
};

} // namespace studio
