#include "MicroTest.h"

#include <filesystem>
#include <fstream>
#include <system_error>

#include "drama/TimelineEditor.h"
#include "drama/SequenceEdit.h"
#include "drama/services/SavedPrimaryEdit.h"
#include "drama/storage/SqliteProjectRepository.h"

namespace {

namespace fs = std::filesystem;

struct TemporaryLibrary {
    fs::path path = fs::temp_directory_path() / ("drama-test-" + de::Uuid::generate().str());

    TemporaryLibrary() { MT_CHECK(fs::create_directory(path)); }
    ~TemporaryLibrary() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
};

de::StoredProject exampleProject(const fs::path& path) {
    std::ofstream fixture(path, std::ios::binary);
    fixture << "storage fixture";
    fixture.close();
    MT_CHECK(static_cast<bool>(fixture));
    de::StoredProject project;
    project.state.profile.projectId = de::Uuid::generate();
    project.state.profile.eventId = de::Uuid::generate();
    project.state.profile.name = "示例项目";
    project.state.profile.fps = {30, 1};
    const auto assetId = de::Uuid::generate();
    de::AddClipCommand first;
    first.assetId = assetId;
    first.sourceIn = 15;
    first.sourceLength = 6;
    const auto inserted = de::TimelineEditor::apply(project.state, first);
    MT_CHECK(inserted.isOk());
    de::AddClipCommand second = first;
    second.sourceIn = 2;
    second.sourceLength = 10;
    second.placement = de::PrimaryPlacement{inserted.value().changedClips.at(0)};
    MT_CHECK(de::TimelineEditor::apply(project.state, second).isOk());
    project.revision = 2;
    project.assets.push_back({assetId, path});
    return project;
}

}  // namespace

MT_TEST(storage_round_trip_preserves_revision_and_relative_asset) {
    TemporaryLibrary temporary;
    const auto library = temporary.path / fs::path(u8"视频 库.dramalib");
    de::Uuid projectId;
    de::Uuid libraryId;
    {
        auto opened = de::SqliteProjectRepository::open({library, true});
        MT_CHECK(opened.isOk());
        auto& repository = opened.value();
        libraryId = repository.manifest().value().libraryId;
        MT_CHECK(!libraryId.isNil());
        const auto project = exampleProject(library / "external-reference.mkv");
        projectId = project.state.profile.projectId;
        MT_CHECK(repository.saveSnapshot(project, "create", "{}", "{}", "test").isOk());
    }
    const auto moved = temporary.path / "moved.dramalib";
    fs::rename(library, moved);
    auto reopened = de::SqliteProjectRepository::open({moved, false, true});
    MT_CHECK(reopened.isOk());
    auto& repository = reopened.value();
    MT_CHECK(repository.manifest().value().libraryId == libraryId);
    MT_CHECK(fs::is_regular_file(moved / "manifest.json"));
    const auto listed = repository.listProjects();
    MT_CHECK(listed.isOk());
    MT_EQ(listed.value().size(), std::size_t{1});
    MT_CHECK(listed.value().front().id == projectId);
    MT_EQ(listed.value().front().name, std::string("示例项目"));
    MT_EQ(listed.value().front().revision, std::int64_t{2});
    const auto loaded = repository.loadSnapshot(projectId);
    MT_CHECK(loaded.isOk());
    MT_EQ(loaded.value().revision, std::int64_t{2});
    MT_EQ(loaded.value().state.profile.name, std::string("示例项目"));
    MT_EQ(loaded.value().state.primary.at(0).media.sourceIn, std::int64_t{2});
    MT_EQ(loaded.value().state.primary.at(1).media.sourceIn, std::int64_t{15});
    MT_CHECK(loaded.value().assets.at(0).path == fs::canonical(moved / "external-reference.mkv"));
    MT_CHECK(!repository.saveSnapshot(loaded.value(), "edit", "{}", "{}", "test").isOk());
}

MT_TEST(storage_full_sequence_reopens_with_studio_changes_and_unused_media) {
    TemporaryLibrary temporary;
    auto opened = de::SqliteProjectRepository::open({temporary.path / "studio.dramalib", true});
    MT_CHECK(opened.isOk());
    auto& repository = opened.value();
    auto project = exampleProject(temporary.path / "main.mkv");
    const auto spare = temporary.path / "spare.mp4";
    std::ofstream(spare) << "file";
    project.assets.push_back({de::Uuid::generate(), spare});
    const auto music = de::SequenceEdit::add(project.state, de::Lane::Music,
        {project.assets.front().id, 0, 0, 15}, "音乐", 2);
    MT_CHECK(music);
    MT_CHECK(de::SequenceEdit::caption(project.state, {}, "城市", 2, 12));
    MT_CHECK(de::SequenceEdit::retime(project.state, de::SequenceEdit::clips(project.state).front(), 2.0));
    const auto id = project.state.profile.projectId;
    const std::string settings = R"({"settings":{"contrast":22}})";
    MT_CHECK(repository.saveSnapshot(project, "studio.edit", settings, "{}", "ui"));
    auto loaded = repository.loadSnapshot(id);
    MT_CHECK(loaded);
    MT_EQ(loaded.value().assets.size(), std::size_t{2});
    MT_EQ(loaded.value().state.captions.at(0).text, std::string("城市"));
    MT_EQ(loaded.value().state.connected.at(0).zOrder, -1);
    MT_EQ(loaded.value().state.primary.at(0).lengthFrames, 5);
    MT_EQ(loaded.value().state.primary.at(0).media.sourceLength, 10);
    MT_EQ(loaded.value().workspaceData, settings);
    ++project.revision;
    MT_CHECK(!repository.saveSnapshot(project, "legacy", "{}", "{}", "ui"));
    project.state.connected.clear();
    project.state.captions.clear();
    MT_CHECK(repository.saveSnapshot(project, "studio.remove", "{}", settings, "ui", 2));
    MT_CHECK(repository.loadSnapshot(id).value().state.connected.empty());
    MT_CHECK(repository.loadSnapshot(id).value().state.captions.empty());
}

