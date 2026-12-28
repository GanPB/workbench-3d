#pragma once

#include <iosfwd>
#include <string>
#include <vector>

namespace wb {

class Document;

/// One autosave recovery snapshot: the serialized document and the path it was
/// originally opened or saved as (empty for an untitled document).
struct RecoverySnapshot {
    std::string snapshotPath;
    std::string originalPath;
};

/// Saves the document's geometry to a small, line-oriented text format:
/// polygons, loose edges, guide lines and text labels. Undo history is not
/// saved. Returns false and fills `error` when the stream cannot be written.
bool saveDocument(const Document& document, std::ostream& out, std::string* error = nullptr);

/// Replaces `document` with the contents of the stream. The file is parsed into
/// a temporary document first, so a malformed file leaves `document` untouched.
/// Returns false and fills `error` on bad input.
bool loadDocument(Document& document, std::istream& in, std::string* error = nullptr);

/// File-path convenience wrappers around the two functions above. `path` is
/// UTF-8, which is what QString::toStdString() produces; on Windows it is
/// converted to a wide path so a document under an accented name opens.
/// `saveDocumentFile` writes `<path>.tmp` and replaces the target with it, so an
/// interrupted save leaves the previous document whole.
bool saveDocumentFile(const Document& document, const std::string& path,
                      std::string* error = nullptr);
bool loadDocumentFile(Document& document, const std::string& path,
                      std::string* error = nullptr);

/// The recovery snapshot file for `originalPath` inside `directory`. The name is
/// derived from the path so a document keeps one snapshot across sessions and
/// never touches the user's own file.
std::string recoverySnapshotPath(const std::string& directory,
                                 const std::string& originalPath);

/// Writes a recovery snapshot of `document` for `originalPath` into `directory`
/// (creating the directory when needed), beside a small metadata file naming the
/// original path. The user's document file is not touched. Returns false and
/// fills `error` on failure.
bool writeRecoverySnapshot(const Document& document, const std::string& directory,
                           const std::string& originalPath, std::string* error = nullptr);

/// Removes the snapshot and metadata for `originalPath`. Succeeds when nothing is
/// left behind (including when no snapshot existed).
bool clearRecoverySnapshot(const std::string& directory, const std::string& originalPath);

/// Every recovery snapshot in `directory` that has both its snapshot file and
/// metadata file, sorted by original path. Malformed snapshot contents are still
/// listed; loading them refuses safely.
std::vector<RecoverySnapshot> findRecoverySnapshots(const std::string& directory);

/// Loads a recovery snapshot into `document`, replacing it only when the snapshot
/// parses cleanly. A malformed snapshot returns false and leaves the document
/// untouched.
bool loadRecoverySnapshot(const RecoverySnapshot& snapshot, Document& document,
                          std::string* error = nullptr);

/// Deletes one snapshot and its metadata file (the user's original file is never
/// touched).
void removeRecoverySnapshot(const RecoverySnapshot& snapshot);

}  // namespace wb
