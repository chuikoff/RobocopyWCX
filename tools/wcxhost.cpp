#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "wcxhead.h"
#include <shellapi.h>
#include <tlhelp32.h>

#include <atomic>
#include <initializer_list>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

namespace {

int g_failed = 0;
std::atomic<long long> g_bytes{0};
std::atomic<int> g_named{0};
std::atomic<int> g_cancel{0};

void Check(bool ok, const char* text, int line) {
    if (ok) return;
    std::fwprintf(stderr, L"FAIL %hs:%d %hs\n", "wcxhost.cpp", line, text);
    ++g_failed;
}

#define CHECK(cond) Check(static_cast<bool>(cond), #cond, __LINE__)

using PackW = int(__stdcall*)(WCHAR*, WCHAR*, WCHAR*, WCHAR*, int);
using SetProgressW = void(__stdcall*)(HANDLE, tProcessDataProcW);
using CapsFn = int(__stdcall*)();
using OpenW = HANDLE(__stdcall*)(tOpenArchiveDataW*);
using CanW = BOOL(__stdcall*)(WCHAR*);
using SetDefaults = void(__stdcall*)(PackDefaultParamStruct*);

int __stdcall OnProgress(WCHAR* name, int size) {
    g_bytes += size;
    if (name && name[0]) ++g_named;
    if (g_cancel.load()) return 0;
    return 1;
}

std::vector<wchar_t> List(std::initializer_list<const wchar_t*> items) {
    std::vector<wchar_t> out;
    for (const wchar_t* item : items) {
        const size_t n = wcslen(item);
        out.insert(out.end(), item, item + n);
        out.push_back(L'\0');
    }
    out.push_back(L'\0');
    return out;
}

bool WriteFileBytes(const std::wstring& path, const std::string& data) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const BOOL ok = data.empty() ? TRUE : WriteFile(file, data.data(), static_cast<DWORD>(data.size()), &written, nullptr);
    CloseHandle(file);
    return ok && written == data.size();
}

std::string ReadFileBytes(const std::wstring& path) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    const DWORD size = GetFileSize(file, nullptr);
    std::string data(size == INVALID_FILE_SIZE ? 0 : size, '\0');
    DWORD read = 0;
    if (!data.empty()) ReadFile(file, data.data(), static_cast<DWORD>(data.size()), &read, nullptr);
    CloseHandle(file);
    data.resize(read);
    return data;
}

bool IsDir(const std::wstring& path) {
    const DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY);
}

bool HasRobocopyChild() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    const DWORD self = GetCurrentProcessId();
    bool found = false;
    if (Process32FirstW(snap, &entry)) {
        do {
            if (entry.th32ParentProcessID == self && _wcsicmp(entry.szExeFile, L"robocopy.exe") == 0) found = true;
        } while (Process32NextW(snap, &entry));
    }
    CloseHandle(snap);
    return found;
}

void RemoveTree(const std::wstring& path) {
    std::wstring pattern = path + L"\\*";
    WIN32_FIND_DATAW data{};
    HANDLE found = FindFirstFileW(pattern.c_str(), &data);
    if (found != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(data.cFileName, L".") == 0 || wcscmp(data.cFileName, L"..") == 0) continue;
            const std::wstring child = path + L"\\" + data.cFileName;
            if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) RemoveTree(child);
            else DeleteFileW(child.c_str());
        } while (FindNextFileW(found, &data));
        FindClose(found);
    }
    RemoveDirectoryW(path.c_str());
}

}  // namespace

