#include "drama/storage/SqliteProjectRepository.h"

#include <cmath>
#include <fstream>
#include <limits>
#include <memory>
#include <mutex>
#include <set>
#include <string_view>
#include <utility>

#include "drama/TimeMath.h"

#if defined(DRAMAEDITOR_WITH_SQLITE3)
#include <sqlite3.h>
#include "InitialSchema.h"
#endif

namespace de {
namespace fs = std::filesystem;

namespace {

template <typename T>
Result<T> unavailable() {
    return Result<T>::err(ErrorCode::NotImplemented, "本次构建未启用 SQLite");
}

#if defined(DRAMAEDITOR_WITH_SQLITE3)

constexpr int kSchemaVersion = 1;
constexpr auto kCreatedWith = "DramaEditor 0.1.0";
using Statement = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;

Statement prepare(sqlite3* db, const char* sql) {
    sqlite3_stmt* statement = nullptr;
    sqlite3_prepare_v2(db, sql, -1, &statement, nullptr);
    return Statement(statement, &sqlite3_finalize);
}

bool exec(sqlite3* db, const char* sql) {
    return sqlite3_exec(db, sql, nullptr, nullptr, nullptr) == SQLITE_OK;
}

class Transaction {
public:
    Transaction(sqlite3* db, const char* begin) : db_(db), active_(exec(db, begin)) {}
    ~Transaction() { if (active_) exec(db_, "ROLLBACK"); }
    explicit operator bool() const { return active_; }
    bool commit() {
        if (!active_ || !exec(db_, "COMMIT")) return false;
        active_ = false;
        return true;
    }

private:
    sqlite3* db_;
    bool active_;
};

bool bindValue(sqlite3_stmt* query, int index, std::string_view text) {
    return sqlite3_bind_text64(query, index, text.data() ? text.data() : "", text.size(),
                               SQLITE_TRANSIENT, SQLITE_UTF8) == SQLITE_OK;
}
bool bindValue(sqlite3_stmt* query, int index, std::int64_t value) {
    return sqlite3_bind_int64(query, index, value) == SQLITE_OK;
}
bool bindValue(sqlite3_stmt* query, int index, int value) {
    return sqlite3_bind_int(query, index, value) == SQLITE_OK;
}
bool bindValue(sqlite3_stmt* query, int index, double value) {
    return sqlite3_bind_double(query, index, value) == SQLITE_OK;
}
template <typename... Values>
bool write(sqlite3* db, const char* sql, const Values&... values) {
    auto statement = prepare(db, sql);
    int index = 0;
    return statement && (bindValue(statement.get(), ++index, values) && ...) &&
           sqlite3_step(statement.get()) == SQLITE_DONE;
}

template <typename T>
Result<T> dbError(sqlite3* db, const char* action) {
    const auto code = sqlite3_errcode(db);
    return Result<T>::err(code == SQLITE_BUSY || code == SQLITE_LOCKED ? ErrorCode::Busy
                                                                     : ErrorCode::Internal,
                          std::string(action) + "：" + sqlite3_errmsg(db));
}

std::string text(sqlite3_stmt* query, int column) {
    const auto* data = reinterpret_cast<const char*>(sqlite3_column_text(query, column));
    return data ? std::string(data, static_cast<std::size_t>(sqlite3_column_bytes(query, column)))
                : std::string{};
}

std::string utf8(const fs::path& path) {
    const auto bytes = path.generic_u8string();
    return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

std::optional<Uuid> id(sqlite3_stmt* query, int column) {
    const auto parsed = Uuid::parse(text(query, column));
    return parsed && !parsed->isNil() ? parsed : std::nullopt;
}

bool insideRelative(const fs::path& path) {
    return !path.empty() && !path.has_root_path() && *path.begin() != "..";
}

Result<LibraryManifest> readManifest(sqlite3* db) {
    auto query = prepare(db, "SELECT id, schema_major FROM libraries LIMIT 2");
    if (!query) return dbError<LibraryManifest>(db, "无法读取库标识");
    const auto step = sqlite3_step(query.get());
    if (step == SQLITE_DONE) return Result<LibraryManifest>::err(ErrorCode::NotFound, "库标识不存在");
    if (step != SQLITE_ROW) return dbError<LibraryManifest>(db, "无法读取库标识");
    const auto libraryId = id(query.get(), 0);
    if (!libraryId || sqlite3_column_int(query.get(), 1) != kSchemaVersion ||
        sqlite3_step(query.get()) != SQLITE_DONE) {
        return Result<LibraryManifest>::err(ErrorCode::ValidationFailed, "库标识或格式无效");
    }
    return Result<LibraryManifest>::ok({"dramalib", *libraryId, kSchemaVersion, kCreatedWith});
}

Result<void> writeManifestFile(const fs::path& directory, const LibraryManifest& manifest) {
    const auto target = directory / "manifest.json";
    std::error_code error;
    if (fs::is_regular_file(target, error)) return Result<void>::ok();
    const auto temp = directory / (".manifest-" + Uuid::generate().str() + ".tmp");
    std::ofstream output(temp, std::ios::binary);
    output << "{\"formatId\":\"dramalib\",\"libraryId\":\"" << manifest.libraryId.str()
           << "\",\"formatMajor\":1,\"createdWith\":\"" << kCreatedWith << "\"}\n";
    output.close();
    if (output) {
        fs::rename(temp, target, error);
        if (!error) return Result<void>::ok();
    }
    fs::remove(temp, error);
    return Result<void>::err(ErrorCode::Internal, "无法写入库清单");
}

bool validPrimary(const ProjectState& state) {
    const auto& profile = state.profile;
    if (profile.projectId.isNil() || profile.eventId.isNil() || profile.name.empty() ||
        !isPositive(profile.fps) || profile.width <= 0 || profile.height <= 0 ||
        profile.audioRate <= 0 || profile.colorSpec.empty()) return false;
    std::int64_t total = 0;
    for (const auto& segment : state.primary) {
        const auto length = segment.lengthFrames;
        if (segment.id.isNil() || length <= 0 || length > kMaxTimelineFrames - total ||
            !std::isfinite(segment.gainDb) || segment.gainDb < -60.0 || segment.gainDb > 12.0) return false;
        if (!segment.isGap() && (!segment.media.isSet() || segment.media.sourceIn < 0 ||
            segment.media.sourceLength <= 0 || segment.media.sourceIn > kMaxTimelineFrames - segment.media.sourceLength ||
            segment.media.streamIndex < 0)) return false;
        total += length;
    }
    return true;
}

bool validLayers(const ProjectState& state) {
    std::set<Uuid> ids;
    for (const auto& segment : state.primary) {
        if (!ids.insert(segment.id).second) return false;
    }
    for (const auto& child : state.connected) {
        const auto* host = state.findPrimary(child.hostId);
        if (!host || child.id.isNil() || !ids.insert(child.id).second ||
            child.hostOffsetFrames < 0 || child.hostOffsetFrames >= host->lengthFrames ||
            child.childOffsetFrames < 0 || child.childOffsetFrames >= child.lengthFrames ||
            child.lengthFrames <= 0 || child.lengthFrames > kMaxTimelineFrames ||
            !child.media.isSet() || child.media.streamIndex < 0 || child.media.sourceIn < 0 ||
            child.media.sourceLength <= 0 || child.media.sourceIn > kMaxTimelineFrames - child.media.sourceLength ||
            !std::isfinite(child.gainDb) || child.gainDb < -60.0 || child.gainDb > 12.0) return false;
        const auto start = state.connectedStart(child);
        if (!start || *start < 0 || *start > kMaxTimelineFrames - child.lengthFrames) return false;
    }
    for (const auto& marker : state.markers) {
        if (marker.id.isNil() || !ids.insert(marker.id).second || marker.frame < 0 ||
            marker.frame > kMaxTimelineFrames || marker.text.size() > 4096) return false;
    }
    std::int64_t end = 0;
    for (const auto& caption : state.captions) {
        if (caption.id.isNil() || !ids.insert(caption.id).second || caption.beginFrame < end ||
            caption.endFrame <= caption.beginFrame || caption.endFrame > kMaxTimelineFrames ||
            caption.text.empty() || caption.text.size() > 4096) return false;
        end = caption.endFrame;
    }
    return true;
}

constexpr auto kReadProject = R"sql(
SELECT event_id, name, revision, fps_num, fps_den, width, height, color_spec, audio_rate,
       EXISTS(SELECT 1 FROM roles WHERE project_id=p.id),
       (SELECT patch_forward FROM history h WHERE h.project_id=p.id AND h.revision=p.revision
        AND h.command_kind LIKE 'studio.%' ORDER BY h.id DESC LIMIT 1)
FROM projects p WHERE id=?1
)sql";

constexpr auto kReadSegments = R"sql(
SELECT s.id, s.kind, s.length_frames, s.asset_id, s.stream_index, s.source_in,
       s.source_length, s.role_id, s.gain_db, s.muted, s.name
FROM segments s
WHERE s.project_id=?1 ORDER BY s.ordinal
)sql";

constexpr auto kReadEventAssets = R"sql(
SELECT a.id, a.uri FROM assets a JOIN event_assets ea ON ea.asset_id=a.id
JOIN events e ON e.id=ea.event_id AND e.library_id=a.library_id
WHERE ea.event_id=?1 ORDER BY a.rowid
)sql";

