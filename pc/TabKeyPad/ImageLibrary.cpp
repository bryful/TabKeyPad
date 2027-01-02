#include "ImageLibrary.h"
#include "AppSwitcher.h"
#include "ImageLoader.h"
#include <windows.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <algorithm>
#include <fstream>
#include <iterator>

bool isImageFile(const std::filesystem::path& path)
{
    const std::wstring extension = path.extension();
    for (const wchar_t* name : { L".png", L".jpg", L".jpeg", L".bmp", L".gif", L".webp", L".ico", L".tif", L".tiff" })
    {
        if (isSameName(extension, name))
        {
            return true;
        }
    }
    return false;
}

namespace
{
    std::vector<std::filesystem::path> imageFiles(const std::filesystem::path& folder)
    {
        std::vector<std::filesystem::path> files;
        if (std::filesystem::is_directory(folder))
        {
            for (const auto& entry : std::filesystem::directory_iterator(folder))
            {
                if (entry.is_regular_file() && isImageFile(entry.path()))
                {
                    files.push_back(entry.path());
                }
            }
        }
        return files;
    }
}

bool isSameFile(const std::filesystem::path& a, const std::filesystem::path& b)
{
    std::error_code error;
    const auto size = std::filesystem::file_size(a, error);
    if (error || size != std::filesystem::file_size(b, error) || error)
    {
        return false;
    }
    std::ifstream first(a, std::ios::binary);
    std::ifstream second(b, std::ios::binary);
    return first && second && std::equal(std::istreambuf_iterator<char>(first), {}, std::istreambuf_iterator<char>(second), {});
}

std::vector<std::wstring> listImages(const std::filesystem::path& folder)
{
    std::vector<std::filesystem::path> files = imageFiles(folder);
    // 拡張子を除いて比べ、"Copy"を"Copy-2"より先にする
    std::sort(files.begin(), files.end(), [](const auto& a, const auto& b)
    {
        const int order = StrCmpLogicalW(a.stem().c_str(), b.stem().c_str());
        return order != 0 ? order < 0 : a.native() < b.native();
    });
    std::vector<std::wstring> names;
    for (const auto& file : files)
    {
        if (std::none_of(names.begin(), names.end(), [&](const std::wstring& name) { return isSameFile(folder / name, file); }))
        {
            names.push_back(file.filename());
        }
    }
    return names;
}

std::vector<std::wstring> findSameImages(const std::filesystem::path& folder, const std::wstring& name)
{
    std::vector<std::wstring> names;
    for (const auto& file : imageFiles(folder))
    {
        if (isSameFile(folder / name, file))
        {
            names.push_back(file.filename());
        }
    }
    return names;
}

bool moveToRecycleBin(const std::filesystem::path& folder, const std::vector<std::wstring>& names)
{
    if (names.empty())
    {
        return false;
    }
    // パスを'\0'で区切って並べ、最後にもう1つ'\0'を置く
    std::wstring paths;
    for (const std::wstring& name : names)
    {
        paths += (folder / name).wstring() + L'\0';
    }
    SHFILEOPSTRUCTW operation{};
    operation.wFunc = FO_DELETE;
    operation.pFrom = paths.c_str();
    operation.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
    return SHFileOperationW(&operation) == 0 && !operation.fAnyOperationsAborted;
}

std::wstring addToLibrary(const std::filesystem::path& folder, const std::filesystem::path& path)
{
    loadImage(path); // 読めない画像は登録しない
    std::filesystem::create_directories(folder);
    for (const std::wstring& name : listImages(folder))
    {
        if (isSameFile(folder / name, path))
        {
            return name;
        }
    }
    // 元のファイルを動かしても表示できるよう、設定フォルダーへ複製する
    std::filesystem::path name = path.filename();
    for (int number = 2; std::filesystem::exists(folder / name); ++number)
    {
        name = path.stem().wstring() + L"-" + std::to_wstring(number) + path.extension().wstring();
    }
    std::filesystem::copy_file(path, folder / name);
    return name;
}
