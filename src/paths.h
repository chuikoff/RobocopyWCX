#pragma once

#include "util.h"

enum class PathKind { Missing, File, Directory };

std::wstring StripExtended(std::wstring_view path);
std::wstring ToExtended(const std::wstring& path);
std::wstring Canon(const std::wstring& path);
std::wstring FullPath(const std::wstring& path);
bool IsSameOrInside(const std::wstring& path, const std::wstring& parent);
std::wstring DestinationFromPacked(const std::wstring& packedFile, const std::wstring& subPath);
PathKind KindOf(const std::wstring& path);
bool EnsureDirectory(const std::wstring& directory);
unsigned long long FileSizeOf(const std::wstring& path, bool* ok);
