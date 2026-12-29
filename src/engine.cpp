#include "engine.h"

#include "argv.h"
#include "oplog.h"
#include "paths.h"
#include "select.h"
#include "wcxhead.h"

#include <cwctype>
#include <unordered_map>
#include <unordered_set>

namespace {

constexpr int kChunk = 2147483647;

struct DropLog {
    std::wstring path;
    bool keep = true;
    ~DropLog() {
        if (!keep && !path.empty()) DeleteFileW(path.c_str());
    }
};

void Notify(const wchar_t* text) {
    if (EnvFlag(L"ROBOCOPYWCX_NOUI")) return;
    MessageBoxW(nullptr, text, L"Robocopy WCX", MB_OK | MB_ICONWARNING | MB_SETFOREGROUND);
}

bool ReportChunks(const CopyRequest& request, const wchar_t* name, unsigned long long bytes) {
    if (!request.progress) return true;
    if (bytes == 0) return request.progress(name, 0);
    while (bytes > 0) {
        const int part = bytes > static_cast<unsigned long long>(kChunk) ? kChunk : static_cast<int>(bytes);
        if (!request.progress(name, part)) return false;
        bytes -= static_cast<unsigned long long>(part);
    }
    return true;
}

bool BadOption(const std::wstring& arg) {
    if (arg.empty() || arg[0] != L'/') return false;
    return StartsWithInvariant(arg, L"/MIR") || StartsWithInvariant(arg, L"/PURGE") || StartsWithInvariant(arg, L"/MOV") ||
           StartsWithInvariant(arg, L"/IPG") || StartsWithInvariant(arg, L"/EFSRAW") || StartsWithInvariant(arg, L"/LFSM") ||
           EqualInvariant(arg, L"/S");
}

class UnilogReader {
public:
    ~UnilogReader() { Close(); }

    template <typename Fn>
    bool Poll(const std::wstring& path, Fn&& onHit) {
        if (!Ensure(path)) return true;
        unsigned char buf[8192];
        for (;;) {
            DWORD got = 0;
            if (!ReadFile(file_.get(), buf, sizeof(buf), &got, nullptr)) break;
            if (got == 0) break;
            raw_.append(reinterpret_cast<const char*>(buf), got);
        }
        if (!Decide()) return true;
        const size_t end = raw_.size() & ~size_t{1};
        while (pos_ + 1 < end) {
            const wchar_t ch = static_cast<wchar_t>(static_cast<unsigned char>(raw_[pos_]) |
                                                    (static_cast<unsigned char>(raw_[pos_ + 1]) << 8));
            pos_ += 2;
            if (ch == L'\n') {
                if (!partial_.empty() && partial_.back() == L'\r') partial_.pop_back();
                if (!Emit(onHit)) return false;
                partial_.clear();
            } else if (ch != 0) {
                if (partial_.size() < 65536) partial_.push_back(ch);
            }
        }
        if (pos_ > (1u << 20) && pos_ <= raw_.size()) {
            raw_.erase(raw_.begin(), raw_.begin() + static_cast<std::ptrdiff_t>(pos_));
            pos_ = 0;
        }
        return true;
    }

    template <typename Fn>
    bool Flush(Fn&& onHit) {
        if (!partial_.empty()) {
            if (!partial_.empty() && partial_.back() == L'\r') partial_.pop_back();
            if (!Emit(onHit)) return false;
            partial_.clear();
        }
        return true;
    }

    void Close() { file_.reset(); }

private:
    bool Ensure(const std::wstring& path) {
        if (file_) return true;
        HANDLE opened = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                    nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (opened == INVALID_HANDLE_VALUE) return false;
        file_.reset(opened);
        return true;
    }

    bool Decide() {
        if (decided_) return true;
        if (raw_.size() < 2) return false;
        if (static_cast<unsigned char>(raw_[0]) == 0xFF && static_cast<unsigned char>(raw_[1]) == 0xFE) pos_ = 2;
        decided_ = true;
        return true;
    }

    template <typename Fn>
    bool Emit(Fn&& onHit) {
        LogHit hit;
        if (!ParseDataLine(partial_, hit)) return true;
        return onHit(hit);
    }

