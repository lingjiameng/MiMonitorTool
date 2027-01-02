#pragma once

#include <windows.h>
#include <shlobj.h>

#include <mutex>
#include <string>

namespace Log
{
    inline std::wstring DirectoryPath()
    {
        wchar_t* appData = nullptr;
        std::wstring base;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &appData)) && appData)
        {
            base = appData;
            CoTaskMemFree(appData);
        }
        else
        {
            wchar_t tmp[MAX_PATH]{};
            GetTempPathW(MAX_PATH, tmp);
            base = tmp;
        }
        std::wstring dir = base + L"\\GProControl";
        CreateDirectoryW(dir.c_str(), nullptr);
        std::wstring logsDir = dir + L"\\logs";
        CreateDirectoryW(logsDir.c_str(), nullptr);
        return logsDir;
    }

    inline std::wstring FilePath()
    {
        return DirectoryPath() + L"\\gprocontrol.log";
    }

    inline std::wstring Directory() { return DirectoryPath(); }
    inline std::wstring Path() { return FilePath(); }

    inline void Line(std::wstring const& message)
    {
        static std::mutex lock;
        std::lock_guard<std::mutex> guard(lock);

        SYSTEMTIME now{};
        GetLocalTime(&now);
        wchar_t prefix[64]{};
        swprintf_s(prefix, L"[%04u-%02u-%02u %02u:%02u:%02u.%03u] ",
            now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond, now.wMilliseconds);
        std::wstring full = std::wstring(prefix) + message + L"\r\n";

        OutputDebugStringW(full.c_str());

        int utf8Len = WideCharToMultiByte(CP_UTF8, 0, full.data(), static_cast<int>(full.size()), nullptr, 0, nullptr, nullptr);
        if (utf8Len <= 0) return;
        std::string bytes(static_cast<size_t>(utf8Len), '\0');
        WideCharToMultiByte(CP_UTF8, 0, full.data(), static_cast<int>(full.size()), bytes.data(), utf8Len, nullptr, nullptr);

        constexpr LONGLONG kMaxLogBytes = 4LL * 1024 * 1024;
        std::wstring path = FilePath();
        HANDLE file = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file != INVALID_HANDLE_VALUE)
        {
            LARGE_INTEGER sz{};
            if (GetFileSizeEx(file, &sz) && sz.QuadPart >= kMaxLogBytes)
            {
                CloseHandle(file);
                std::wstring backup = path + L".1";
                MoveFileExW(path.c_str(), backup.c_str(), MOVEFILE_REPLACE_EXISTING);
                file = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE,
                    nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            }
            if (file != INVALID_HANDLE_VALUE)
            {
                DWORD written = 0;
                WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr);
                CloseHandle(file);
            }
        }
    }
}
