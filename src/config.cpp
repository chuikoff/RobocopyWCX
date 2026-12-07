#include "config.h"

#include <cwchar>

namespace {

HINSTANCE g_instance = nullptr;
std::wstring g_iniDir;
std::wstring g_iniOverride;

std::wstring DllDirectory() {
    wchar_t buf[32768];
    HMODULE module = g_instance ? g_instance : GetModuleHandleW(nullptr);
    DWORD n = GetModuleFileNameW(module, buf, 32768);
    if (n == 0 || n >= 32768) return L".";
    std::wstring path(buf, n);
    const auto slash = path.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return L".";
    return path.substr(0, slash);
}

std::wstring AcpToWide(const char* text) {
    if (!text || !text[0]) return {};
    int n = MultiByteToWideChar(CP_ACP, 0, text, -1, nullptr, 0);
    if (n <= 1) return {};
    std::wstring out(static_cast<size_t>(n - 1), L'\0');
    MultiByteToWideChar(CP_ACP, 0, text, -1, out.data(), n);
    return out;
}

int ReadInt(const wchar_t* section, const wchar_t* key, int fallback, const wchar_t* ini) {
    return static_cast<int>(GetPrivateProfileIntW(section, key, fallback, ini));
}

std::wstring ReadString(const wchar_t* section, const wchar_t* key, const wchar_t* ini) {
    wchar_t buf[32768];
    GetPrivateProfileStringW(section, key, L"", buf, 32768, ini);
    return buf;
}

void WriteInt(const wchar_t* section, const wchar_t* key, int value, const wchar_t* ini) {
    wchar_t buf[32];
    swprintf(buf, 32, L"%d", value);
    WritePrivateProfileStringW(section, key, buf, ini);
}

}  // namespace

Settings DefaultSettings() { return {}; }

int ProfileThreads(Profile profile) {
    switch (profile) {
    case Profile::Sequential: return 1;
    case Profile::Balanced: return 8;
    case Profile::Fast: return 16;
    case Profile::Max: return 32;
    case Profile::Custom: return 8;
    }
    return 8;
}

const wchar_t* ProfileKey(Profile profile) {
    switch (profile) {
    case Profile::Sequential: return L"sequential";
    case Profile::Balanced: return L"balanced";
    case Profile::Fast: return L"fast";
    case Profile::Max: return L"max";
    case Profile::Custom: return L"custom";
    }
    return L"balanced";
}

const wchar_t* ProfileLabel(Profile profile) {
    switch (profile) {
    case Profile::Sequential: return L"Последовательный";
    case Profile::Balanced: return L"Сбалансированный";
    case Profile::Fast: return L"Быстрый";
    case Profile::Max: return L"Максимальный";
    case Profile::Custom: return L"Пользовательский";
    }
    return L"Сбалансированный";
}

const wchar_t* ConflictKey(Conflict conflict) {
    switch (conflict) {
    case Conflict::Skip: return L"skip";
    case Conflict::Overwrite: return L"overwrite";
    case Conflict::Default: return L"default";
    }
    return L"skip";
}

const wchar_t* ConflictLabel(Conflict conflict) {
    switch (conflict) {
    case Conflict::Skip: return L"Пропускать существующие";
    case Conflict::Overwrite: return L"Перезаписывать всё";
    case Conflict::Default: return L"Как у Robocopy по умолчанию";
    }
    return L"Пропускать существующие";
}

Profile ParseProfile(const std::wstring& key) {
    if (EqualInvariant(key, L"sequential")) return Profile::Sequential;
    if (EqualInvariant(key, L"fast")) return Profile::Fast;
    if (EqualInvariant(key, L"max")) return Profile::Max;
    if (EqualInvariant(key, L"custom")) return Profile::Custom;
    return Profile::Balanced;
}

Conflict ParseConflict(const std::wstring& key) {
    if (EqualInvariant(key, L"overwrite")) return Conflict::Overwrite;
    if (EqualInvariant(key, L"default")) return Conflict::Default;
    return Conflict::Skip;
}

void SetDllInstance(HINSTANCE instance) { g_instance = instance; }
HINSTANCE DllInstance() { return g_instance; }

void SetDefaultIniNameAnsi(const char* iniName) {
    const std::wstring wide = AcpToWide(iniName);
    if (wide.empty()) return;
    const auto slash = wide.find_last_of(L"\\/");
    g_iniDir = slash == std::wstring::npos ? DllDirectory() : wide.substr(0, slash);
}

void SetIniOverride(const std::wstring& iniPath) { g_iniOverride = iniPath; }

