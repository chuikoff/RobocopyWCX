#pragma once

#include "util.h"

struct Entry {
    std::wstring rel;
    bool directory = false;
};

struct CopyJob {
    std::wstring srcDir;
    std::wstring dstDir;
    bool recursive = false;
    std::vector<std::wstring> names;
    std::vector<std::wstring> planned;
};

std::vector<Entry> ParseAddList(const wchar_t* addList, bool* incomplete = nullptr);
void MarkDirectories(std::vector<Entry>& entries, const std::wstring& srcRoot);
std::vector<Entry> SelectRoots(const std::vector<Entry>& entries);
std::vector<CopyJob> BuildJobs(const std::vector<Entry>& entries, const std::wstring& srcRoot,
                               const std::wstring& destRoot, bool savePaths);
int CountCopyFiles(const CopyJob& job);
