#include "AppSwitcher.h"
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <appmodel.h>
#include <winrt/base.h>
#include <algorithm>

namespace
{
    std::wstring unquote(std::wstring text)
    {
        if (text.size() >= 2 && text.front() == L'"' && text.back() == L'"')
        {
            text = text.substr(1, text.size() - 2);
        }
        return text;
    }

    std::filesystem::path registeredPath(const std::wstring& name)
    {
        const std::wstring key = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\App Paths\\" + name;
        for (const HKEY root : { HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE })
        {
            wchar_t value[1024];
            DWORD size = sizeof(value);
            if (RegGetValueW(root, key.c_str(), nullptr, RRF_RT_REG_SZ, nullptr, value, &size) == ERROR_SUCCESS && value[0] != L'\0')
            {
                return unquote(value);
            }
        }
        return {};
    }

    std::filesystem::path processPath(DWORD processId)
    {
        const winrt::handle process{ OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId) };
        wchar_t path[1024];
        DWORD size = ARRAYSIZE(path);
        if (!process || !QueryFullProcessImageNameW(process.get(), 0, path, &size))
        {
            return {};
        }
        return path;
    }

    bool isAppWindow(HWND window)
    {
        DWORD cloaked = 0;
        DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
        const LONG_PTR style = GetWindowLongPtrW(window, GWL_EXSTYLE);
        return IsWindowVisible(window) && cloaked == 0 && GetWindow(window, GW_OWNER) == nullptr
            && (style & WS_EX_TOOLWINDOW) == 0 && GetWindowTextLengthW(window) > 0;
    }

    // 実行ファイルに書かれた製品の説明。なければファイル名
    std::wstring displayName(const std::filesystem::path& path)
    {
        DWORD handle = 0;
        std::vector<BYTE> data(GetFileVersionInfoSizeW(path.c_str(), &handle));
        struct Translation
        {
            WORD language;
            WORD codePage;
        };
        Translation* translation = nullptr;
        UINT size = 0;
        if (!data.empty() && GetFileVersionInfoW(path.c_str(), 0, static_cast<DWORD>(data.size()), data.data())
            && VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<void**>(&translation), &size) && size >= sizeof(Translation))
        {
            wchar_t key[64];
            swprintf_s(key, L"\\StringFileInfo\\%04x%04x\\FileDescription", translation->language, translation->codePage);
            wchar_t* text = nullptr;
            if (VerQueryValueW(data.data(), key, reinterpret_cast<void**>(&text), &size) && size > 1 && text[0] != L'\0')
            {
                return text;
            }
        }
        return path.stem();
    }

    struct AppList
    {
        std::vector<RunningApp> apps;
        std::vector<std::wstring> paths;
    };

    BOOL CALLBACK collectApp(HWND window, LPARAM parameter)
    {
        AppList& list = *reinterpret_cast<AppList*>(parameter);
        if (!isAppWindow(window))
        {
            return TRUE;
        }
        DWORD processId = 0;
        const std::filesystem::path path = windowProcess(window, &processId);
        const bool isKnown = std::any_of(list.paths.begin(), list.paths.end(), [&path](const std::wstring& item) { return isSameName(item, path); });
        // ApplicationFrameHostはストアアプリの枠で、起動先にはできない
        if (path.empty() || isKnown || processId == GetCurrentProcessId() || isSameName(path.filename(), L"ApplicationFrameHost.exe"))
        {
            return TRUE;
        }
        list.paths.push_back(path);
        RunningApp app{ displayName(path), path.filename(), path, L"" };
        // ストアアプリは実行ファイルを直接起動できないため、アプリIDで登録する
        const winrt::handle process{ OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, processId) };
        wchar_t id[APPLICATION_USER_MODEL_ID_MAX_LENGTH];
        UINT32 length = ARRAYSIZE(id);
        if (process && GetApplicationUserModelId(process.get(), &length, id) == ERROR_SUCCESS)
        {
            app.target = std::wstring(L"shell:AppsFolder\\") + id;
            app.process = app.executable;
        }
        list.apps.push_back(std::move(app));
        return TRUE;
    }

    struct Search
    {
        std::filesystem::path path;
        bool isFullPath = false;
        HWND found = nullptr;
    };

    BOOL CALLBACK findWindow(HWND window, LPARAM parameter)
    {
        Search& search = *reinterpret_cast<Search*>(parameter);
        if (!isAppWindow(window))
        {
            return TRUE;
        }
        const std::filesystem::path path = windowProcess(window);
        if (path.empty() || !isSameName(search.isFullPath ? path : path.filename(), search.path))
        {
            return TRUE;
        }
        if (isSameName(path.filename(), L"explorer.exe"))
        {
            // デスクトップやタスクバーも同じプロセスなので、フォルダーのウィンドウに限る
            wchar_t name[64]{};
            GetClassNameW(window, name, ARRAYSIZE(name));
            if (!isSameName(name, L"CabinetWClass"))
            {
                return TRUE;
            }
        }
        // 手前から順に列挙されるため、最初に見つかったものが最後に使ったウィンドウ
        search.found = window;
        return FALSE;
    }
}

bool isSameName(const std::wstring& a, const std::wstring& b)
{
    return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_EQUAL;
}