    Handle file_;
    std::string raw_;
    size_t pos_ = 0;
    bool decided_ = false;
    std::wstring partial_;
};

struct Proc {
    Handle process;
    Handle thread;
    Handle job;
};

enum class StartCode { Ok, CreateFailed, AssignFailed };

StartCode StartProc(const std::wstring& exe, const std::wstring& command, const std::wstring& work, DWORD extra, Proc& proc) {
    std::vector<wchar_t> buffer(command.begin(), command.end());
    buffer.push_back(L'\0');
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION created{};
    const DWORD flags = CREATE_NO_WINDOW | CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT | extra;
    if (!CreateProcessW(exe.c_str(), buffer.data(), nullptr, nullptr, FALSE, flags, nullptr, work.c_str(), &startup, &created)) {
        return StartCode::CreateFailed;
    }
    proc.process.reset(created.hProcess);
    proc.thread.reset(created.hThread);
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (!job) return StartCode::AssignFailed;
    proc.job.reset(job);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)) ||
        !AssignProcessToJobObject(job, proc.process.get())) {
        return StartCode::AssignFailed;
    }
    if (ResumeThread(proc.thread.get()) == static_cast<DWORD>(-1)) return StartCode::CreateFailed;
    return StartCode::Ok;
}

bool Launch(const std::wstring& exe, const std::wstring& command, const std::wstring& work, Proc& proc) {
    StartCode code = StartProc(exe, command, work, 0, proc);
    if (code == StartCode::Ok) return true;
    if (code == StartCode::CreateFailed) return false;
    if (proc.process) TerminateProcess(proc.process.get(), 1);
    proc = Proc{};
    code = StartProc(exe, command, work, CREATE_BREAKAWAY_FROM_JOB, proc);
    if (code == StartCode::Ok) return true;
    if (code == StartCode::CreateFailed) return false;
    proc.job.reset();
    return proc.thread && ResumeThread(proc.thread.get()) != static_cast<DWORD>(-1);
}

void KillTree(Proc& proc) {
    if (proc.job) {
        TerminateJobObject(proc.job.get(), 1);
    } else if (proc.process) {
        TerminateProcess(proc.process.get(), 1);
    }
    if (proc.process) WaitForSingleObject(proc.process.get(), 5000);
}

std::wstring TempLogPath() {
    static volatile LONG sequence = 0;
    const LONG number = InterlockedIncrement(&sequence);
    SYSTEMTIME now{};
    GetLocalTime(&now);
    wchar_t name[80];
    swprintf(name, 80, L"robocopy-%04u%02u%02u-%02u%02u%02u-%lu-%ld.log", now.wYear, now.wMonth, now.wDay, now.wHour,
             now.wMinute, now.wSecond, GetCurrentProcessId(), number);
    return JoinPath(LogDirectory(), name);
}

struct TrackedFile {
    std::wstring display;
    unsigned long long size = 0;
    bool reported = false;
};

struct RunStatus {
    bool started = false;
    bool cancelled = false;
    bool failed = false;
    DWORD code = 0;
    int logged = 0;
};

