#include "drama/services/EditorService.h"

#include <algorithm>
#include <sstream>
#include <string>

#include "drama/TimeMath.h"
#include "drama/TimelineEditor.h"

namespace de {
namespace {

std::string describePlacement(const Placement& placement) {
    std::ostringstream os;
    if (const auto* p = std::get_if<PrimaryPlacement>(&placement)) {
        os << "primary:" << (p->beforeSegmentId ? p->beforeSegmentId->str() : "tail");
    } else {
        const auto& c = std::get<ConnectedPlacement>(placement);
        os << "connected:" << c.anchor.hostId.str() << ',' << c.anchor.hostOffsetFrames
           << ',' << c.anchor.childOffsetFrames << ',' << c.zOrder;
    }
    return os.str();
}

// Canonical description of a command, used only for the idempotency digest.
// Deliberately excludes requestKey and approvalId (spec section 7).
std::string describeCommand(const EditCommand& command) {
    return std::visit(
        [](const auto& cmd) -> std::string {
            using T = std::decay_t<decltype(cmd)>;
            std::ostringstream os;
            if constexpr (std::is_same_v<T, AddClipCommand>) {
                os << "add_clip|" << cmd.assetId.str() << '|' << cmd.streamIndex << '|'
                   << cmd.sourceIn << '|' << cmd.sourceLength << '|'
                   << cmd.roleId.str() << '|' << describePlacement(cmd.placement);
            } else if constexpr (std::is_same_v<T, InsertGapCommand>) {
                os << "insert_gap|"
                   << (cmd.beforeSegmentId ? cmd.beforeSegmentId->str() : "tail") << '|'
                   << cmd.lengthFrames;
            } else if constexpr (std::is_same_v<T, MoveClipCommand>) {
                os << "move_clip|" << cmd.clipId.str() << '|'
                   << describePlacement(cmd.placement);
            } else if constexpr (std::is_same_v<T, TrimClipCommand>) {
                os << "trim_clip|" << cmd.clipId.str() << '|' << cmd.sourceIn << '|'
                   << cmd.sourceLength << '|' << cmd.timelineLength;
                for (const auto& r : cmd.reanchor) {
                    os << "|re:" << r.clipId.str() << ',' << r.anchor.hostId.str() << ','
                       << r.anchor.hostOffsetFrames << ',' << r.anchor.childOffsetFrames;
                }
            } else if constexpr (std::is_same_v<T, SplitClipCommand>) {
                os << "split_clip|" << cmd.clipId.str() << '|' << cmd.atProjectFrame;
            } else if constexpr (std::is_same_v<T, DeleteSegmentCommand>) {
                os << "delete_segment|" << cmd.clipId.str() << '|'
                   << static_cast<int>(cmd.policy);
                for (const auto& r : cmd.reanchor) {
                    os << "|re:" << r.clipId.str() << ',' << r.anchor.hostId.str() << ','
                       << r.anchor.hostOffsetFrames << ',' << r.anchor.childOffsetFrames;
                }
            } else if constexpr (std::is_same_v<T, SetClipAudioCommand>) {
                os << "set_clip_audio|" << cmd.clipId.str() << '|'
                   << (cmd.gainDb ? *cmd.gainDb : 999.0) << '|'
                   << (cmd.muted ? (*cmd.muted ? 1 : 0) : -1);
            } else if constexpr (std::is_same_v<T, EditCaptionCommand>) {
                const auto& caption = cmd.caption;
                os << "caption|" << cmd.remove << '|' << caption.id.str() << '|'
                   << caption.beginFrame << '|' << caption.endFrame << '|'
                   << caption.language.size() << ':' << caption.language << caption.text;
            } else if constexpr (std::is_same_v<T, ImportCaptionsCommand>) {
                os << "import_captions|" << cmd.cues.size();
                for (const auto& cue : cmd.cues)
                    os << '|' << cue.beginMs << '|' << cue.endMs << '|' << cue.text.size() << ':' << cue.text;
            } else if constexpr (std::is_same_v<T, RelinkMediaCommand>) {
                os << "relink_media|" << cmd.previous.str() << '|' << cmd.replacement.str() << '|'
                   << cmd.availableFrames << '|' << cmd.oldName.size() << ':' << cmd.oldName << cmd.newName;
            } else if constexpr (std::is_same_v<T, SetProjectInfoCommand>) {
                os << "project_info|" << cmd.width << '|' << cmd.height << '|' << cmd.name;
            } else {
                os << "unknown";
            }
            return os.str();
        },
        command);
}

EditReceipt makeReceipt(const ProjectState& before, const ProjectState& after,
                        const Impact& impact, std::int64_t revision,
                        std::int64_t historyId) {
    EditReceipt receipt;
    receipt.revision = revision;
    receipt.historyId = historyId;
    receipt.impact = impact;
    for (const auto& id : impact.changedClips) {
        if (!before.hasClip(id) && after.hasClip(id)) receipt.createdClips.push_back(id);
    }
    return receipt;
}

}  // namespace

Result<Uuid> EditorService::createProject(const Uuid& eventId, const std::string& name,
                                          Rational fps, int width, int height) {
    if (name.empty()) {
        return Result<Uuid>::err(ErrorCode::ValidationFailed, "项目名称不能为空", "name");
    }
    if (!isPositive(fps)) {
        return Result<Uuid>::err(ErrorCode::ValidationFailed, "帧率必须为正有理数", "fps");
    }
    ProjectEntry entry;
    entry.state.profile.projectId = Uuid::generate();
    entry.state.profile.eventId = eventId;
    entry.state.profile.name = name;
    entry.state.profile.fps = fps;
    entry.state.profile.width = width;
    entry.state.profile.height = height;
    entry.revision = 0;
    const Uuid id = entry.state.profile.projectId;
    projects_.emplace(id, std::move(entry));
    return Result<Uuid>::ok(id);
}

std::vector<ProjectProfile> EditorService::listProjects() const {
    std::vector<ProjectProfile> out;
    out.reserve(projects_.size());
    for (const auto& [id, entry] : projects_) {
        (void)id;
        out.push_back(entry.state.profile);
    }
    return out;
}

EditorService::ProjectEntry* EditorService::find(const Uuid& projectId) {
    const auto it = projects_.find(projectId);
    return it == projects_.end() ? nullptr : &it->second;
}

const EditorService::ProjectEntry* EditorService::find(const Uuid& projectId) const {
    const auto it = projects_.find(projectId);
    return it == projects_.end() ? nullptr : &it->second;
}

std::string EditorService::digest(const EditCommand& command,
                                  const WriteContext& context) {
    std::ostringstream os;
    os << context.principal.channel << '|' << context.principal.id << '|'
       << static_cast<int>(context.scope.type) << '|' << context.scope.id.str() << '|'
       << context.expectedRevision << '|' << describeCommand(command);
    return os.str();
}

Result<ProjectSnapshot> EditorService::read(const ProjectQuery& query,
                                            const Principal& principal) {
    (void)principal;  // P0: every principal may read the projects it can see.
    const ProjectEntry* entry = find(query.projectId);
    if (entry == nullptr) {
        return Result<ProjectSnapshot>::err(ErrorCode::NotFound, "项目不存在", "projectId");
    }
    ProjectSnapshot snapshot;
    snapshot.state = entry->state;
    snapshot.revision = entry->revision;
    return Result<ProjectSnapshot>::ok(std::move(snapshot));
}

Result<Impact> EditorService::preview(const EditCommand& command,
                                      const WriteContext& context) {
    const ProjectEntry* entry = find(context.scope.id);
    if (entry == nullptr) {
        return Result<Impact>::err(ErrorCode::NotFound, "项目不存在", "projectId");
    }
    return TimelineEditor::preview(entry->state, command);
}

Result<EditReceipt> EditorService::execute(const EditCommand& command,
                                           const WriteContext& context) {
    ProjectEntry* entry = find(context.scope.id);
    if (entry == nullptr) {
        return Result<EditReceipt>::err(ErrorCode::NotFound, "项目不存在", "projectId");
    }
    if (context.requestKey.isNil()) {
        return Result<EditReceipt>::err(ErrorCode::ValidationFailed,
                                        "写入必须携带请求键（requestId）", "requestId");
    }

    const std::string requestDigest = digest(command, context);

    // 1. Deduplication first: a retry after a dropped connection must return the
    //    original receipt, not fail on a revision that this very call advanced.
    const auto dup = entry->idempotency.find(context.requestKey);
    if (dup != entry->idempotency.end()) {
        if (dup->second.requestDigest == requestDigest) {
            return Result<EditReceipt>::ok(dup->second.receipt);
        }
        return Result<EditReceipt>::err(ErrorCode::IdempotencyConflict,
                                        "同一请求键对应不同参数", "requestId");
    }

    // 2. Revision gate.
    if (context.expectedRevision != entry->revision) {
        Error error;
        error.code = ErrorCode::RevisionMismatch;
        error.message = "项目已被修改，请重新读取后再提交";
        error.currentRevision = entry->revision;
        error.retryable = false;
        return Result<EditReceipt>::err(std::move(error));
    }

    // 3. Apply to a copy through the domain kernel.
    ProjectState working = entry->state;
    auto applied = TimelineEditor::apply(working, command);
    if (!applied) return Result<EditReceipt>::err(applied.error());

    Impact impact = applied.take();
    if (impact.changedClips.empty()) {
        const auto historyId = entry->applied == 0 ? 0 : entry->history[entry->applied - 1].id;
        EditReceipt receipt = makeReceipt(entry->state, working, impact, entry->revision,
                                          historyId);
        entry->idempotency.emplace(context.requestKey, IdempotencyRecord{requestDigest, receipt});
        return Result<EditReceipt>::ok(std::move(receipt));
    }
    const ProjectState before = entry->state;

    // 4. Commit: history, revision, dedup record. A new edit drops the redo
    //    branch (spec section 4).
    HistoryEntry history;
    history.id = nextHistoryId_++;
    history.before = before;
    history.after = working;
    history.authorChannel = context.principal.channel;
    history.authorId = context.principal.id;

    entry->history.resize(entry->applied);
    entry->history.push_back(history);
    entry->applied = entry->history.size();
    entry->state = std::move(working);
    ++entry->revision;

    EditReceipt receipt = makeReceipt(before, entry->state, impact, entry->revision,
                                      history.id);
    entry->idempotency[context.requestKey] = IdempotencyRecord{requestDigest, receipt};
    return Result<EditReceipt>::ok(receipt);
}

Result<EditReceipt> EditorService::historyStep(const Uuid& projectId,
                                               HistoryDirection direction,
                                               std::int64_t expectedHistoryId,
                                               const WriteContext& context) {
    ProjectEntry* entry = find(projectId);
    if (entry == nullptr) {
        return Result<EditReceipt>::err(ErrorCode::NotFound, "项目不存在", "projectId");
    }
    if (context.expectedRevision != entry->revision) {
        Error error;
        error.code = ErrorCode::RevisionMismatch;
        error.message = "项目已被修改，撤销/重做前请重新读取";
        error.currentRevision = entry->revision;
        return Result<EditReceipt>::err(std::move(error));
    }

    if (direction == HistoryDirection::Undo) {
        if (entry->applied == 0) {
            return Result<EditReceipt>::err(ErrorCode::ValidationFailed, "没有可撤销的操作");
        }
        const HistoryEntry& top = entry->history[entry->applied - 1];
        if (top.id != expectedHistoryId) {
            return Result<EditReceipt>::err(ErrorCode::RevisionMismatch,
                                            "历史顶项已变化，请重新读取", "expectedHistoryId");
        }
        entry->state = top.before;
        --entry->applied;
        ++entry->revision;
        EditReceipt receipt;
        receipt.revision = entry->revision;
        receipt.historyId = top.id;
        return Result<EditReceipt>::ok(receipt);
    }

    if (entry->applied >= entry->history.size()) {
        return Result<EditReceipt>::err(ErrorCode::ValidationFailed, "没有可重做的操作");
    }
    const HistoryEntry& next = entry->history[entry->applied];
    if (next.id != expectedHistoryId) {
        return Result<EditReceipt>::err(ErrorCode::RevisionMismatch,
                                        "重做项已变化，请重新读取", "expectedHistoryId");
    }
    entry->state = next.after;
    ++entry->applied;
    ++entry->revision;
    EditReceipt receipt;
    receipt.revision = entry->revision;
    receipt.historyId = next.id;
    return Result<EditReceipt>::ok(receipt);
}

}  // namespace de