int main() {
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argc < 2) {
        std::fwprintf(stderr, L"usage: wcxhost <robocopy.wcx64>\n");
        return 2;
    }
    SetEnvironmentVariableW(L"ROBOCOPYWCX_NOUI", L"1");
    HMODULE dll = LoadLibraryW(argv[1]);
    if (!dll) {
        std::fwprintf(stderr, L"LoadLibrary failed %lu\n", GetLastError());
        return 2;
    }
    auto pack = reinterpret_cast<PackW>(GetProcAddress(dll, "PackFilesW"));
    auto packA = reinterpret_cast<int(__stdcall*)(char*, char*, char*, char*, int)>(GetProcAddress(dll, "PackFiles"));
    auto setProgress = reinterpret_cast<SetProgressW>(GetProcAddress(dll, "SetProcessDataProcW"));
    auto caps = reinterpret_cast<CapsFn>(GetProcAddress(dll, "GetPackerCaps"));
    auto background = reinterpret_cast<CapsFn>(GetProcAddress(dll, "GetBackgroundFlags"));
    auto openW = reinterpret_cast<OpenW>(GetProcAddress(dll, "OpenArchiveW"));
    auto canW = reinterpret_cast<CanW>(GetProcAddress(dll, "CanYouHandleThisFileW"));
    auto setDefaults = reinterpret_cast<SetDefaults>(GetProcAddress(dll, "PackSetDefaultParams"));
    CHECK(pack && packA && setProgress && caps && background && openW && canW && setDefaults);
    if (!pack || !setDefaults) return 1;

    CHECK(caps() == (PK_CAPS_NEW | PK_CAPS_MULTIPLE | PK_CAPS_OPTIONS | PK_CAPS_HIDE));
    CHECK(background() == BACKGROUND_PACK);
    tOpenArchiveDataW opened{};
    CHECK(openW(&opened) == nullptr);
    CHECK(opened.OpenResult == E_NOT_SUPPORTED);
    CHECK(canW(const_cast<WCHAR*>(L"C:\\nope.bin")) == FALSE);

    wchar_t temp[MAX_PATH];
    GetTempPathW(MAX_PATH, temp);
    const std::wstring root = std::wstring(temp) + L"rbc-host-" + std::to_wstring(GetCurrentProcessId());
    RemoveTree(root);
    CreateDirectoryW(root.c_str(), nullptr);
    const std::wstring iniName = root + L"\\wincmd.ini";
    char ansi[MAX_PATH * 2] = {};
    WideCharToMultiByte(CP_ACP, 0, iniName.c_str(), -1, ansi, sizeof(ansi), nullptr, nullptr);
    PackDefaultParamStruct defaults{};
    defaults.size = sizeof(defaults);
    defaults.PluginInterfaceVersionHi = 2;
    defaults.PluginInterfaceVersionLow = 20;
    strcpy_s(defaults.DefaultIniName, ansi);
    setDefaults(&defaults);
    const std::wstring ini = root + L"\\robocopywcx.ini";
    WritePrivateProfileStringW(L"performance", L"profile", L"balanced", ini.c_str());
    WritePrivateProfileStringW(L"performance", L"threads", L"4", ini.c_str());
    WritePrivateProfileStringW(L"copy", L"conflict", L"skip", ini.c_str());
    WritePrivateProfileStringW(L"copy", L"retries", L"0", ini.c_str());
    WritePrivateProfileStringW(L"copy", L"wait", L"0", ini.c_str());
    WritePrivateProfileStringW(L"copy", L"detaillog", L"0", ini.c_str());
    WritePrivateProfileStringW(L"general", L"oplog", L"0", ini.c_str());
    setProgress(nullptr, OnProgress);

    const std::wstring src = root + L"\\src";
    const std::wstring dst = root + L"\\dst";
    CreateDirectoryW(src.c_str(), nullptr);
    CreateDirectoryW((src + L"\\Folder1").c_str(), nullptr);
    CreateDirectoryW((src + L"\\Folder1\\empty").c_str(), nullptr);
    CreateDirectoryW((src + L"\\Folder2").c_str(), nullptr);
    CreateDirectoryW((src + L"\\my dir").c_str(), nullptr);
    CHECK(WriteFileBytes(src + L"\\file1.txt", "one"));
    CHECK(WriteFileBytes(src + L"\\file2.txt", "two"));
    CHECK(WriteFileBytes(src + L"\\file3.zip", "zip"));
    CHECK(WriteFileBytes(src + L"\\Folder1\\a.txt", "aaa"));
    CHECK(WriteFileBytes(src + L"\\Folder2\\b.txt", "bbb"));
    CHECK(WriteFileBytes(src + L"\\my dir\\a(1).txt", "paren"));
    CHECK(WriteFileBytes(src + L"\\файл.txt", "utf"));

    g_bytes = 0;
    g_named = 0;
    auto mixed = List({L"file1.txt", L"file3.zip", L"my dir\\a(1).txt", L"файл.txt", L"Folder1\\", L"Folder1\\a.txt", L"Folder1\\empty\\"});
    const std::wstring packed = dst + L".rbc";
    const int mixedCode = pack(const_cast<WCHAR*>(packed.c_str()), nullptr, const_cast<WCHAR*>(src.c_str()), mixed.data(), PK_PACK_SAVE_PATHS);
    CHECK(mixedCode == 0);
    CHECK(ReadFileBytes(dst + L"\\file1.txt") == "one");
    CHECK(ReadFileBytes(dst + L"\\file3.zip") == "zip");
    CHECK(ReadFileBytes(dst + L"\\my dir\\a(1).txt") == "paren");
    CHECK(ReadFileBytes(dst + L"\\файл.txt") == "utf");
    CHECK(ReadFileBytes(dst + L"\\Folder1\\a.txt") == "aaa");
    CHECK(IsDir(dst + L"\\Folder1\\empty"));
    CHECK(GetFileAttributesW((dst + L"\\file2.txt").c_str()) == INVALID_FILE_ATTRIBUTES);
    CHECK(GetFileAttributesW((dst + L"\\Folder2").c_str()) == INVALID_FILE_ATTRIBUTES);
    CHECK(g_named.load() > 0);
    CHECK(g_bytes.load() == 3 + 3 + 5 + 3 + 3);

    const std::wstring dirSrc = root + L"\\dir-only-src";
    const std::wstring dirDst = root + L"\\dir-only-dst";
    CreateDirectoryW(dirSrc.c_str(), nullptr);
    CreateDirectoryW((dirSrc + L"\\Tree").c_str(), nullptr);
    CreateDirectoryW((dirSrc + L"\\Tree\\nested").c_str(), nullptr);
    CreateDirectoryW((dirSrc + L"\\Tree\\empty").c_str(), nullptr);
    CHECK(WriteFileBytes(dirSrc + L"\\Tree\\a.txt", "one"));
    CHECK(WriteFileBytes(dirSrc + L"\\Tree\\nested\\b.txt", "hello"));
    CHECK(WriteFileBytes(dirSrc + L"\\neighbor.txt", "no"));
    g_bytes = 0;
    g_named = 0;
    auto onlyDir = List({L"Tree\\"});
    CHECK(pack(const_cast<WCHAR*>((dirDst + L".rbc").c_str()), nullptr, const_cast<WCHAR*>(dirSrc.c_str()), onlyDir.data(), PK_PACK_SAVE_PATHS) == 0);
    CHECK(ReadFileBytes(dirDst + L"\\Tree\\a.txt") == "one");
    CHECK(ReadFileBytes(dirDst + L"\\Tree\\nested\\b.txt") == "hello");
    CHECK(IsDir(dirDst + L"\\Tree\\empty"));
    CHECK(GetFileAttributesW((dirDst + L"\\neighbor.txt").c_str()) == INVALID_FILE_ATTRIBUTES);
    CHECK(g_named.load() >= 2);
    CHECK(g_bytes.load() == 3 + 5);

    const std::wstring sameSrc = root + L"\\same-src";
    const std::wstring sameDst = root + L"\\same-dst";
    CreateDirectoryW(sameSrc.c_str(), nullptr);
    CreateDirectoryW((sameSrc + L"\\a").c_str(), nullptr);
    CreateDirectoryW((sameSrc + L"\\b").c_str(), nullptr);
    CHECK(WriteFileBytes(sameSrc + L"\\a\\a.txt", "only-a"));
    CHECK(WriteFileBytes(sameSrc + L"\\b\\a.txt", "only-b"));
    auto oneName = List({L"a\\a.txt"});
    CHECK(pack(const_cast<WCHAR*>((sameDst + L".rbc").c_str()), nullptr, const_cast<WCHAR*>(sameSrc.c_str()), oneName.data(), PK_PACK_SAVE_PATHS) == 0);
    CHECK(ReadFileBytes(sameDst + L"\\a\\a.txt") == "only-a");
    CHECK(GetFileAttributesW((sameDst + L"\\b\\a.txt").c_str()) == INVALID_FILE_ATTRIBUTES);

    const std::wstring subSrc = root + L"\\sub-src";
    const std::wstring subDst = root + L"\\sub-dst";
    CreateDirectoryW(subSrc.c_str(), nullptr);
    CreateDirectoryW((subSrc + L"\\Sub").c_str(), nullptr);
    CHECK(WriteFileBytes(subSrc + L"\\Sub\\fileA.txt", "nested"));
    CHECK(WriteFileBytes(subSrc + L"\\other.txt", "no"));
    auto nested = List({L"Sub\\fileA.txt"});
    CHECK(pack(const_cast<WCHAR*>((subDst + L".rbc").c_str()), nullptr, const_cast<WCHAR*>(subSrc.c_str()), nested.data(), PK_PACK_SAVE_PATHS) == 0);
    CHECK(ReadFileBytes(subDst + L"\\Sub\\fileA.txt") == "nested");
    CHECK(GetFileAttributesW((subDst + L"\\other.txt").c_str()) == INVALID_FILE_ATTRIBUTES);
    RemoveTree(subDst);
    CHECK(pack(const_cast<WCHAR*>((subDst + L".rbc").c_str()), nullptr, const_cast<WCHAR*>(subSrc.c_str()), nested.data(), 0) == 0);
    CHECK(ReadFileBytes(subDst + L"\\fileA.txt") == "nested");
    CHECK(!IsDir(subDst + L"\\Sub"));

    auto withSub = List({L"file1.txt"});
    const std::wstring prefixed = root + L"\\prefixed";
    CHECK(pack(const_cast<WCHAR*>((prefixed + L".rbc").c_str()), const_cast<WCHAR*>(L"inner"), const_cast<WCHAR*>(src.c_str()), withSub.data(), PK_PACK_SAVE_PATHS) == 0);
    CHECK(ReadFileBytes(prefixed + L"\\inner\\file1.txt") == "one");

    const std::wstring emptySrc = root + L"\\empty-src";
    const std::wstring emptyDst = root + L"\\empty-dst";
    CreateDirectoryW(emptySrc.c_str(), nullptr);
    CreateDirectoryW((emptySrc + L"\\Empty").c_str(), nullptr);
    auto emptyList = List({L"Empty\\"});
    CHECK(pack(const_cast<WCHAR*>((emptyDst + L".rbc").c_str()), nullptr, const_cast<WCHAR*>(emptySrc.c_str()), emptyList.data(), PK_PACK_SAVE_PATHS) == 0);
    CHECK(IsDir(emptyDst + L"\\Empty"));

    const std::wstring clash = root + L"\\clash";
    CreateDirectoryW(clash.c_str(), nullptr);
    CHECK(WriteFileBytes(clash + L"\\keep.txt", "source-new"));
    CHECK(WriteFileBytes(clash + L"\\old.txt", "dest-old"));
    CreateDirectoryW((clash + L"-dst").c_str(), nullptr);
    CHECK(WriteFileBytes(clash + L"-dst\\keep.txt", "dest-old"));
    auto clashList = List({L"keep.txt"});
    CHECK(pack(const_cast<WCHAR*>((clash + L"-dst.rbc").c_str()), nullptr, const_cast<WCHAR*>(clash.c_str()), clashList.data(), PK_PACK_SAVE_PATHS) == 0);
    CHECK(ReadFileBytes(clash + L"-dst\\keep.txt") == "dest-old");
    WritePrivateProfileStringW(L"copy", L"conflict", L"overwrite", ini.c_str());
    CHECK(pack(const_cast<WCHAR*>((clash + L"-dst.rbc").c_str()), nullptr, const_cast<WCHAR*>(clash.c_str()), clashList.data(), PK_PACK_SAVE_PATHS) == 0);
    CHECK(ReadFileBytes(clash + L"-dst\\keep.txt") == "source-new");

    const std::wstring twin = root + L"\\twin";
    CreateDirectoryW(twin.c_str(), nullptr);
    CreateDirectoryW((twin + L"-dst").c_str(), nullptr);
    CHECK(WriteFileBytes(twin + L"\\same.txt", "same"));
    CHECK(WriteFileBytes(twin + L"-dst\\same.txt", "same"));
    HANDLE srcFile = CreateFileW((twin + L"\\same.txt").c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    HANDLE dstFile = CreateFileW((twin + L"-dst\\same.txt").c_str(), FILE_WRITE_ATTRIBUTES, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    FILETIME stamp{};
    GetFileTime(srcFile, nullptr, nullptr, &stamp);
    SetFileTime(dstFile, nullptr, nullptr, &stamp);
    CloseHandle(srcFile);
    CloseHandle(dstFile);
    SetFileAttributesW((twin + L"-dst\\same.txt").c_str(), FILE_ATTRIBUTE_HIDDEN);
    WritePrivateProfileStringW(L"copy", L"conflict", L"default", ini.c_str());
    auto sameList = List({L"same.txt"});
    CHECK(pack(const_cast<WCHAR*>((twin + L"-dst.rbc").c_str()), nullptr, const_cast<WCHAR*>(twin.c_str()), sameList.data(), PK_PACK_SAVE_PATHS) == 0);
    const DWORD hidden = GetFileAttributesW((twin + L"-dst\\same.txt").c_str());
    CHECK((hidden & FILE_ATTRIBUTE_HIDDEN) != 0);
    WritePrivateProfileStringW(L"copy", L"conflict", L"overwrite", ini.c_str());
    CHECK(pack(const_cast<WCHAR*>((twin + L"-dst.rbc").c_str()), nullptr, const_cast<WCHAR*>(twin.c_str()), sameList.data(), PK_PACK_SAVE_PATHS) == 0);
    const DWORD shown = GetFileAttributesW((twin + L"-dst\\same.txt").c_str());
    CHECK(shown != INVALID_FILE_ATTRIBUTES && (shown & FILE_ATTRIBUTE_HIDDEN) == 0);
    WritePrivateProfileStringW(L"copy", L"conflict", L"skip", ini.c_str());

    const std::wstring asFile = root + L"\\not-a-dir";
    CHECK(WriteFileBytes(asFile, "keep-file"));
    auto any = List({L"file1.txt"});
    CHECK(pack(const_cast<WCHAR*>((asFile + L".rbc").c_str()), nullptr, const_cast<WCHAR*>(src.c_str()), any.data(), PK_PACK_SAVE_PATHS) == E_ECREATE);
    CHECK(ReadFileBytes(asFile) == "keep-file");

    const std::wstring inside = src + L"\\Folder1\\nested";
    auto folder = List({L"Folder1\\", L"Folder1\\a.txt"});
    CHECK(pack(const_cast<WCHAR*>((inside + L".rbc").c_str()), nullptr, const_cast<WCHAR*>(src.c_str()), folder.data(), PK_PACK_SAVE_PATHS) == E_NOT_SUPPORTED);
    CHECK(!IsDir(inside));

    const std::wstring moveSrc = root + L"\\move-src";
    CreateDirectoryW(moveSrc.c_str(), nullptr);
    CHECK(WriteFileBytes(moveSrc + L"\\m.txt", "keep"));
    auto moveList = List({L"m.txt"});
    CHECK(pack(const_cast<WCHAR*>((root + L"\\move-dst.rbc").c_str()), nullptr, const_cast<WCHAR*>(moveSrc.c_str()), moveList.data(),
               PK_PACK_MOVE_FILES | PK_PACK_SAVE_PATHS) == E_NOT_SUPPORTED);
    CHECK(ReadFileBytes(moveSrc + L"\\m.txt") == "keep");
    CHECK(!IsDir(root + L"\\move-dst"));

    const std::wstring missSrc = root + L"\\miss-src";
    const std::wstring missDst = root + L"\\miss-dst";
    CreateDirectoryW(missSrc.c_str(), nullptr);
    CHECK(WriteFileBytes(missSrc + L"\\keep.txt", "keep"));
    auto missList = List({L"keep.txt", L"gone.txt"});
    CHECK(pack(const_cast<WCHAR*>((missDst + L".rbc").c_str()), nullptr, const_cast<WCHAR*>(missSrc.c_str()), missList.data(),
               PK_PACK_SAVE_PATHS) == E_EWRITE);
    CHECK(ReadFileBytes(missDst + L"\\keep.txt") == "keep");
    CHECK(GetFileAttributesW((missDst + L"\\gone.txt").c_str()) == INVALID_FILE_ATTRIBUTES);

    const std::wstring laterSrc = root + L"\\later-src";
    const std::wstring laterDst = root + L"\\later-dst";
    CreateDirectoryW(laterSrc.c_str(), nullptr);
    CreateDirectoryW((laterSrc + L"\\First").c_str(), nullptr);
    CreateDirectoryW((laterSrc + L"\\Second").c_str(), nullptr);
    CHECK(WriteFileBytes(laterSrc + L"\\keep.txt", "keep"));
    CHECK(WriteFileBytes(laterSrc + L"\\First\\keep.txt", "first"));
    CHECK(WriteFileBytes(laterSrc + L"\\Second\\next.txt", "next"));
    auto laterList = List({L"gone.txt", L"keep.txt", L"First\\", L"First\\keep.txt", L"First\\gone.txt", L"Second\\"});
    CHECK(pack(const_cast<WCHAR*>((laterDst + L".rbc").c_str()), nullptr, const_cast<WCHAR*>(laterSrc.c_str()), laterList.data(),
               PK_PACK_SAVE_PATHS) == E_EWRITE);
    CHECK(ReadFileBytes(laterDst + L"\\keep.txt") == "keep");
    CHECK(ReadFileBytes(laterDst + L"\\First\\keep.txt") == "first");
    CHECK(ReadFileBytes(laterDst + L"\\Second\\next.txt") == "next");
    CHECK(GetFileAttributesW((laterDst + L"\\gone.txt").c_str()) == INVALID_FILE_ATTRIBUTES);
    CHECK(GetFileAttributesW((laterDst + L"\\First\\gone.txt").c_str()) == INVALID_FILE_ATTRIBUTES);

    const std::wstring ansiSrc = root + L"\\ansi-src";
    const std::wstring ansiDst = root + L"\\ansi-dst";
    CreateDirectoryW(ansiSrc.c_str(), nullptr);
    CHECK(WriteFileBytes(ansiSrc + L"\\a.txt", "ansi"));
    char packedA[MAX_PATH * 2] = {};
    char srcA[MAX_PATH * 2] = {};
    WideCharToMultiByte(CP_ACP, 0, (ansiDst + L".rbc").c_str(), -1, packedA, sizeof(packedA), nullptr, nullptr);
    WideCharToMultiByte(CP_ACP, 0, ansiSrc.c_str(), -1, srcA, sizeof(srcA), nullptr, nullptr);
    char listA[] = "a.txt\0";
    CHECK(packA(packedA, nullptr, srcA, listA, PK_PACK_SAVE_PATHS) == 0);
    CHECK(ReadFileBytes(ansiDst + L"\\a.txt") == "ansi");

    const std::wstring batchSrc = root + L"\\batch-src";
    const std::wstring batchDst = root + L"\\batch-dst";
    CreateDirectoryW(batchSrc.c_str(), nullptr);
    std::vector<std::wstring> names;
    std::vector<wchar_t> batchList;
    for (int i = 0; i < 220; ++i) {
        std::wstring name(150, L'f');
        name += std::to_wstring(i);
        name += L".txt";
        CHECK(WriteFileBytes(batchSrc + L"\\" + name, "x"));
        names.push_back(name);
        batchList.insert(batchList.end(), name.begin(), name.end());
        batchList.push_back(L'\0');
    }
    CHECK(WriteFileBytes(batchSrc + L"\\nope.txt", "nope"));
    batchList.push_back(L'\0');
    CHECK(pack(const_cast<WCHAR*>((batchDst + L".rbc").c_str()), nullptr, const_cast<WCHAR*>(batchSrc.c_str()), batchList.data(), PK_PACK_SAVE_PATHS) == 0);
    CHECK(GetFileAttributesW((batchDst + L"\\nope.txt").c_str()) == INVALID_FILE_ATTRIBUTES);
    bool allCopied = true;
    for (const auto& name : names) {
        if (ReadFileBytes(batchDst + L"\\" + name) != "x") allCopied = false;
    }
    CHECK(allCopied);

    g_cancel = 1;
    const std::wstring cancelSrc = root + L"\\cancel-src";
    CreateDirectoryW(cancelSrc.c_str(), nullptr);
    CHECK(WriteFileBytes(cancelSrc + L"\\c.txt", "source-stays"));
    auto cancelList = List({L"c.txt"});
    const int cancelCode = pack(const_cast<WCHAR*>((root + L"\\cancel-dst.rbc").c_str()), nullptr, const_cast<WCHAR*>(cancelSrc.c_str()), cancelList.data(), PK_PACK_SAVE_PATHS);
    g_cancel = 0;
    CHECK(cancelCode == E_EABORTED);
    CHECK(ReadFileBytes(cancelSrc + L"\\c.txt") == "source-stays");
    Sleep(400);
    CHECK(!HasRobocopyChild());

    const std::wstring left = root + L"\\par-left";
    const std::wstring right = root + L"\\par-right";
    CreateDirectoryW(src.c_str(), nullptr);
    auto parList = List({L"file1.txt"});
    std::atomic<int> leftCode{-1};
    std::atomic<int> rightCode{-1};
    std::thread t1([&] { leftCode = pack(const_cast<WCHAR*>((left + L".rbc").c_str()), nullptr, const_cast<WCHAR*>(src.c_str()), parList.data(), PK_PACK_SAVE_PATHS); });
    std::thread t2([&] { rightCode = pack(const_cast<WCHAR*>((right + L".rbc").c_str()), nullptr, const_cast<WCHAR*>(src.c_str()), parList.data(), PK_PACK_SAVE_PATHS); });
    t1.join();
    t2.join();
    CHECK(leftCode.load() == 0);
    CHECK(rightCode.load() == 0);
    CHECK(ReadFileBytes(left + L"\\file1.txt") == "one");
    CHECK(ReadFileBytes(right + L"\\file1.txt") == "one");

    LocalFree(argv);
    RemoveTree(root);
    if (g_failed) {
        std::fwprintf(stderr, L"%d checks failed\n", g_failed);
        return 1;
    }
    std::wprintf(L"ok\n");
    return 0;
}