RunStatus RunJob(const CopyRequest& request, const std::wstring& exe, const std::wstring& work, const CopyJob& job,
                 const Settings& settings, const std::vector<std::wstring>& names, std::unordered_set<std::wstring>& reported) {
    RunStatus status;
    if (!job.recursive && names.empty()) return status;
    const std::wstring logPath = TempLogPath();
    DropLog drop;
    drop.path = logPath;
    drop.keep = settings.detailLog;
    const std::wstring src = ToExtended(job.srcDir);
    const std::wstring dst = ToExtended(job.dstDir);
    const auto args = BuildRobocopyArgs(src, dst, names, job.recursive, settings, logPath);
    for (const auto& arg : args) {
        if (BadOption(arg)) {
            status.failed = true;
            status.code = 16;
            return status;
        }
    }
    if (!job.recursive && names.empty()) {
        return status;
    }

    std::vector<TrackedFile> tracked;
    std::unordered_map<std::wstring, size_t> index;
    tracked.reserve(job.planned.size());
    for (const auto& planned : job.planned) {
        TrackedFile item;
        item.display = planned;
        bool known = false;
        item.size = FileSizeOf(planned, &known);
        item.display = FullPath(planned);
        const std::wstring key = Canon(item.display);
        if (!index.count(key)) {
            index.emplace(key, tracked.size());
            tracked.push_back(std::move(item));
        }
    }

    Proc proc;
    const std::wstring command = BuildCommandLine(ToExtended(exe), args);
    if (!Launch(ToExtended(exe), command, work, proc)) {
        status.failed = true;
        return status;
    }
    status.started = true;

    auto accept = [&](const LogHit& hit) -> bool {
        if (hit.path.empty()) return true;
        const std::wstring key = Canon(hit.path);
        if (!reported.insert(key).second) return true;
        const auto found = index.find(key);
        if (found == index.end()) {
            ++status.logged;
            return ReportChunks(request, hit.path.c_str(), hit.bytes);
        }
        TrackedFile& item = tracked[found->second];
        item.reported = true;
        ++status.logged;
        return ReportChunks(request, item.display.c_str(), item.size);
    };

    UnilogReader reader;
    bool cancelled = request.progress && !request.progress(nullptr, 0);
    if (!cancelled) {
        for (;;) {
            bool sawFile = false;
            auto watch = [&](const LogHit& hit) {
                const int loggedBefore = status.logged;
                const bool keep = accept(hit);
                if (status.logged != loggedBefore) sawFile = true;
                return keep;
            };
            if (!reader.Poll(logPath, watch)) {
                cancelled = true;
                break;
            }
            const DWORD wait = WaitForSingleObject(proc.process.get(), 200);
            if (!reader.Poll(logPath, watch)) {
                cancelled = true;
                break;
            }
            if (wait == WAIT_OBJECT_0) break;
            if (wait != WAIT_TIMEOUT) {
                status.failed = true;
                break;
            }
            if (!sawFile && request.progress && !request.progress(nullptr, 0)) {
                cancelled = true;
                break;
            }
        }
    }
    reader.Flush(accept);
    reader.Close();

    if (cancelled) {
        KillTree(proc);
        status.cancelled = true;
        return status;
    }
    if (status.failed && !proc.process) {
        return status;
    }
    DWORD code = 1;
    if (!GetExitCodeProcess(proc.process.get(), &code) || code == STILL_ACTIVE) {
        KillTree(proc);
        status.failed = true;
        status.code = 16;
        return status;
    }
    status.code = code;
    if (code > 7) status.failed = true;
    return status;
}

bool Conflicts(const std::wstring& srcRoot, const std::wstring& destRoot, const std::vector<CopyJob>& jobs) {
    if (Canon(destRoot) == Canon(srcRoot)) return true;
    for (const auto& job : jobs) {
        if (job.recursive) {
            if (IsSameOrInside(job.dstDir, job.srcDir) || IsSameOrInside(destRoot, job.srcDir)) return true;
        } else if (Canon(job.dstDir) == Canon(job.srcDir)) {
            return true;
        }
    }
    return false;
}

}  // namespace

bool ParseDataLine(const std::wstring& line, LogHit& hit) {
    size_t index = 0;
    while (index < line.size() && iswspace(line[index])) ++index;
    if (index >= line.size() || !iswdigit(line[index])) return false;
    unsigned long long bytes = 0;
    int digits = 0;
    while (index < line.size() && iswdigit(line[index])) {
        if (++digits > 18) return false;
        bytes = bytes * 10ull + static_cast<unsigned long long>(line[index] - L'0');
        ++index;
    }
    while (index < line.size() && iswspace(line[index])) ++index;
    if (index >= line.size()) return false;
    std::wstring path = line.substr(index);
    while (!path.empty() && iswspace(path.back())) path.pop_back();
    if (!IsAbsolutePath(path)) return false;
    hit.bytes = bytes;
    hit.path = std::move(path);
    return true;
}