std::wstring normalizeUrl(const std::wstring& text)
{
    constexpr const wchar_t* SPACES = L" \t\r\n\u3000";
    const size_t first = text.find_first_not_of(SPACES);
    if (first == std::wstring::npos)
    {
        return {};
    }
    std::wstring url = text.substr(first, text.find_last_not_of(SPACES) - first + 1);
    for (const std::wstring scheme : { L"https://", L"http://" })
    {
        if (isSameName(url.substr(0, scheme.size()), scheme))
        {
            return scheme + url.substr(scheme.size());
        }
    }
    return BROWSER + url;
}

std::vector<RunningApp> listRunningApps()
{
    AppList list;
    EnumWindows(collectApp, reinterpret_cast<LPARAM>(&list));
    return std::move(list.apps);
}

std::filesystem::path resolveShortcut(const std::filesystem::path& path)
{
    if (!isSameName(path.extension(), L".lnk"))
    {
        return path;
    }
    const auto link = winrt::try_create_instance<IShellLinkW>(CLSID_ShellLink);
    wchar_t target[1024]{};
    if (!link || FAILED(link.as<IPersistFile>()->Load(path.c_str(), STGM_READ))
        || link->GetPath(target, ARRAYSIZE(target), nullptr, 0) != S_OK || target[0] == L'\0')
    {
        return path;
    }
    return target;
}

bool isListed(const std::wstring& list, const std::wstring& name)
{
    for (size_t position = 0; position <= list.size();)
    {
        const size_t end = std::min(list.find(L';', position), list.size());
        if (isSameName(list.substr(position, end - position), name))
        {
            return true;
        }
        position = end + 1;
    }
    return false;
}

std::filesystem::path resolveApp(const std::wstring& target)
{
    if (target.empty())
    {
        return {};
    }
    if (target.starts_with(L"https://") || target.starts_with(L"http://"))
    {
        wchar_t path[1024];
        DWORD size = ARRAYSIZE(path);
        return SUCCEEDED(AssocQueryStringW(ASSOCF_IS_PROTOCOL, ASSOCSTR_EXECUTABLE, L"https", L"open", path, &size)) ? path : L"";
    }
    if (target.starts_with(L"shell:"))
    {
        return target;
    }
    const std::filesystem::path path(target);
    std::error_code error;
    if (path.has_parent_path())
    {
        return std::filesystem::exists(path, error) ? path : std::filesystem::path();
    }
    if (const auto registered = registeredPath(target); !registered.empty())
    {
        return registered;
    }
    wchar_t found[1024];
    const DWORD length = SearchPathW(nullptr, target.c_str(), nullptr, ARRAYSIZE(found), found, nullptr);
    return length > 0 && length < ARRAYSIZE(found) ? std::filesystem::path(found) : std::filesystem::path();
}

std::filesystem::path windowProcess(HWND window, DWORD* id)
{
    DWORD processId = 0;
    GetWindowThreadProcessId(window, &processId);
    std::filesystem::path path = processPath(processId);
    if (isSameName(path.filename(), L"ApplicationFrameHost.exe"))
    {
        // ストアアプリは枠だけが別プロセスなので、中身のプロセスを調べる
        if (const HWND content = FindWindowExW(window, nullptr, L"Windows.UI.Core.CoreWindow", nullptr))
        {
            GetWindowThreadProcessId(content, &processId);
            path = processPath(processId);
        }
    }
    if (id != nullptr)
    {
        *id = processId;
    }
    return path;
}

bool activateApp(const AppTarget& app)
{
    Search search;
    if (!app.process.empty())
    {
        search.path = app.process;
    }
    else if (app.target == BROWSER)
    {
        search.path = resolveApp(app.target).filename();
    }
    else if (isSameName(std::filesystem::path(app.target).extension(), L".exe"))
    {
        search.path = app.target;
    }
    if (search.path.empty())
    {
        return false; // フォルダーや個別のURLは毎回開く
    }
    search.isFullPath = search.path.has_parent_path();
    EnumWindows(findWindow, reinterpret_cast<LPARAM>(&search));
    if (search.found == nullptr)
    {
        return false;
    }
    if (IsIconic(search.found))
    {
        ShowWindowAsync(search.found, SW_RESTORE);
    }
    // 直前に入力を送ったプロセスだけが前面を切り替えられるため、何も起きないマウス入力を送る
    INPUT input{};
    input.type = INPUT_MOUSE;
    SendInput(1, &input, sizeof(input));
    const HWND popup = GetLastActivePopup(search.found);
    SetForegroundWindow(popup != nullptr && IsWindowVisible(popup) ? popup : search.found);
    return true;
}

std::wstring launchApp(const AppTarget& app)
{
    std::wstring file = app.target;
    if (file == BROWSER)
    {
        file = resolveApp(file).wstring();
    }
    if (file.empty())
    {
        return L"起動するアプリやURLが指定されていません";
    }
    INPUT input{};
    input.type = INPUT_MOUSE;
    SendInput(1, &input, sizeof(input));
    SHELLEXECUTEINFOW info{ sizeof(info) };
    info.fMask = SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
    info.lpFile = file.c_str();
    info.nShow = SW_SHOWNORMAL;
    if (ShellExecuteExW(&info))
    {
        return {};
    }
    return app.target + L" を起動できません: " + std::wstring(winrt::hresult_error(HRESULT_FROM_WIN32(GetLastError())).message());
}
