#include "argv.h"
#include "config.h"
#include "engine.h"
#include "paths.h"
#include "select.h"

#include <shellapi.h>
#include <cstdio>
#include <cwchar>
#include <string>

#pragma comment(lib, "shell32.lib")

namespace {

int g_failed = 0;

void Check(bool ok, const char* text, int line) {
    if (ok) return;
    std::fwprintf(stderr, L"FAIL %hs:%d %hs\n", "test_main.cpp", line, text);
    ++g_failed;
}

#define CHECK(cond) Check(static_cast<bool>(cond), #cond, __LINE__)

bool Roundtrip(const std::wstring& arg) {
    const std::wstring command = L"prog.exe " + QuoteArg(arg);
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(command.c_str(), &argc);
    const bool ok = argv && argc == 2 && std::wstring(argv[1]) == arg;
    LocalFree(argv);
    return ok;
}

bool HasArg(const std::vector<std::wstring>& args, const wchar_t* value) {
    for (const auto& arg : args) {
        if (arg == value) return true;
    }
    return false;
}

bool Forbidden(const std::vector<std::wstring>& args) {
    for (const auto& arg : args) {
        if (arg == L"/MIR" || arg == L"/PURGE" || arg == L"/MOV" || arg == L"/MOVE" || arg == L"/IPG" || arg == L"/EFSRAW" ||
            arg == L"/LFSM" || arg == L"/S") {
            return true;
        }
    }
    return false;
}

std::wstring TempIni() {
    wchar_t temp[MAX_PATH];
    GetTempPathW(MAX_PATH, temp);
    return std::wstring(temp) + L"robocopywcx-test-" + std::to_wstring(GetCurrentProcessId()) + L".ini";
}

void RemoveTree(const std::wstring& dir) {
    WIN32_FIND_DATAW data{};
    const HANDLE find = FindFirstFileW(JoinPath(dir, L"*").c_str(), &data);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            if (data.cFileName[0] == L'.' &&
                (data.cFileName[1] == L'\0' || (data.cFileName[1] == L'.' && data.cFileName[2] == L'\0'))) {
                continue;
            }
            const std::wstring child = JoinPath(dir, data.cFileName);
            const bool isDir = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            if (isDir) {
                if ((data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0) RemoveTree(child);
                RemoveDirectoryW(child.c_str());
            } else {
                DeleteFileW(child.c_str());
            }
        } while (FindNextFileW(find, &data));
        FindClose(find);
    }
    RemoveDirectoryW(dir.c_str());
}

bool Touch(const std::wstring& path) {
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    CloseHandle(file);
    return true;
}

bool MakeJunction(const std::wstring& link, const std::wstring& target) {
    std::wstring command = L"cmd.exe /c mklink /J \"" + link + L"\" \"" + target + L"\"";
    std::vector<wchar_t> buffer(command.begin(), command.end());
    buffer.push_back(L'\0');
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION created{};
    if (!CreateProcessW(nullptr, buffer.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &created)) {
        return false;
    }
    WaitForSingleObject(created.hProcess, 15000);
    DWORD code = 1;
    GetExitCodeProcess(created.hProcess, &code);
    CloseHandle(created.hThread);
    CloseHandle(created.hProcess);
    return code == 0;
}

}  // namespace

