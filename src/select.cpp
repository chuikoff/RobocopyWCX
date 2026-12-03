#include "select.h"

#include "paths.h"

namespace {

std::wstring NormalizeRel(std::wstring rel) {
    ForceBackslash(rel);
    while (rel.size() >= 2 && rel[0] == L'.' && rel[1] == L'\\') rel.erase(0, 2);
    while (!rel.empty() && rel.front() == L'\\') rel.erase(rel.begin());
    return rel;
}

std::wstring DirectoryPrefix(const Entry& entry) {
    if (!entry.directory) return {};
    std::wstring rel = entry.rel;
    if (rel.empty() || rel.back() != L'\\') rel.push_back(L'\\');
    return rel;
}

bool UnderDirectory(const Entry& entry, const std::wstring& prefix) {
    if (prefix.empty() || (entry.directory && EqualInvariant(DirectoryPrefix(entry), prefix))) return false;
    return StartsWithInvariant(entry.rel, prefix);
}

std::wstring RelativePlacement(const std::wstring& relNoSlash, bool savePaths) {
    if (savePaths) return relNoSlash;
    return BaseName(relNoSlash);
}

}  // namespace

std::vector<Entry> ParseAddList(const wchar_t* addList) {
    std::vector<Entry> entries;
    if (!addList) return entries;
    const wchar_t* cursor = addList;
    size_t guard = 0;
    while (*cursor && guard < 1000000) {
        std::wstring rel = NormalizeRel(cursor);
        const size_t len = wcslen(cursor);
        guard += len + 1;
        cursor += len + 1;
        if (rel.empty() || rel == L"." || rel == L"..") continue;
        Entry entry;
        entry.directory = !rel.empty() && rel.back() == L'\\';
        entry.rel = std::move(rel);
        entries.push_back(std::move(entry));
    }
    return entries;
}

void MarkDirectories(std::vector<Entry>& entries, const std::wstring& srcRoot) {
    for (auto& entry : entries) {
        if (entry.directory) {
            if (entry.rel.back() != L'\\') entry.rel.push_back(L'\\');
            continue;
        }
        const std::wstring full = IsAbsolutePath(entry.rel) ? entry.rel : JoinPath(srcRoot, entry.rel);
        const DWORD attr = GetFileAttributesW(ToExtended(FullPath(full)).c_str());
        if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) {
            entry.directory = true;
            if (entry.rel.back() != L'\\') entry.rel.push_back(L'\\');
        }
    }
}

std::vector<Entry> SelectRoots(const std::vector<Entry>& entries) {
    std::vector<std::wstring> dirPrefixes;
    dirPrefixes.reserve(entries.size());
    for (const auto& entry : entries) {
        if (entry.directory) dirPrefixes.push_back(DirectoryPrefix(entry));
    }
    std::vector<Entry> roots;
    for (const auto& entry : entries) {
        bool nested = false;
        for (const auto& prefix : dirPrefixes) {
            if (prefix.empty()) continue;
            if (entry.directory && EqualInvariant(DirectoryPrefix(entry), prefix)) continue;
            if (StartsWithInvariant(entry.rel, prefix)) {
                nested = true;
                break;
            }
        }
        if (!nested) roots.push_back(entry);
    }
    return roots;
}

std::vector<CopyJob> BuildJobs(const std::vector<Entry>& entries, const std::wstring& srcRoot,
                               const std::wstring& destRoot, bool savePaths) {
    const auto roots = SelectRoots(entries);
    std::vector<CopyJob> fileJobs;
    std::vector<std::wstring> fileKeys;
    std::vector<CopyJob> dirJobs;
    struct Step {
        bool directory;
        size_t index;
    };
    std::vector<Step> steps;

    for (const auto& root : roots) {
        const std::wstring rel = StripTrailingSlashes(root.rel);
        const bool absolute = IsAbsolutePath(rel);
        const std::wstring full = absolute ? FullPath(rel) : FullPath(JoinPath(srcRoot, rel));
        if (root.directory) {
            CopyJob job;
            job.srcDir = full;
            job.dstDir = FullPath(JoinPath(destRoot, RelativePlacement(rel, savePaths && !absolute)));
            job.recursive = true;
            const std::wstring prefix = DirectoryPrefix(root);
            for (const auto& entry : entries) {
                if (entry.directory || !UnderDirectory(entry, prefix)) continue;
                const std::wstring fileRel = StripTrailingSlashes(entry.rel);
                job.planned.push_back(IsAbsolutePath(fileRel) ? FullPath(fileRel) : FullPath(JoinPath(srcRoot, fileRel)));
            }
            steps.push_back({true, dirJobs.size()});
            dirJobs.push_back(std::move(job));
            continue;
        }

        const std::wstring parent = ParentPath(full);
        const std::wstring key = Canon(parent);
        size_t group = fileKeys.size();
        for (size_t i = 0; i < fileKeys.size(); ++i) {
            if (fileKeys[i] == key) {
                group = i;
                break;
            }
        }
        if (group == fileKeys.size()) {
            CopyJob job;
            job.srcDir = parent;
            const std::wstring parentRel = absolute ? std::wstring() : ParentPath(rel);
            const std::wstring placed = (savePaths && !absolute) ? parentRel : std::wstring();
            job.dstDir = placed.empty() ? FullPath(destRoot) : FullPath(JoinPath(destRoot, placed));
            job.recursive = false;
            steps.push_back({false, fileJobs.size()});
            fileKeys.push_back(key);
            fileJobs.push_back(std::move(job));
        }
        fileJobs[group].names.push_back(BaseName(rel));
        fileJobs[group].planned.push_back(full);
    }

    std::vector<CopyJob> jobs;
    jobs.reserve(steps.size());
    for (const auto& step : steps) {
        jobs.push_back(step.directory ? dirJobs[step.index] : fileJobs[step.index]);
    }
    return jobs;
}