int RunCopy(const CopyRequest& request) {
    const unsigned long long started = GetTickCount64();
    OpLogInfo log;
    log.settings = LoadSettings();
    int result = 0;
    const auto finish = [&](int code, const wchar_t* note, bool hasRobo, unsigned robo, int files, int errors) {
        result = code;
        log.pluginCode = code;
        log.note = note;
        log.hasRobocopyCode = hasRobo;
        log.robocopyCode = robo;
        log.files = files;
        log.errors = errors;
        log.elapsedMs = GetTickCount64() - started;
        try {
            if (!WriteOpLog(log) && !EnvFlag(L"ROBOCOPYWCX_NOUI")) Notify(L"Не удалось записать журнал операций.");
        } catch (...) {
        }
        return code;
    };

    std::wstring packed = request.packedFile ? request.packedFile : L"";
    std::wstring packedFull = packed.empty() ? std::wstring() : FullPath(packed);
    const bool packedExisted = !packedFull.empty() && KindOf(packedFull) != PathKind::Missing;
    struct RbcGuard {
        std::wstring path;
        bool existed = false;
        ~RbcGuard() {
            if (path.empty() || existed) return;
            WIN32_FILE_ATTRIBUTE_DATA info{};
            const std::wstring extended = ToExtended(path);
            if (!GetFileAttributesExW(extended.c_str(), GetFileExInfoStandard, &info)) return;
            if (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return;
            const unsigned long long size = (static_cast<unsigned long long>(info.nFileSizeHigh) << 32) | info.nFileSizeLow;
            if (size == 0) DeleteFileW(extended.c_str());
        }
    } rbc{packedFull, packedExisted};

    log.source = request.srcPath ? FullPath(request.srcPath) : std::wstring();
    const std::wstring sub = request.subPath ? request.subPath : L"";
    log.destination = DestinationFromPacked(packed, sub);
    if (!log.destination.empty()) log.destination = FullPath(log.destination);

    if (request.flags & PK_PACK_MOVE_FILES) {
        Notify(L"Перемещение (удаление исходных файлов) этим плагином не поддерживается. Снимите флажок «Переместить в архив» и повторите операцию.");
        return finish(E_NOT_SUPPORTED, L"перемещение не поддерживается", false, 0, 0, 0);
    }
    if (packed.empty() || log.destination.empty() || log.source.empty()) {
        Notify(L"Не удалось определить каталог назначения.");
        return finish(E_ECREATE, L"каталог назначения", false, 0, 0, 0);
    }
    if (!request.addList || !request.addList[0]) {
        Notify(L"Нет файлов для копирования.");
        return finish(E_NO_FILES, L"нет файлов", false, 0, 0, 0);
    }

    const std::wstring exe = ResolveRobocopy();
    if (exe.empty() || KindOf(exe) != PathKind::File) {
        Notify(L"Не найден Robocopy.exe в каталоге Windows.");
        return finish(E_EOPEN, L"не найден Robocopy.exe", false, 0, 0, 0);
    }
    if (KindOf(log.source) != PathKind::Directory) {
        Notify(L"Исходный каталог недоступен.");
        return finish(E_EOPEN, L"недоступен источник", false, 0, 0, 0);
    }

    bool incomplete = false;
    auto entries = ParseAddList(request.addList, &incomplete);
    if (incomplete) {
        Notify(L"Список файлов слишком велик. Копирование не выполнено.");
        return finish(E_TOO_MANY_FILES, L"слишком много файлов", false, 0, 0, 0);
    }
    MarkDirectories(entries, log.source);
    const bool savePaths = (request.flags & PK_PACK_SAVE_PATHS) != 0;
    const auto jobs = BuildJobs(entries, log.source, log.destination, savePaths);
    if (jobs.empty()) {
        Notify(L"Нет файлов для копирования.");
        return finish(E_NO_FILES, L"нет файлов", false, 0, 0, 0);
    }
    if (Conflicts(log.source, log.destination, jobs)) {
        Notify(L"Каталог назначения совпадает с источником или находится внутри копируемого каталога.");
        return finish(E_NOT_SUPPORTED, L"назначение внутри источника", false, 0, 0, 0);
    }
    if (KindOf(log.destination) == PathKind::File) {
        Notify(L"Назначение существует и является файлом. Копирование не выполнено.");
        return finish(E_ECREATE, L"назначение является файлом", false, 0, 0, 0);
    }
    if (!EnsureDirectory(log.destination)) {
        Notify(L"Не удалось создать каталог назначения.");
        return finish(E_ECREATE, L"не удалось создать назначение", false, 0, 0, 0);
    }

    wchar_t workBuf[MAX_PATH];
    const std::wstring work = GetSystemDirectoryW(workBuf, MAX_PATH) ? std::wstring(workBuf) : std::wstring(L"C:\\Windows\\System32");

    int files = 0;
    int errors = 0;
    unsigned worst = 0;
    bool anyError = false;
    bool missing = false;
    bool sawRobo = false;
    for (const auto& job : jobs) {
        if (KindOf(job.srcDir) != PathKind::Directory) {
            Notify(L"Исходный каталог недоступен.");
            return finish(E_EOPEN, L"недоступен источник", sawRobo, worst, files, errors);
        }
        if (!EnsureDirectory(job.dstDir)) {
            Notify(L"Не удалось создать каталог назначения.");
            return finish(E_ECREATE, L"не удалось создать назначение", sawRobo, worst, files, errors);
        }
        std::vector<std::vector<std::wstring>> batches;
        const std::wstring sampleLog = TempLogPath();
        if (job.recursive) {
            batches.push_back({});
        } else {
            const auto split = SplitFileList(exe, ToExtended(job.srcDir), ToExtended(job.dstDir), job.names, log.settings, sampleLog,
                                             kCommandLimit - 48);
            if (!split.ok || split.batches.empty()) {
                Notify(L"Имя файла не помещается в командную строку Robocopy.");
                return finish(E_EWRITE, L"слишком длинная командная строка", sawRobo, worst, files, errors);
            }
            batches = split.batches;
        }
        std::unordered_set<std::wstring> reported;
        bool jobFailed = false;
        for (const auto& batch : batches) {
            const RunStatus status = RunJob(request, exe, work, job, log.settings, job.recursive ? std::vector<std::wstring>{} : batch, reported);
            if (status.cancelled) return finish(E_EABORTED, L"отмена", sawRobo, worst, files, errors);
            if (!status.started || status.failed && status.code == 0) {
                Notify(L"Не удалось запустить Robocopy.exe.");
                return finish(E_EOPEN, L"не удалось запустить Robocopy.exe", sawRobo, worst, files, errors);
            }
            sawRobo = true;
            const DWORD code = status.code;
            if (code <= 7) {
                if (!anyError && code > worst) worst = code;
            } else {
                anyError = true;
                jobFailed = true;
                ++errors;
                if (code > worst) worst = code;
                if (code > 31 || (code & 16u)) {
                    if (code > 31) Notify(L"Процесс Robocopy завершился аварийно.");
                    else Notify((L"Копирование завершилось с ошибкой. Код Robocopy: " + std::to_wstring(code) + L" (" + DescribeRobocopyCode(code) + L").").c_str());
                    return finish(E_EWRITE, L"ошибка копирования", true, worst, files, errors);
                }
            }
        }
        if (!jobFailed) {
            int missed = 0;
            for (const auto& planned : job.planned) {
                if (!reported.insert(Canon(planned)).second) continue;
                bool known = false;
                const unsigned long long size = FileSizeOf(planned, &known);
                if (!known) {
                    ++missed;
                    continue;
                }
                if (!ReportChunks(request, FullPath(planned).c_str(), size)) {
                    return finish(E_EABORTED, L"отмена", sawRobo, worst, files, errors);
                }
            }
            files += CountCopyFiles(job);
            if (missed) {
                errors += missed;
                missing = true;
            }
        }
    }
    if (missing) Notify(L"Часть файлов из выделения не найдена и не скопирована.");
    if (anyError) {
        Notify((L"Копирование завершилось с ошибкой. Код Robocopy: " + std::to_wstring(worst) + L" (" + DescribeRobocopyCode(worst) + L").").c_str());
        return finish(E_EWRITE, L"ошибка копирования", true, worst, files, errors);
    }
    if (missing) return finish(E_EWRITE, L"файл не найден", sawRobo, worst, files, errors);
    return finish(0, nullptr, sawRobo, worst, files, errors);
}
