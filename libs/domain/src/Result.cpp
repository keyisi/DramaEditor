#include "drama/Result.h"

namespace de {

const char* toWireCode(ErrorCode code) {
    switch (code) {
        case ErrorCode::ValidationFailed: return "VALIDATION_FAILED";
        case ErrorCode::NotFound: return "NOT_FOUND";
        case ErrorCode::Forbidden: return "FORBIDDEN";
        case ErrorCode::RevisionMismatch: return "REVISION_MISMATCH";
        case ErrorCode::AnchorConflict: return "ANCHOR_CONFLICT";
        case ErrorCode::ApprovalRequired: return "APPROVAL_REQUIRED";
        case ErrorCode::ApprovalDenied: return "APPROVAL_DENIED";
        case ErrorCode::IdempotencyConflict: return "IDEMPOTENCY_CONFLICT";
        case ErrorCode::SourceOffline: return "SOURCE_OFFLINE";
        case ErrorCode::SourceChanged: return "SOURCE_CHANGED";
        case ErrorCode::UnsupportedMedia: return "UNSUPPORTED_MEDIA";
        case ErrorCode::OutputExists: return "OUTPUT_EXISTS";
        case ErrorCode::Busy: return "BUSY";
        case ErrorCode::Internal: return "INTERNAL";
        case ErrorCode::NotImplemented: return "NOT_IMPLEMENTED";
    }
    return "INTERNAL";
}

}  // namespace de
