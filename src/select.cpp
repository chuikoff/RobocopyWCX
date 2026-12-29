#include "select.h"

#include "paths.h"

#include <unordered_map>
#include <unordered_set>

namespace {

constexpr size_t kMaxAddListEntries = 50000000;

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

bool NestedInSelectedDirectory(const Entry& entry, const std::unordered_set<std::wstring>& directories) {
    std::wstring lower = LowerInvariant(entry.rel);
    size_t end = lower.size();
    if (entry.directory && end > 0 && lower.back() == L'\\') --end;
    while (end > 0) {
        const size_t slash = lower.rfind(L'\\', end - 1);
        if (slash == std::wstring::npos) return false;
        if (directories.find(lower.substr(0, slash + 1)) != directories.end()) return true;
        end = slash;
    }
    return false;
}

size_t OwningDirectory(const std::wstring& lowerRel, const std::unordered_map<std::wstring, size_t>& directories) {
    size_t end = lowerRel.size();
    while (end > 0) {
        const size_t slash = lowerRel.rfind(L'\\', end - 1);
        if (slash == std::wstring::npos) return static_cast<size_t>(-1);
        const auto found = directories.find(lowerRel.substr(0, slash + 1));
        if (found != directories.end()) return found->second;
        end = slash;
    }
    return static_cast<size_t>(-1);
}

std::wstring RelativePlacement(const std::wstring& relNoSlash, bool savePaths) {
    if (savePaths) return relNoSlash;
    return BaseName(relNoSlash);
}

}  // namespace

std::vector<Entry> ParseAddList(const wchar_t* addList, bool* incomplete) {
    if (incomplete) *incomplete = false;
    std::vector<Entry> entries;
    if (!addList) return entries;
    const wchar_t* cursor = addList;
    size_t count = 0;
    while (*cursor) {
        if (count >= kMaxAddListEntries) {
            if (incomplete) *incomplete = true;
            break;
        }
        ++count;
        std::wstring rel = NormalizeRel(cursor);
        const size_t len = wcslen(cursor);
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
    std::unordered_set<std::wstring> directories;
    directories.reserve(entries.size());
    for (const auto& entry : entries) {
        if (!entry.directory) continue;
        const std::wstring prefix = DirectoryPrefix(entry);
        if (!prefix.empty()) directories.insert(LowerInvariant(prefix));
    }
    std::vector<Entry> roots;
    for (const auto& entry : entries) {
        if (!NestedInSelectedDirectory(entry, directories)) roots.push_back(entry);
    }
    return roots;
}

std::vector<CopyJob> BuildJobs(const std::vector<Entry>& entries, const std::wstring& srcRoot,
                               const std::wstring& destRoot, bool savePaths) {
    const auto roots = SelectRoots(entries);
    std::vector<CopyJob> fileJobs;
    std::unordered_map<std::wstring, size_t> fileGroup;
    std::vector<CopyJob> dirJobs;
    std::unordered_map<std::wstring, size_t> dirGroup;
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
            const std::wstring prefix = LowerInvariant(DirectoryPrefix(root));
            if (!prefix.empty()) dirGroup.emplace(prefix, dirJobs.size());
            steps.push_back({true, dirJobs.size()});
            dirJobs.push_back(std::move(job));
            continue;
        }

        const std::wstring parent = ParentPath(full);
        const std::wstring key = Canon(parent);
        const auto found = fileGroup.find(key);
        size_t group = found == fileGroup.end() ? fileJobs.size() : found->second;
        if (found == fileGroup.end()) {
            CopyJob job;
            job.srcDir = parent;
            const std::wstring parentRel = absolute ? std::wstring() : ParentPath(rel);
            const std::wstring placed = (savePaths && !absolute) ? parentRel : std::wstring();
            job.dstDir = placed.empty() ? FullPath(destRoot) : FullPath(JoinPath(destRoot, placed));
            job.recursive = false;
            fileGroup.emplace(key, group);
            steps.push_back({false, group});
            fileJobs.push_back(std::move(job));
        }
        fileJobs[group].names.push_back(BaseName(rel));
        fileJobs[group].planned.push_back(full);
    }

    for (const auto& entry : entries) {
        if (entry.directory) continue;
        const size_t owner = OwningDirectory(LowerInvariant(entry.rel), dirGroup);
        if (owner == static_cast<size_t>(-1)) continue;
        const std::wstring fileRel = StripTrailingSlashes(entry.rel);
        dirJobs[owner].planned.push_back(IsAbsolutePath(fileRel) ? FullPath(fileRel) : FullPath(JoinPath(srcRoot, fileRel)));
    }

    std::vector<CopyJob> jobs;
    jobs.reserve(steps.size());
    for (const auto& step : steps) {
        jobs.push_back(step.directory ? dirJobs[step.index] : fileJobs[step.index]);
    }
    return jobs;
}

int CountCopyFiles(const CopyJob& job) {
    if (!job.recursive) {
        int count = 0;
        for (const auto& name : job.names) {
            if (name.empty() || name == L"." || name == L"..") continue;
            const DWORD attr = GetFileAttributesW(ToExtended(JoinPath(job.srcDir, name)).c_str());
            if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY)) continue;
            ++count;
        }
        return count;
    }

    // /XJ: каталог с точкой повторной обработки не обходим и файлом не считаем.
    int count = 0;
    std::vector<std::wstring> pending;
    pending.push_back(job.srcDir);
    while (!pending.empty()) {
        const std::wstring dir = std::move(pending.back());
        pending.pop_back();
        WIN32_FIND_DATAW data{};
        const HANDLE find = FindFirstFileW(ToExtended(JoinPath(dir, L"*")).c_str(), &data);
        if (find == INVALID_HANDLE_VALUE) continue;
        do {
            if (data.cFileName[0] == L'.' &&
                (data.cFileName[1] == L'\0' || (data.cFileName[1] == L'.' && data.cFileName[2] == L'\0'))) {
                continue;
            }
            const bool isDir = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            if (isDir) {
                if (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
                pending.push_back(JoinPath(dir, data.cFileName));
            } else {
                ++count;
            }
        } while (FindNextFileW(find, &data));
        FindClose(find);
    }
    return count;
}