constexpr auto kReadConnections = R"sql(
SELECT id, host_segment_id, host_offset_frames, child_offset_frames, asset_id, stream_index,
       source_in, source_length, length_frames, role_id, z_order, gain_db, muted, name
FROM connected_clips WHERE project_id=?1 ORDER BY rowid
)sql";

#endif
}  // namespace

struct SqliteProjectRepository::Impl {
#if defined(DRAMAEDITOR_WITH_SQLITE3)
    sqlite3* db{nullptr};
    fs::path directory;
    bool readOnly{false};
    std::mutex mutex;
    ~Impl() { if (db) sqlite3_close_v2(db); }
#endif
};

SqliteProjectRepository::SqliteProjectRepository(Impl* impl) : impl_(impl) {}
SqliteProjectRepository::SqliteProjectRepository(SqliteProjectRepository&& other) noexcept
    : impl_(std::exchange(other.impl_, nullptr)) {}

SqliteProjectRepository& SqliteProjectRepository::operator=(SqliteProjectRepository&& other) noexcept {
    if (this != &other) {
        delete impl_;
        impl_ = std::exchange(other.impl_, nullptr);
    }
    return *this;
}

SqliteProjectRepository::~SqliteProjectRepository() { delete impl_; }

Result<SqliteProjectRepository> SqliteProjectRepository::open(const OpenOptions& options) {
#if defined(DRAMAEDITOR_WITH_SQLITE3)
    using OpenResult = Result<SqliteProjectRepository>;
    if (options.libraryDirectory.empty() || (options.createIfMissing && options.readOnly)) {
        return OpenResult::err(ErrorCode::ValidationFailed, "库目录或打开模式无效");
    }
    std::error_code error;
    if (options.createIfMissing) fs::create_directories(options.libraryDirectory, error);
    const auto directory = error ? fs::path{} : fs::canonical(options.libraryDirectory, error);
    if (error || !fs::is_directory(directory, error)) {
        return OpenResult::err(ErrorCode::NotFound, "库目录不可用");
    }
    const auto dbPath = directory / "library.sqlite3";
    if (!options.createIfMissing && !fs::is_regular_file(dbPath, error)) {
        return OpenResult::err(ErrorCode::NotFound, "库数据库不存在");
    }
    auto impl = std::make_unique<Impl>();
    impl->directory = directory;
    impl->readOnly = options.readOnly;
    const int flags = (options.readOnly ? SQLITE_OPEN_READONLY : SQLITE_OPEN_READWRITE) |
                      (options.createIfMissing ? SQLITE_OPEN_CREATE : 0) | SQLITE_OPEN_FULLMUTEX;
    if (sqlite3_open_v2(utf8(dbPath).c_str(), &impl->db, flags, nullptr) != SQLITE_OK ||
        sqlite3_busy_timeout(impl->db, 5000) != SQLITE_OK ||
        !exec(impl->db, "PRAGMA foreign_keys=ON; PRAGMA trusted_schema=OFF")) {
        return OpenResult::err(ErrorCode::Internal, "无法打开库数据库");
    }
    if (!options.readOnly && !exec(impl->db, "PRAGMA journal_mode=WAL; PRAGMA synchronous=FULL")) {
        return dbError<SqliteProjectRepository>(impl->db, "无法配置库数据库");
    }
    SqliteProjectRepository repo(impl.release());
    auto migration = repo.migrate();
    if (!migration) return OpenResult::err(migration.error());
    const auto db = repo.impl_->db;
    if (options.createIfMissing && !write(db, R"sql(
        INSERT INTO libraries(id,name,created_at) SELECT ?1,'Local Library',datetime('now')
        WHERE NOT EXISTS(SELECT 1 FROM libraries)
        )sql", Uuid::generate().str())) return dbError<SqliteProjectRepository>(db, "无法初始化库标识");
    auto info = repo.manifest();
    if (!info) return OpenResult::err(info.error());
    if (options.createIfMissing) {
        auto written = writeManifestFile(directory, info.value());
        if (!written) return OpenResult::err(written.error());
    }
    return OpenResult::ok(std::move(repo));
#else
    (void)options;
    return unavailable<SqliteProjectRepository>();
#endif
}

Result<int> SqliteProjectRepository::migrate() {
#if defined(DRAMAEDITOR_WITH_SQLITE3)
    std::lock_guard lock(impl_->mutex);
    const auto db = impl_->db;
    Transaction transaction(db, impl_->readOnly ? "BEGIN" : "BEGIN IMMEDIATE");
    if (!transaction) return dbError<int>(db, "无法开启库迁移事务");
    auto query = prepare(db, "PRAGMA user_version");
    if (!query || sqlite3_step(query.get()) != SQLITE_ROW) return dbError<int>(db, "无法读取库版本");
    const int version = sqlite3_column_int(query.get(), 0);
    query.reset();
    if (version != kSchemaVersion) {
        if (version != 0 || impl_->readOnly) {
            return Result<int>::err(ErrorCode::ValidationFailed, "库的格式版本不受支持");
        }
        if (!exec(db, kInitialSchema) || !exec(db, "PRAGMA user_version=1")) {
            return dbError<int>(db, "无法应用初始迁移");
        }
    }
    if (!transaction.commit()) return dbError<int>(db, "无法提交库迁移");
    return Result<int>::ok(kSchemaVersion);
#else
    return unavailable<int>();
#endif
}

Result<LibraryManifest> SqliteProjectRepository::manifest() {
#if defined(DRAMAEDITOR_WITH_SQLITE3)
    std::lock_guard lock(impl_->mutex);
    return readManifest(impl_->db);
#else
    return unavailable<LibraryManifest>();
#endif
}

Result<ProjectState> SqliteProjectRepository::load(const Uuid& projectId) {
    auto result = loadSnapshot(projectId);
    if (!result) return Result<ProjectState>::err(result.error());
    return Result<ProjectState>::ok(std::move(result.value().state));
}

Result<std::vector<StoredProjectSummary>> SqliteProjectRepository::listProjects() {
    using Projects = std::vector<StoredProjectSummary>;
#if defined(DRAMAEDITOR_WITH_SQLITE3)
    std::lock_guard lock(impl_->mutex);
    auto query = prepare(impl_->db, "SELECT id,name,revision FROM projects ORDER BY name,id");
    if (!query) return dbError<Projects>(impl_->db, "无法读取项目列表");
    Projects projects;
    int row = SQLITE_ROW;
    while ((row = sqlite3_step(query.get())) == SQLITE_ROW) {
        const auto projectId = id(query.get(), 0);
        const auto revision = sqlite3_column_int64(query.get(), 2);
        if (!projectId || revision < 0) {
            return Result<Projects>::err(ErrorCode::ValidationFailed, "项目标识或修订无效");
        }
        projects.push_back({*projectId, text(query.get(), 1), revision});
    }
    if (row != SQLITE_DONE) return dbError<Projects>(impl_->db, "无法读取项目列表");
    return Result<Projects>::ok(std::move(projects));
#else
    return unavailable<Projects>();
#endif
}

Result<StoredProject> SqliteProjectRepository::loadSnapshot(const Uuid& projectId) {
#if defined(DRAMAEDITOR_WITH_SQLITE3)
    using SnapshotResult = Result<StoredProject>;
    std::lock_guard lock(impl_->mutex);
    const auto db = impl_->db;
    Transaction transaction(db, "BEGIN");
    if (!transaction) return dbError<StoredProject>(db, "无法读取项目快照");
    const auto projectKey = projectId.str();
    auto query = prepare(db, kReadProject);
    if (!query || !bindValue(query.get(), 1, projectKey)) return dbError<StoredProject>(db, "无法读取项目");
    const auto step = sqlite3_step(query.get());
    if (step == SQLITE_DONE) return SnapshotResult::err(ErrorCode::NotFound, "项目不存在");
    if (step != SQLITE_ROW) return dbError<StoredProject>(db, "无法读取项目");
    if (sqlite3_column_int(query.get(), 9) != 0) {
        return SnapshotResult::err(ErrorCode::UnsupportedMedia, "项目包含尚无法读取的时间线数据");
    }
    const auto eventId = id(query.get(), 0);
    if (!eventId) return SnapshotResult::err(ErrorCode::ValidationFailed, "事件标识无效");
    StoredProject project;
    project.revision = sqlite3_column_int64(query.get(), 2);
    project.workspaceData = text(query.get(), 10);
    project.state.profile = {projectId, *eventId, text(query.get(), 1),
        {sqlite3_column_int(query.get(), 3), sqlite3_column_int(query.get(), 4)},
        sqlite3_column_int(query.get(), 5), sqlite3_column_int(query.get(), 6),
        text(query.get(), 7), sqlite3_column_int(query.get(), 8)};
    query = prepare(db, kReadEventAssets);
    if (!query || !bindValue(query.get(), 1, eventId->str())) return dbError<StoredProject>(db, "无法读取事件素材");
    std::set<Uuid> assets;
    int row = SQLITE_ROW;
    while ((row = sqlite3_step(query.get())) == SQLITE_ROW) {
        const auto asset = id(query.get(), 0);
        const auto path = text(query.get(), 1);
        if (!asset || path.empty() || path.find('\0') != std::string::npos)
            return SnapshotResult::err(ErrorCode::ValidationFailed, "素材绑定无效");
        fs::path resolved(std::u8string(path.begin(), path.end()));
        if (!resolved.is_absolute()) {
            std::error_code error;
            resolved = fs::weakly_canonical(impl_->directory / resolved, error);
            if (error || !insideRelative(resolved.lexically_relative(impl_->directory)))
                return SnapshotResult::err(ErrorCode::ValidationFailed, "素材相对路径超出库目录");
        }
        assets.insert(*asset);
        project.assets.push_back({*asset, std::move(resolved)});
    }
    if (row != SQLITE_DONE) return dbError<StoredProject>(db, "无法读取素材列表");
    query = prepare(db, kReadSegments);
    if (!query || !bindValue(query.get(), 1, projectKey)) return dbError<StoredProject>(db, "无法读取主线");
    while ((row = sqlite3_step(query.get())) == SQLITE_ROW) {
        const auto clipId = id(query.get(), 0);
        const auto kind = text(query.get(), 1);
        if (!clipId || (kind != "clip" && kind != "gap")) {
            return SnapshotResult::err(ErrorCode::ValidationFailed, "片段标识或类型无效");
        }
        Segment segment;
        segment.id = *clipId;
        segment.kind = kind == "gap" ? SegmentKind::Gap : SegmentKind::Clip;
        segment.lengthFrames = sqlite3_column_int64(query.get(), 2);
        if (!segment.isGap()) {
            const auto assetId = id(query.get(), 3);
            if (!assetId || !assets.contains(*assetId)) {
                return SnapshotResult::err(ErrorCode::ValidationFailed, "素材绑定无效");
            }
            segment.media = {*assetId, sqlite3_column_int(query.get(), 4),
                             sqlite3_column_int64(query.get(), 5), sqlite3_column_int64(query.get(), 6)};
        }
        if (sqlite3_column_type(query.get(), 7) != SQLITE_NULL) {
            const auto roleId = id(query.get(), 7);
            if (!roleId) return SnapshotResult::err(ErrorCode::ValidationFailed, "角色标识无效");
            segment.roleId = *roleId;
        }
        segment.gainDb = sqlite3_column_double(query.get(), 8);
        segment.muted = sqlite3_column_int(query.get(), 9) != 0;
        segment.name = text(query.get(), 10);
        project.state.primary.push_back(std::move(segment));
    }
    if (row != SQLITE_DONE) return dbError<StoredProject>(db, "无法读取主线");
    query = prepare(db, kReadConnections);
    if (!query || !bindValue(query.get(), 1, projectKey)) return dbError<StoredProject>(db, "无法读取连接片段");
    while ((row = sqlite3_step(query.get())) == SQLITE_ROW) {
        const auto key = id(query.get(), 0);
        const auto host = id(query.get(), 1);
        const auto asset = id(query.get(), 4);
        if (!key || !host || !asset || !assets.contains(*asset))
            return SnapshotResult::err(ErrorCode::ValidationFailed, "连接片段引用无效");
        ConnectedClip clip;
        clip.id = *key;
        clip.hostId = *host;
        clip.hostOffsetFrames = sqlite3_column_int64(query.get(), 2);
        clip.childOffsetFrames = sqlite3_column_int64(query.get(), 3);
        clip.media = {*asset, sqlite3_column_int(query.get(), 5),
                      sqlite3_column_int64(query.get(), 6), sqlite3_column_int64(query.get(), 7)};
        clip.lengthFrames = sqlite3_column_int64(query.get(), 8);
        if (sqlite3_column_type(query.get(), 9) != SQLITE_NULL) {
            const auto role = id(query.get(), 9);
            if (!role) return SnapshotResult::err(ErrorCode::ValidationFailed, "无效角色");
            clip.roleId = *role;
        }
        clip.zOrder = sqlite3_column_int(query.get(), 10);
        clip.gainDb = sqlite3_column_double(query.get(), 11);
        clip.muted = sqlite3_column_int(query.get(), 12) != 0;
        clip.name = text(query.get(), 13);
        project.state.connected.push_back(std::move(clip));
    }
    if (row != SQLITE_DONE) return dbError<StoredProject>(db, "无法读取连接片段");
    query = prepare(db, "SELECT id,frame,text FROM markers WHERE project_id=?1 ORDER BY frame,rowid");
    if (!query || !bindValue(query.get(), 1, projectKey)) return dbError<StoredProject>(db, "无法读取标记");
    while ((row = sqlite3_step(query.get())) == SQLITE_ROW) {
        const auto key = id(query.get(), 0);
        if (!key) return SnapshotResult::err(ErrorCode::ValidationFailed, "标记标识无效");
        project.state.markers.push_back({*key, sqlite3_column_int64(query.get(), 1), text(query.get(), 2)});
    }
    if (row != SQLITE_DONE) return dbError<StoredProject>(db, "无法读取标记");
    query = prepare(db, "SELECT id,begin_frame,end_frame,language,text FROM captions WHERE project_id=?1 ORDER BY begin_frame");
    if (!query || !bindValue(query.get(), 1, projectKey)) return dbError<StoredProject>(db, "无法读取字幕");
    while ((row = sqlite3_step(query.get())) == SQLITE_ROW) {
        const auto key = id(query.get(), 0);
        if (!key) return SnapshotResult::err(ErrorCode::ValidationFailed, "字幕标识无效");
        project.state.captions.push_back({*key, sqlite3_column_int64(query.get(), 1),
            sqlite3_column_int64(query.get(), 2), text(query.get(), 3), text(query.get(), 4)});
    }
    if (row != SQLITE_DONE) return dbError<StoredProject>(db, "无法读取字幕");
    if (project.revision < 0 || !validPrimary(project.state) || !validLayers(project.state)) {
        return SnapshotResult::err(ErrorCode::ValidationFailed, "库中的主线数据无效");
    }
    if (!transaction.commit()) return dbError<StoredProject>(db, "无法结束快照读取");
    return SnapshotResult::ok(std::move(project));
#else
    (void)projectId;
    return unavailable<StoredProject>();
#endif
}

Result<void> SqliteProjectRepository::save(const ProjectState& state, std::int64_t revision,
                                           const std::string& commandKind, const std::string& patchForward,
                                           const std::string& patchBackward, const std::string& author,
                                           std::optional<std::int64_t> expectedRevision) {
    return saveSnapshot({state, revision, {}}, commandKind, patchForward, patchBackward, author, expectedRevision);
}

Result<void> SqliteProjectRepository::saveSnapshot(const StoredProject& project, const std::string& commandKind,
                                                   const std::string& patchForward, const std::string& patchBackward,
                                                   const std::string& author,
                                                   std::optional<std::int64_t> expectedRevision) {
#if defined(DRAMAEDITOR_WITH_SQLITE3)
    std::lock_guard lock(impl_->mutex);
    if (impl_->readOnly) return Result<void>::err(ErrorCode::Forbidden, "库以只读方式打开");
    if (!project.state.roles.empty())
        return Result<void>::err(ErrorCode::UnsupportedMedia, "暂不支持保存角色");
    if (!validPrimary(project.state) || !validLayers(project.state) ||
        project.revision < 0 || commandKind.empty() || author.empty()) {
        return Result<void>::err(ErrorCode::ValidationFailed, "待保存项目或修订无效");
    }
    const auto db = impl_->db;
    Transaction transaction(db, "BEGIN IMMEDIATE");
    if (!transaction) return dbError<void>(db, "无法开启项目保存事务");
    auto info = readManifest(db);
    if (!info) return Result<void>::err(info.error());
    const auto libraryId = info.value().libraryId.str();
    const auto& profile = project.state.profile;
    const auto projectId = profile.projectId.str();
    const auto eventId = profile.eventId.str();
    auto current = prepare(db, kReadProject);
    if (!current || !bindValue(current.get(), 1, projectId)) return dbError<void>(db, "无法读取原有修订");
    const auto step = sqlite3_step(current.get());
    if (step == SQLITE_ROW) {
        const auto revision = sqlite3_column_int64(current.get(), 2);
        if ((expectedRevision && revision != *expectedRevision) ||
            revision == std::numeric_limits<std::int64_t>::max() || project.revision != revision + 1) {
            return Result<void>::err(ErrorCode::RevisionMismatch, "待保存修订已过期或不连续");
        }
        if (text(current.get(), 0) != eventId || sqlite3_column_int(current.get(), 9) != 0) {
            return Result<void>::err(ErrorCode::UnsupportedMedia, "现有项目包含此保存路径无法更新的数据");
        }
        if (sqlite3_column_type(current.get(), 10) != SQLITE_NULL && !commandKind.starts_with("studio."))
            return Result<void>::err(ErrorCode::UnsupportedMedia, "请使用剪辑工作台编辑此项目，以保留调色和轨道参数");
        if (sqlite3_column_int(current.get(), 3) != profile.fps.num ||
            sqlite3_column_int(current.get(), 4) != profile.fps.den) {
            // Only a complete, revision-checked studio snapshot may replace the frame grid.
            if (!expectedRevision || (commandKind != "studio.projectSettings" &&
                commandKind != "studio.undo" && commandKind != "studio.redo"))
                return Result<void>::err(ErrorCode::ValidationFailed, "请通过项目设置转换时间基准");
        }
    } else if (step != SQLITE_DONE) {
        return dbError<void>(db, "无法读取原有修订");
    } else if (expectedRevision) {
        return Result<void>::err(ErrorCode::NotFound, "磁盘项目已不存在");
    }
    current.reset();
    if (!write(db, R"sql(
        INSERT INTO events(id,library_id,name,created_at) VALUES(?1,?2,'Local Event',datetime('now'))
        ON CONFLICT(id) DO NOTHING
        )sql", eventId, libraryId)) return dbError<void>(db, "无法保存事件");
    if (!write(db, R"sql(
        INSERT INTO projects(id,event_id,name,revision,fps_num,fps_den,width,height,color_spec,audio_rate,created_at)
        VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,datetime('now'))
        ON CONFLICT(id) DO UPDATE SET name=excluded.name,revision=excluded.revision,
        fps_num=excluded.fps_num,fps_den=excluded.fps_den,width=excluded.width,height=excluded.height,
        color_spec=excluded.color_spec,audio_rate=excluded.audio_rate
        )sql", projectId, eventId, profile.name, project.revision, profile.fps.num, profile.fps.den,
                 profile.width, profile.height, profile.colorSpec, profile.audioRate)) {
        return dbError<void>(db, "无法保存项目资料");
    }

    for (const auto& asset : project.assets) {
        std::error_code error;
        const auto canonical = fs::canonical(asset.path, error);
        if (asset.id.isNil() || !asset.path.is_absolute() || error || !fs::is_regular_file(canonical, error)) {
            return Result<void>::err(ErrorCode::SourceOffline, "素材文件不可用");
        }
        const auto relative = canonical.lexically_relative(impl_->directory);
        const auto uri = utf8(insideRelative(relative) ? relative : canonical);
        const auto bytes = fs::file_size(canonical, error);
        if (error || bytes > static_cast<std::uintmax_t>(std::numeric_limits<std::int64_t>::max())) {
            return Result<void>::err(ErrorCode::SourceOffline, "无法读取素材文件长度");
        }
        if (!write(db, R"sql(
            INSERT INTO assets(id,library_id,uri,byte_size,created_at)
            VALUES(?1,?2,?3,?4,datetime('now'))
            ON CONFLICT(id) DO UPDATE SET uri=excluded.uri,byte_size=excluded.byte_size
            WHERE assets.library_id=excluded.library_id AND assets.uri=excluded.uri
            )sql", asset.id.str(), libraryId, uri, static_cast<std::int64_t>(bytes)) || sqlite3_changes(db) != 1 ||
            !write(db, "INSERT OR IGNORE INTO event_assets(event_id,asset_id) VALUES(?1,?2)", eventId,
                   asset.id.str())) return dbError<void>(db, "无法保存素材绑定");
    }
    if (!write(db, "DELETE FROM markers WHERE project_id=?1", projectId) ||
        !write(db, "DELETE FROM captions WHERE project_id=?1", projectId) ||
        !write(db, "DELETE FROM connected_clips WHERE project_id=?1", projectId) ||
        !write(db, "DELETE FROM segments WHERE project_id=?1", projectId)) {
        return dbError<void>(db, "无法替换主线");
    }
    std::int64_t ordinal = 0;
    for (const auto& segment : project.state.primary) {
        const auto asset = segment.media.assetId.str();
        const auto role = segment.roleId.isNil() ? std::string{} : segment.roleId.str();
        if (!write(db, R"sql(
            INSERT INTO segments(id,project_id,ordinal,kind,asset_id,stream_index,source_in,source_length,
                                 length_frames,role_id,gain_db,muted,name)
            VALUES(?1,?2,?3,?4,NULLIF(?5,''),CASE WHEN ?4='clip' THEN ?6 END,
                   CASE WHEN ?4='clip' THEN ?7 END,CASE WHEN ?4='clip' THEN ?8 END,
                   ?9,NULLIF(?10,''),?11,?12,?13)
            )sql", segment.id.str(), projectId, ordinal++, segment.isGap() ? "gap" : "clip",
                   segment.isGap() ? std::string{} : asset, segment.media.streamIndex, segment.media.sourceIn,
                   segment.media.sourceLength, segment.lengthFrames, role, segment.gainDb,
                   static_cast<int>(segment.muted), segment.name)) return dbError<void>(db, "无法保存片段");
    }
    for (const auto& clip : project.state.connected) {
        if (!write(db, R"sql(
            INSERT INTO connected_clips(id,project_id,host_segment_id,host_offset_frames,child_offset_frames,
                asset_id,stream_index,source_in,source_length,length_frames,role_id,z_order,gain_db,muted,name)
            VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,NULLIF(?11,''),?12,?13,?14,?15)
            )sql", clip.id.str(), projectId, clip.hostId.str(), clip.hostOffsetFrames, clip.childOffsetFrames,
                   clip.media.assetId.str(), clip.media.streamIndex, clip.media.sourceIn, clip.media.sourceLength,
                   clip.lengthFrames, clip.roleId.isNil() ? std::string{} : clip.roleId.str(), clip.zOrder,
                   clip.gainDb, static_cast<int>(clip.muted), clip.name))
            return dbError<void>(db, "无法保存连接片段");
    }
    for (const auto& marker : project.state.markers) {
        if (!write(db, "INSERT INTO markers(id,project_id,frame,text) VALUES(?1,?2,?3,?4)",
                   marker.id.str(), projectId, marker.frame, marker.text))
            return dbError<void>(db, "无法保存标记");
    }
    for (const auto& caption : project.state.captions) {
        if (!write(db, R"sql(
            INSERT INTO captions(id,project_id,begin_frame,end_frame,language,text)
            VALUES(?1,?2,?3,?4,?5,?6)
            )sql", caption.id.str(), projectId, caption.beginFrame, caption.endFrame,
                   caption.language, caption.text)) return dbError<void>(db, "无法保存字幕");
    }
    if (!write(db, R"sql(
        INSERT INTO history(project_id,revision,command_kind,patch_forward,patch_backward,author,created_at)
        VALUES(?1,?2,?3,?4,?5,?6,datetime('now'))
        )sql", projectId, project.revision, commandKind, patchForward, patchBackward, author) ||
        !write(db, R"sql(
        INSERT INTO audit(actor,scope_id,action,revision,result,created_at)
        VALUES(?1,?2,?3,?4,'committed',datetime('now'))
        )sql", author, projectId, commandKind, project.revision) || !transaction.commit()) {
        return dbError<void>(db, "无法提交项目修订");
    }
    return Result<void>::ok();
#else
    (void)project;
    (void)commandKind;
    (void)patchForward;
    (void)patchBackward;
    (void)author;
    (void)expectedRevision;
    return unavailable<void>();
#endif
}

Result<std::int64_t> SqliteProjectRepository::currentRevision(const Uuid& projectId) {
#if defined(DRAMAEDITOR_WITH_SQLITE3)
    std::lock_guard lock(impl_->mutex);
    auto query = prepare(impl_->db, "SELECT revision FROM projects WHERE id=?1");
    if (!query || !bindValue(query.get(), 1, projectId.str())) return dbError<std::int64_t>(impl_->db, "无法读取修订");
    const auto step = sqlite3_step(query.get());
    if (step == SQLITE_DONE) return Result<std::int64_t>::err(ErrorCode::NotFound, "项目不存在");
    if (step != SQLITE_ROW) return dbError<std::int64_t>(impl_->db, "无法读取修订");
    return Result<std::int64_t>::ok(sqlite3_column_int64(query.get(), 0));
#else
    (void)projectId;
    return unavailable<std::int64_t>();
#endif
}

}  // namespace de