MT_TEST(storage_rolls_back_failed_replacement_and_rejects_stale_revision) {
    TemporaryLibrary temporary;
    auto opened = de::SqliteProjectRepository::open({temporary.path / "library.dramalib", true});
    MT_CHECK(opened.isOk());
    auto& repository = opened.value();
    auto project = exampleProject(temporary.path / "outside.mkv");
    const auto projectId = project.state.profile.projectId;
    const auto missing = repository.saveSnapshot(project, "edit", "{}", "{}", "test", 1);
    MT_CHECK(!missing.isOk());
    MT_CHECK(missing.error().code == de::ErrorCode::NotFound);
    MT_CHECK(!repository.currentRevision(projectId).isOk());
    MT_CHECK(repository.saveSnapshot(project, "create", "{}", "{}", "test").isOk());
    const auto stale = repository.saveSnapshot(project, "stale", "{}", "{}", "test");
    MT_CHECK(!stale.isOk());
    MT_CHECK(stale.error().code == de::ErrorCode::RevisionMismatch);
    ++project.revision;
    const auto originalId = project.state.primary.at(1).media.assetId;
    project.state.primary.at(1).media.assetId = de::Uuid::generate();
    MT_CHECK(!repository.saveSnapshot(project, "broken", "{}", "{}", "test").isOk());
    const auto unchanged = repository.loadSnapshot(projectId);
    MT_CHECK(unchanged.isOk());
    MT_EQ(unchanged.value().revision, std::int64_t{2});
    MT_EQ(unchanged.value().state.primary.size(), std::size_t{2});
    project.state.primary.at(1).media.assetId = originalId;
    project.state.profile.name = "updated";
    MT_CHECK(repository.save(project.state, project.revision, "edit", "{}", "{}", "test").isOk());
    MT_EQ(repository.currentRevision(projectId).value(), std::int64_t{3});
    MT_EQ(repository.load(projectId).value().profile.name, std::string("updated"));
}

MT_TEST(storage_import_persists_asset_and_clip_and_rejects_stale_revision) {
    TemporaryLibrary temporary;
    const auto library = temporary.path / "library.dramalib";
    const auto source = temporary.path / fs::path(u8"导入 样片.mkv");
    const auto staleSource = temporary.path / "stale-import.mkv";
    for (const auto& path : {source, staleSource}) {
        std::ofstream fixture(path, std::ios::binary);
        fixture << "storage fixture";
        fixture.close();
        MT_CHECK(static_cast<bool>(fixture));
    }

    de::StoredProject project;
    const auto projectId = de::Uuid::generate();
    project.state.profile.projectId = projectId;
    project.state.profile.eventId = de::Uuid::generate();
    project.state.profile.name = "Import fixture";
    project.state.profile.fps = {30, 1};
    project.revision = 1;
    constexpr std::int64_t frames = 24;
    de::Uuid clipId;
    de::Uuid assetId;
    {
        auto opened = de::SqliteProjectRepository::open({library, true});
        MT_CHECK(opened.isOk());
        auto& repository = opened.value();
        MT_CHECK(repository.saveSnapshot(project, "create", "{}", "{}", "test").isOk());

        const de::Principal principal{"test", "Import regression", "ui"};
        const auto imported = de::appendImportedMedia(repository, project.state, project.revision,
                                                       source, frames, principal);
        MT_CHECK(imported.isOk());
        MT_EQ(imported.value().revision, std::int64_t{2});
        MT_EQ(imported.value().state.primary.size(), std::size_t{1});
        const auto& segment = imported.value().state.primary.front();
        clipId = segment.id;
        assetId = segment.media.assetId;
        MT_CHECK(!clipId.isNil() && !assetId.isNil());

        const auto stale = de::appendImportedMedia(repository, project.state, project.revision,
                                                    staleSource, frames, principal);
        MT_CHECK(!stale.isOk());
        MT_CHECK(stale.error().code == de::ErrorCode::RevisionMismatch);
    }

    auto reopened = de::SqliteProjectRepository::open({library, false, true});
    MT_CHECK(reopened.isOk());
    const auto saved = reopened.value().loadSnapshot(projectId);
    MT_CHECK(saved.isOk());
    MT_EQ(saved.value().revision, std::int64_t{2});
    MT_EQ(saved.value().assets.size(), std::size_t{1});
    MT_CHECK(saved.value().assets.front().id == assetId);
    MT_CHECK(saved.value().assets.front().path == fs::canonical(source));
    MT_EQ(saved.value().state.primary.size(), std::size_t{1});
    const auto& segment = saved.value().state.primary.front();
    MT_CHECK(segment.id == clipId && segment.media.assetId == assetId && !segment.isGap());
    MT_EQ(segment.media.sourceIn, std::int64_t{0});
    MT_EQ(segment.media.sourceLength, frames);
    MT_EQ(segment.lengthFrames, frames);
}
