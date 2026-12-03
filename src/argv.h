#pragma once

#include "config.h"

#include <vector>

constexpr size_t kCommandLimit = 32767;

std::wstring QuoteArg(const std::wstring& arg);
std::wstring BuildCommandLine(const std::wstring& exe, const std::vector<std::wstring>& args);
std::vector<std::wstring> BuildRobocopyArgs(const std::wstring& src, const std::wstring& dst,
                                            const std::vector<std::wstring>& files, bool recursive,
                                            const Settings& settings, const std::wstring& unilog);

struct SplitFiles {
    bool ok = true;
    std::vector<std::vector<std::wstring>> batches;
};

SplitFiles SplitFileList(const std::wstring& exe, const std::wstring& src, const std::wstring& dst,
                         const std::vector<std::wstring>& files, const Settings& settings,
                         const std::wstring& unilog, size_t limit = kCommandLimit);