int main() {
    CHECK(Roundtrip(L"C:\\dir\\file"));
    CHECK(Roundtrip(L"C:\\my dir\\file"));
    CHECK(Roundtrip(L"C:\\my dir\\"));
    CHECK(Roundtrip(L""));
    CHECK(Roundtrip(L"say \"hi\""));
    CHECK(Roundtrip(L"a\\\\b\\\"c"));
    CHECK(Roundtrip(L"C:\\dir with space\\"));

    const wchar_t mixed[] = L"file1.txt\0file3.zip\0Folder1\\\0Folder1\\a.txt\0Folder1\\empty\\\0";
    const auto entries = ParseAddList(mixed);
    CHECK(entries.size() == 5);
    CHECK(entries[2].directory);
    CHECK(entries[4].directory);
    const auto roots = SelectRoots(entries);
    CHECK(roots.size() == 3);
    CHECK(roots[0].rel == L"file1.txt");
    CHECK(roots[1].rel == L"file3.zip");
    CHECK(roots[2].directory);

    const wchar_t similar[] = L"Folder1\\\0Folder1\\a.txt\0Folder10\\b.txt\0";
    bool incomplete = false;
    const auto similarEntries = ParseAddList(similar, &incomplete);
    CHECK(!incomplete);
    CHECK(similarEntries.size() == 3);
    const auto similarRoots = SelectRoots(similarEntries);
    CHECK(similarRoots.size() == 2);
    CHECK(similarRoots[0].directory);
    CHECK(similarRoots[1].rel == L"Folder10\\b.txt");

    std::vector<wchar_t> manyNames;
    constexpr int kMany = 100000;
    manyNames.reserve(static_cast<size_t>(kMany) * 12);
    for (int i = 0; i < kMany; ++i) {
        wchar_t name[16];
        swprintf(name, 16, L"f%05d.txt", i);
        const size_t len = wcslen(name);
        manyNames.insert(manyNames.end(), name, name + len);
        manyNames.push_back(L'\0');
    }
    manyNames.push_back(L'\0');
    const auto manyEntries = ParseAddList(manyNames.data(), &incomplete);
    CHECK(!incomplete);
    CHECK(manyEntries.size() == kMany);
    CHECK(manyEntries.front().rel == L"f00000.txt");
    CHECK(manyEntries.back().rel == L"f99999.txt");

    const std::wstring src = L"C:\\PackSrc";
    const std::wstring dst = L"C:\\PackDst";
    const auto jobs = BuildJobs(entries, src, dst, true);
    CHECK(jobs.size() == 2);
    CHECK(!jobs[0].recursive);
    CHECK(jobs[0].names.size() == 2);
    CHECK(jobs[0].names[0] == L"file1.txt");
    CHECK(jobs[0].names[1] == L"file3.zip");
    CHECK(Canon(jobs[0].srcDir) == Canon(src));
    CHECK(Canon(jobs[0].dstDir) == Canon(dst));
    CHECK(jobs[1].recursive);
    CHECK(jobs[1].names.empty());
    CHECK(Canon(jobs[1].dstDir) == Canon(JoinPath(dst, L"Folder1")));
    CHECK(!jobs[1].planned.empty());

    const wchar_t one[] = L"a\\a.txt\0";
    const auto oneJobs = BuildJobs(ParseAddList(one), src, dst, true);
    CHECK(oneJobs.size() == 1);
    CHECK(!oneJobs[0].recursive);
    CHECK(oneJobs[0].names.size() == 1);
    CHECK(Canon(oneJobs[0].srcDir) == Canon(JoinPath(src, L"a")));
    CHECK(oneJobs[0].names[0] == L"a.txt");

    const wchar_t nested[] = L"Sub\\fileA.txt\0";
    const auto nestedJobs = BuildJobs(ParseAddList(nested), src, dst, true);
    CHECK(nestedJobs.size() == 1);
    CHECK(!nestedJobs[0].recursive);
    CHECK(Canon(nestedJobs[0].srcDir) == Canon(JoinPath(src, L"Sub")));

    const auto flat = BuildJobs(ParseAddList(nested), src, dst, false);
    CHECK(flat.size() == 1);
    CHECK(Canon(flat[0].dstDir) == Canon(dst));

    const wchar_t empty[] = L"Empty\\\0";
    const auto emptyJobs = BuildJobs(ParseAddList(empty), src, dst, true);
    CHECK(emptyJobs.size() == 1);
    CHECK(emptyJobs[0].recursive);
    CHECK(emptyJobs[0].planned.empty());
    CHECK(Canon(emptyJobs[0].dstDir) == Canon(JoinPath(dst, L"Empty")));

    CHECK(DestinationFromPacked(L"E:\\Backup.rbc", L"") == L"E:\\Backup");
    CHECK(DestinationFromPacked(L"E:\\Backup.RBC", L"") == L"E:\\Backup");
    CHECK(DestinationFromPacked(L"E:\\Backup.rbc.txt", L"") == L"E:\\Backup.rbc.txt");
    CHECK(DestinationFromPacked(L"E:\\Backup", L"") == L"E:\\Backup");
    CHECK(DestinationFromPacked(L"E:\\Backup.rbc", L"inner") == L"E:\\Backup\\inner");
    CHECK(DestinationFromPacked(L"E:\\file.txt.rbc", L"") == L"E:\\file.txt");
    CHECK(DestinationFromPacked(L"E:\\Backup\\pack.rbc", L"") == L"E:\\Backup");
    CHECK(DestinationFromPacked(L"E:\\Backup\\PACK.RBC", L"") == L"E:\\Backup");
    CHECK(DestinationFromPacked(L"E:\\pack.rbc", L"") == L"E:\\");
    CHECK(DestinationFromPacked(L"E:\\Backup\\pack.rbc", L"inner") == L"E:\\Backup\\inner");
    CHECK(DestinationFromPacked(L"E:\\Backup\\mypack.rbc", L"") == L"E:\\Backup\\mypack");

    CHECK(IsSameOrInside(L"C:\\Data\\Folder1\\sub", L"C:\\Data\\Folder1"));
    CHECK(IsSameOrInside(L"C:\\Data", L"C:\\Data"));
    CHECK(!IsSameOrInside(L"C:\\Data2", L"C:\\Data"));
    CHECK(!IsSameOrInside(L"C:\\Data\\Folder10", L"C:\\Data\\Folder1"));

    Settings settings;
    settings.detailLog = true;
    const auto fileArgs = BuildRobocopyArgs(L"C:\\src", L"C:\\dst", {L"a.txt", L"b.txt"}, false, settings, L"C:\\temp\\u.log");
    CHECK(HasArg(fileArgs, L"a.txt"));
    CHECK(HasArg(fileArgs, L"/MT:8"));
    CHECK(HasArg(fileArgs, L"/XC"));
    CHECK(HasArg(fileArgs, L"/XN"));
    CHECK(HasArg(fileArgs, L"/XO"));
    CHECK(!HasArg(fileArgs, L"/E"));
    CHECK(HasArg(fileArgs, L"/XJ"));
    CHECK(HasArg(fileArgs, L"/UNILOG:C:\\temp\\u.log"));
    CHECK(!HasArg(fileArgs, L"/COPY:D"));
    CHECK(!HasArg(fileArgs, L"/NODCOPY"));
    CHECK(!Forbidden(fileArgs));
    settings.conflict = Conflict::Overwrite;
    settings.unbuffered = true;
    settings.restartable = true;
    settings.dataOnly = true;
    settings.detailLog = false;
    settings.threads = 12;
    const auto dirArgs = BuildRobocopyArgs(L"C:\\src\\Folder", L"C:\\dst\\Folder", {}, true, settings, L"C:\\temp\\u.log");
    CHECK(HasArg(dirArgs, L"/E"));
    CHECK(HasArg(dirArgs, L"/J"));
    CHECK(HasArg(dirArgs, L"/Z"));
    CHECK(HasArg(dirArgs, L"/IS"));
    CHECK(HasArg(dirArgs, L"/IT"));
    CHECK(HasArg(dirArgs, L"/MT:12"));
    CHECK(HasArg(dirArgs, L"/COPY:D"));
    CHECK(HasArg(dirArgs, L"/NODCOPY"));
    CHECK(HasArg(dirArgs, L"/XJ"));
    CHECK(HasArg(dirArgs, L"/UNILOG:C:\\temp\\u.log"));
    CHECK(!HasArg(dirArgs, L"/XC"));
    CHECK(!Forbidden(dirArgs));

    std::vector<std::wstring> many;
    for (int i = 0; i < 40; ++i) {
        many.push_back(std::wstring(60, L'n') + std::to_wstring(i) + L".txt");
    }
    const auto split = SplitFileList(L"C:\\Windows\\System32\\robocopy.exe", L"C:\\src", L"C:\\dst", many, DefaultSettings(), L"C:\\temp\\log.txt", 900);
    CHECK(split.ok);
    CHECK(split.batches.size() > 1);
    size_t count = 0;
    for (const auto& batch : split.batches) {
        CHECK(!batch.empty());
        const auto args = BuildRobocopyArgs(L"C:\\src", L"C:\\dst", batch, false, DefaultSettings(), L"C:\\temp\\log.txt");
        CHECK(BuildCommandLine(L"C:\\Windows\\System32\\robocopy.exe", args).size() + 1 <= 900);
        count += batch.size();
    }
    CHECK(count == many.size());

    LogHit hit;
    CHECK(ParseDataLine(L"\t  \t\t      16\tC:\\src\\file one.txt", hit));
    CHECK(hit.bytes == 16);
    CHECK(hit.path == L"C:\\src\\file one.txt");
    CHECK(!ParseDataLine(L"ERROR 32 (0x00000020) Copying File C:\\src\\a.txt", hit));
    CHECK(!ParseDataLine(L"", hit));

    const std::wstring ini = TempIni();
    DeleteFileW(ini.c_str());
    Settings custom = DefaultSettings();
    custom.profile = Profile::Custom;
    custom.threads = 12;
    custom.unbuffered = true;
    custom.conflict = Conflict::Overwrite;
    custom.retries = 4;
    custom.waitSec = 3;
    custom.restartable = true;
    custom.dataOnly = true;
    custom.detailLog = false;
    CHECK(SaveSettingsTo(ini, custom));
    const Settings loaded = LoadSettingsFrom(ini);
    CHECK(loaded.profile == Profile::Custom);
    CHECK(loaded.threads == 12);
    CHECK(loaded.unbuffered);
    CHECK(loaded.conflict == Conflict::Overwrite);
    CHECK(loaded.retries == 4);
    CHECK(loaded.waitSec == 3);
    CHECK(loaded.restartable);
    CHECK(loaded.dataOnly);
    CHECK(!loaded.detailLog);
    WritePrivateProfileStringW(L"performance", L"threads", L"999", ini.c_str());
    CHECK(LoadSettingsFrom(ini).threads == 128);
    CHECK(SaveSettingsTo(ini, DefaultSettings()));
    const Settings defaults = LoadSettingsFrom(ini);
    CHECK(defaults.profile == Profile::Balanced);
    CHECK(defaults.threads == 8);
    CHECK(defaults.conflict == Conflict::Skip);
    CHECK(defaults.retries == 2);
    CHECK(defaults.waitSec == 1);
    CHECK(!defaults.unbuffered);
    CHECK(!defaults.restartable);
    CHECK(!defaults.dataOnly);
    CHECK(!defaults.detailLog);
    wchar_t tempDir[MAX_PATH];
    CHECK(GetTempPathW(MAX_PATH, tempDir) > 0);
    const std::wstring defaultLog = DefaultOpLogPath();
    CHECK(defaultLog.rfind(tempDir, 0) == 0);
    CHECK(defaultLog.size() > std::wcslen(tempDir) && defaultLog.compare(defaultLog.size() - 15, 15, L"robocopywcx.log") == 0);
    CHECK(std::wcscmp(ProfileLabel(Profile::Balanced), L"Сбалансированный") == 0);
    DeleteFileW(ini.c_str());

    const std::wstring exe = ResolveRobocopy();
    CHECK(GetFileAttributesW(exe.c_str()) != INVALID_FILE_ATTRIBUTES);

    wchar_t countTemp[MAX_PATH];
    CHECK(GetTempPathW(MAX_PATH, countTemp) > 0);
    const std::wstring countRoot = std::wstring(countTemp) + L"rbc-count-" + std::to_wstring(GetCurrentProcessId()) + L"-src";
    const std::wstring countOther = std::wstring(countTemp) + L"rbc-count-" + std::to_wstring(GetCurrentProcessId()) + L"-out";
    RemoveTree(countRoot);
    RemoveTree(countOther);
    const std::wstring unusual = L"файл (1).txt";
    CHECK(CreateDirectoryW(countRoot.c_str(), nullptr));
    CHECK(CreateDirectoryW(countOther.c_str(), nullptr));
    CHECK(CreateDirectoryW(JoinPath(countRoot, L"empty").c_str(), nullptr));
    CHECK(CreateDirectoryW(JoinPath(countRoot, L"nested").c_str(), nullptr));
    CHECK(Touch(JoinPath(countRoot, L"a.txt")));
    CHECK(Touch(JoinPath(countRoot, unusual)));
    CHECK(Touch(JoinPath(countRoot, L"nested\\b.txt")));
    CHECK(Touch(JoinPath(countOther, L"c.txt")));
    CHECK(MakeJunction(JoinPath(countRoot, L"link"), countOther));

    CopyJob listed;
    listed.srcDir = countRoot;
    listed.names = {L"a.txt", unusual, L"missing.txt", L"empty"};
    CHECK(CountCopyFiles(listed) == 2);

    CopyJob tree;
    tree.srcDir = countRoot;
    tree.recursive = true;
    CHECK(CountCopyFiles(tree) == 3);

    CopyJob absent;
    absent.srcDir = JoinPath(countRoot, L"no-such");
    absent.recursive = true;
    CHECK(CountCopyFiles(absent) == 0);
    RemoveTree(countRoot);
    RemoveTree(countOther);

    if (g_failed) {
        std::fwprintf(stderr, L"%d checks failed\n", g_failed);
        return 1;
    }
    std::wprintf(L"ok\n");
    return 0;
}