std::wstring IniDirectory() {
    if (!g_iniOverride.empty()) {
        const auto slash = g_iniOverride.find_last_of(L"\\/");
        if (slash == std::wstring::npos) return DllDirectory();
        return g_iniOverride.substr(0, slash);
    }
    if (!g_iniDir.empty()) return g_iniDir;
    return DllDirectory();
}

std::wstring IniPath() {
    if (!g_iniOverride.empty()) return g_iniOverride;
    return JoinPath(IniDirectory(), L"robocopywcx.ini");
}

std::wstring LogDirectory() {
    wchar_t temp[MAX_PATH];
    if (!GetTempPathW(MAX_PATH, temp)) return L".";
    const std::wstring dir = JoinPath(temp, L"RobocopyWCX");
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

std::wstring DefaultOpLogPath() { return JoinPath(LogDirectory(), L"robocopywcx.log"); }

Settings LoadSettingsFrom(const std::wstring& iniPath) {
    Settings settings = DefaultSettings();
    settings.profile = ParseProfile(ReadString(L"performance", L"profile", iniPath.c_str()));
    const int storedThreads = ReadInt(L"performance", L"threads", ProfileThreads(settings.profile), iniPath.c_str());
    settings.threads = settings.profile == Profile::Custom ? ClampInt(storedThreads, 1, 128) : ProfileThreads(settings.profile);
    settings.unbuffered = ReadInt(L"performance", L"unbuffered", 0, iniPath.c_str()) != 0;
    settings.conflict = ParseConflict(ReadString(L"copy", L"conflict", iniPath.c_str()));
    settings.retries = ClampInt(ReadInt(L"copy", L"retries", 2, iniPath.c_str()), 0, 100);
    settings.waitSec = ClampInt(ReadInt(L"copy", L"wait", 1, iniPath.c_str()), 0, 600);
    settings.restartable = ReadInt(L"copy", L"restartable", 0, iniPath.c_str()) != 0;
    settings.dataOnly = ReadInt(L"copy", L"dataonly", 0, iniPath.c_str()) != 0;
    settings.detailLog = ReadInt(L"copy", L"detaillog", 0, iniPath.c_str()) != 0;
    return settings;
}

Settings LoadSettings() { return LoadSettingsFrom(IniPath()); }

bool SaveSettingsTo(const std::wstring& iniPath, const Settings& incoming) {
    Settings settings = incoming;
    if (settings.profile != Profile::Custom) settings.threads = ProfileThreads(settings.profile);
    settings.threads = ClampInt(settings.threads, 1, 128);
    settings.retries = ClampInt(settings.retries, 0, 100);
    settings.waitSec = ClampInt(settings.waitSec, 0, 600);

    const wchar_t* ini = iniPath.c_str();
    WritePrivateProfileStringW(L"performance", L"profile", ProfileKey(settings.profile), ini);
    WriteInt(L"performance", L"threads", settings.threads, ini);
    WriteInt(L"performance", L"unbuffered", settings.unbuffered ? 1 : 0, ini);
    WritePrivateProfileStringW(L"copy", L"conflict", ConflictKey(settings.conflict), ini);
    WriteInt(L"copy", L"retries", settings.retries, ini);
    WriteInt(L"copy", L"wait", settings.waitSec, ini);
    WriteInt(L"copy", L"restartable", settings.restartable ? 1 : 0, ini);
    WriteInt(L"copy", L"dataonly", settings.dataOnly ? 1 : 0, ini);
    WriteInt(L"copy", L"detaillog", settings.detailLog ? 1 : 0, ini);
    WritePrivateProfileStringW(L"general", L"robocopy", nullptr, ini);
    WritePrivateProfileStringW(L"general", L"oplog", nullptr, ini);
    WritePrivateProfileStringW(L"general", L"oplogpath", nullptr, ini);
    WritePrivateProfileStringW(nullptr, nullptr, nullptr, ini);
    return true;
}

bool SaveSettings(const Settings& settings) { return SaveSettingsTo(IniPath(), settings); }

std::wstring ResolveRobocopy() {
    wchar_t sys[MAX_PATH] = L"C:\\Windows\\System32";
    GetSystemDirectoryW(sys, MAX_PATH);
    std::wstring path = JoinPath(sys, L"robocopy.exe");
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) return path;
    wchar_t win[MAX_PATH] = L"C:\\Windows";
    GetWindowsDirectoryW(win, MAX_PATH);
    std::wstring native = JoinPath(std::wstring(win) + L"\\Sysnative", L"robocopy.exe");
    if (GetFileAttributesW(native.c_str()) != INVALID_FILE_ATTRIBUTES) return native;
    return path;
}
