#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <string>
#include <string_view>
#include <vector>

struct Handle {
    HANDLE h = nullptr;
    Handle() = default;
    explicit Handle(HANDLE x) : h(x) {}
    ~Handle() { reset(); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    Handle(Handle&& other) noexcept : h(other.h) { other.h = nullptr; }
    Handle& operator=(Handle&& other) noexcept {
        if (this != &other) {
            reset();
            h = other.h;
            other.h = nullptr;
        }
        return *this;
    }
    void reset(HANDLE x = nullptr) {
        if (h && h != INVALID_HANDLE_VALUE) CloseHandle(h);
        h = x;
    }
    HANDLE get() const { return h; }
    HANDLE release() {
        HANDLE t = h;
        h = nullptr;
        return t;
    }
    explicit operator bool() const { return h && h != INVALID_HANDLE_VALUE; }
};

inline std::wstring LowerInvariant(std::wstring_view text) {
    if (text.empty()) return {};
    int n = LCMapStringW(LOCALE_INVARIANT, LCMAP_LOWERCASE, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (n <= 0) {
        std::wstring out(text);
        CharLowerBuffW(out.data(), static_cast<DWORD>(out.size()));
        return out;
    }
    std::wstring out(static_cast<size_t>(n), L'\0');
    LCMapStringW(LOCALE_INVARIANT, LCMAP_LOWERCASE, text.data(), static_cast<int>(text.size()), out.data(), n);
    return out;
}

inline bool EqualInvariant(std::wstring_view a, std::wstring_view b) {
    if (a.size() != b.size()) return false;
    return CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
}

inline bool StartsWithInvariant(std::wstring_view text, std::wstring_view prefix) {
    if (text.size() < prefix.size()) return false;
    return CompareStringOrdinal(text.data(), static_cast<int>(prefix.size()), prefix.data(), static_cast<int>(prefix.size()), TRUE) == CSTR_EQUAL;
}

inline std::wstring StripTrailingSlashes(std::wstring path) {
    while (path.size() > 1 && (path.back() == L'\\' || path.back() == L'/')) {
        if (path.size() == 3 && path[1] == L':') break;
        path.pop_back();
    }
    return path;
}

inline void ForceBackslash(std::wstring& path) {
    for (auto& ch : path) {
        if (ch == L'/') ch = L'\\';
    }
}

inline std::wstring JoinPath(std::wstring left, std::wstring_view right) {
    while (!right.empty() && (right.front() == L'\\' || right.front() == L'/')) right.remove_prefix(1);
    if (right.empty()) return left;
    if (left.empty()) return std::wstring(right);
    if (left.back() != L'\\' && left.back() != L'/') left.push_back(L'\\');
    left.append(right);
    return left;
}

inline std::wstring ParentPath(std::wstring path) {
    path = StripTrailingSlashes(std::move(path));
    const auto pos = path.find_last_of(L"\\/");
    if (pos == std::wstring::npos) return {};
    if (pos == 2 && path[1] == L':') return path.substr(0, 3);
    if (pos == 1 && path[0] == L'\\' && path[1] == L'\\') return path;
    return path.substr(0, pos);
}

inline std::wstring BaseName(std::wstring path) {
    path = StripTrailingSlashes(std::move(path));
    const auto pos = path.find_last_of(L"\\/");
    if (pos == std::wstring::npos) return path;
    return path.substr(pos + 1);
}

inline bool IsAbsolutePath(std::wstring_view path) {
    if (path.size() >= 3 && path[1] == L':' && (path[2] == L'\\' || path[2] == L'/')) return true;
    if (path.size() >= 2 && path[0] == L'\\' && path[1] == L'\\') return true;
    return false;
}

inline int ClampInt(int value, int lo, int hi) {
    if (value < lo) return lo;
    if (value > hi) return hi;
    return value;
}

inline bool EnvFlag(const wchar_t* name) {
    wchar_t buf[8] = {};
    DWORD n = GetEnvironmentVariableW(name, buf, 8);
    return n == 1 && buf[0] == L'1';
}
