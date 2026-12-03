#include "paths.h"

std::wstring StripExtended(std::wstring_view path) {
    if (path.size() >= 8 && StartsWithInvariant(path, L"\\\\?\\UNC\\")) {
        std::wstring out = L"\\\\";
        out.append(path.substr(8));
        return out;
    }
    if (path.size() >= 4 && StartsWithInvariant(path, L"\\\\?\\")) return std::wstring(path.substr(4));
    return std::wstring(path);
}

std::wstring ToExtended(const std::wstring& path) {
    std::wstring plain = StripExtended(path);
    if (plain.size() < MAX_PATH) return plain;
    if (plain.size() >= 2 && plain[0] == L'\\' && plain[1] == L'\\') return L"\\\\?\\UNC\\" + plain.substr(2);
    return L"\\\\?\\" + plain;
}

std::wstring FullPath(const std::wstring& path) {
    std::wstring plain = StripExtended(path);
    if (plain.size() == 2 && plain[1] == L':') plain.push_back(L'\\');
    const std::wstring query = plain.size() >= MAX_PATH ? ToExtended(plain) : plain;
    wchar_t buf[32768];
    DWORD n = GetFullPathNameW(query.c_str(), 32768, buf, nullptr);
    if (n == 0 || n >= 32768) return StripTrailingSlashes(plain);
    return StripTrailingSlashes(StripExtended(std::wstring(buf, n)));
}

std::wstring Canon(const std::wstring& path) {
    return LowerInvariant(FullPath(path));
}

bool IsSameOrInside(const std::wstring& path, const std::wstring& parent) {
    const std::wstring child = Canon(path);
    const std::wstring root = Canon(parent);
    if (child == root) return true;
    std::wstring prefix = root;
    if (prefix.empty() || prefix.back() != L'\\') prefix.push_back(L'\\');
    return child.size() > prefix.size() && child.compare(0, prefix.size(), prefix) == 0;
}

std::wstring DestinationFromPacked(const std::wstring& packedFile, const std::wstring& subPath) {
    std::wstring dest = StripTrailingSlashes(packedFile);
    if (dest.size() >= 4 && EqualInvariant(std::wstring_view(dest).substr(dest.size() - 4), L".rbc")) {
        dest.erase(dest.size() - 4);
    }
    // TC подставляет имя архива pack, когда своё имя собрать не из чего.
    if (EqualInvariant(BaseName(dest), L"pack")) {
        const std::wstring parent = ParentPath(dest);
        if (!parent.empty()) dest = parent;
    }
    std::wstring sub = StripTrailingSlashes(subPath);
    while (!sub.empty() && (sub.front() == L'\\' || sub.front() == L'/')) sub.erase(sub.begin());
    if (!sub.empty()) dest = JoinPath(dest, sub);
    return dest;
}

PathKind KindOf(const std::wstring& path) {
    if (path.empty()) return PathKind::Missing;
    const DWORD attr = GetFileAttributesW(ToExtended(FullPath(path)).c_str());
    if (attr == INVALID_FILE_ATTRIBUTES) return PathKind::Missing;
    if (attr & FILE_ATTRIBUTE_DIRECTORY) return PathKind::Directory;
    return PathKind::File;
}

bool EnsureDirectory(const std::wstring& directory) {
    std::wstring path = FullPath(directory);
    if (path.empty()) return false;
    if (KindOf(path) == PathKind::Directory) return true;
    if (KindOf(path) == PathKind::File) return false;

    std::wstring built;
    size_t index = 0;
    if (path.size() >= 2 && path[0] == L'\\' && path[1] == L'\\') {
        const size_t server = path.find(L'\\', 2);
        if (server == std::wstring::npos) return false;
        const size_t share = path.find(L'\\', server + 1);
        const size_t rootEnd = share == std::wstring::npos ? path.size() : share;
        built = path.substr(0, rootEnd);
        index = rootEnd;
    } else if (path.size() >= 2 && path[1] == L':') {
        built = path.substr(0, 2);
        index = 2;
    }

    while (index < path.size()) {
        if (path[index] == L'\\' || path[index] == L'/') {
            ++index;
            continue;
        }
        const size_t next = path.find_first_of(L"\\/", index);
        const size_t end = next == std::wstring::npos ? path.size() : next;
        if (!built.empty() && built.back() != L'\\') built.push_back(L'\\');
        built.append(path, index, end - index);
        index = end;
        const std::wstring extended = ToExtended(built);
        const DWORD attr = GetFileAttributesW(extended.c_str());
        if (attr == INVALID_FILE_ATTRIBUTES) {
            if (!CreateDirectoryW(extended.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return false;
        } else if ((attr & FILE_ATTRIBUTE_DIRECTORY) == 0) {
            return false;
        }
    }
    return KindOf(path) == PathKind::Directory;
}

unsigned long long FileSizeOf(const std::wstring& path, bool* ok) {
    if (ok) *ok = false;
    WIN32_FILE_ATTRIBUTE_DATA info{};
    if (!GetFileAttributesExW(ToExtended(FullPath(path)).c_str(), GetFileExInfoStandard, &info)) return 0;
    if (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return 0;
    if (ok) *ok = true;
    return (static_cast<unsigned long long>(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
}
