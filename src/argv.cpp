#include "argv.h"

std::wstring QuoteArg(const std::wstring& arg) {
    if (arg.empty()) return L"\"\"";
    bool quote = false;
    for (wchar_t ch : arg) {
        if (ch == L' ' || ch == L'\t' || ch == L'"') {
            quote = true;
            break;
        }
    }
    if (!quote) return arg;

    std::wstring out;
    out.push_back(L'"');
    size_t slashes = 0;
    for (wchar_t ch : arg) {
        if (ch == L'\\') {
            ++slashes;
            continue;
        }
        if (ch == L'"') {
            out.append(slashes * 2 + 1, L'\\');
            out.push_back(L'"');
            slashes = 0;
            continue;
        }
        if (slashes) {
            out.append(slashes, L'\\');
            slashes = 0;
        }
        out.push_back(ch);
    }
    if (slashes) out.append(slashes * 2, L'\\');
    out.push_back(L'"');
    return out;
}

std::wstring BuildCommandLine(const std::wstring& exe, const std::vector<std::wstring>& args) {
    std::wstring line = QuoteArg(exe);
    for (const auto& arg : args) {
        line.push_back(L' ');
        line += QuoteArg(arg);
    }
    return line;
}

std::vector<std::wstring> BuildRobocopyArgs(const std::wstring& src, const std::wstring& dst,
                                            const std::vector<std::wstring>& files, bool recursive,
                                            const Settings& settings, const std::wstring& unilog) {
    std::vector<std::wstring> args;
    args.push_back(src);
    args.push_back(dst);
    if (!recursive) {
        for (const auto& file : files) args.push_back(file);
    }
    if (recursive) args.emplace_back(L"/E");
    args.emplace_back(L"/XJ");
    args.push_back(L"/MT:" + std::to_wstring(ClampInt(settings.threads, 1, 128)));
    args.push_back(L"/R:" + std::to_wstring(ClampInt(settings.retries, 0, 100)));
    args.push_back(L"/W:" + std::to_wstring(ClampInt(settings.waitSec, 0, 600)));
    if (settings.unbuffered) args.emplace_back(L"/J");
    if (settings.restartable) args.emplace_back(L"/Z");
    if (settings.conflict == Conflict::Skip) {
        args.emplace_back(L"/XC");
        args.emplace_back(L"/XN");
        args.emplace_back(L"/XO");
    } else if (settings.conflict == Conflict::Overwrite) {
        args.emplace_back(L"/IS");
        args.emplace_back(L"/IT");
    }
    if (settings.dataOnly) {
        args.emplace_back(L"/COPY:D");
        args.emplace_back(L"/NODCOPY");
    }
    if (settings.detailLog && !unilog.empty()) args.push_back(L"/UNILOG:" + unilog);
    args.emplace_back(L"/BYTES");
    args.emplace_back(L"/FP");
    args.emplace_back(L"/NJH");
    args.emplace_back(L"/NJS");
    args.emplace_back(L"/NDL");
    args.emplace_back(L"/NC");
    args.emplace_back(L"/NP");
    return args;
}

SplitFiles SplitFileList(const std::wstring& exe, const std::wstring& src, const std::wstring& dst,
                         const std::vector<std::wstring>& files, const Settings& settings,
                         const std::wstring& unilog, size_t limit) {
    SplitFiles result;
    if (files.empty()) {
        result.batches.push_back({});
        return result;
    }
    std::vector<std::wstring> batch;
    auto fits = [&](const std::vector<std::wstring>& names) {
        const auto args = BuildRobocopyArgs(src, dst, names, false, settings, unilog);
        return BuildCommandLine(exe, args).size() + 1 <= limit;
    };
    for (const auto& file : files) {
        std::vector<std::wstring> trial = batch;
        trial.push_back(file);
        if (!batch.empty() && !fits(trial)) {
            result.batches.push_back(batch);
            batch.clear();
            batch.push_back(file);
        } else {
            batch.push_back(file);
        }
        if (batch.size() == 1 && !fits(batch)) {
            result.ok = false;
            result.batches.clear();
            return result;
        }
    }
    if (!batch.empty()) result.batches.push_back(std::move(batch));
    return result;
}
