#include "ScriptRunner.h"
#include "AppSwitcher.h"
#include <winrt/base.h>
#include <memory>
#include <vector>

namespace
{
    std::filesystem::path systemFile(const wchar_t* name)
    {
        wchar_t folder[MAX_PATH + 1];
        const UINT length = GetSystemDirectoryW(folder, ARRAYSIZE(folder));
        return length > 0 && length < ARRAYSIZE(folder) ? std::filesystem::path(folder) / name : std::filesystem::path();
    }

    std::wstring lastError()
    {
        return std::wstring(winrt::hresult_error(HRESULT_FROM_WIN32(GetLastError())).message());
    }
}

bool isScriptFile(const std::filesystem::path& path)
{
    const std::wstring extension = path.extension();
    return isSameName(extension, L".ps1") || isSameName(extension, L".bat") || isSameName(extension, L".cmd");
}

std::wstring runScript(const ScriptTarget& script)
{
    if (script.path.empty())
    {
        return L"実行するスクリプトが指定されていません";
    }
    const std::filesystem::path path(script.path);
    const std::wstring name = path.filename();
    std::error_code error;
    if (!path.is_absolute() || !std::filesystem::is_regular_file(path, error))
    {
        return script.path + L" が見つかりません";
    }
    if (!isScriptFile(path))
    {
        return name + L" は実行できません。.ps1、.bat、.cmdを指定してください";
    }
    const bool isHidden = script.window == ScriptWindow::Hidden;
    const bool isKept = script.window == ScriptWindow::Keep;
    const std::wstring file = L"\"" + path.wstring() + L"\"" + (script.arguments.empty() ? L"" : L" ") + script.arguments;
    std::filesystem::path program;
    std::wstring command;
    if (isSameName(path.extension(), L".ps1"))
    {
        program = resolveApp(L"pwsh.exe");
        if (program.empty())
        {
            program = systemFile(L"WindowsPowerShell\\v1.0\\powershell.exe");
        }
        // 画面がないときに入力を求められても、待ち続けずに失敗させる
        command = std::wstring(L"-NoLogo -NoProfile ") + (isHidden ? L"-NonInteractive " : isKept ? L"-NoExit " : L"") + L"-File " + file;
    }
    else
    {
        program = systemFile(L"cmd.exe");
        // /sを付けると外側の引用符だけが外れ、空白や記号を含むパスもそのまま渡る
        command = std::wstring(isKept ? L"/d /s /k \"" : L"/d /s /c \"") + file + L"\"";
    }
    command = L"\"" + program.wstring() + L"\" " + command;

    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    DWORD flags = EXTENDED_STARTUPINFO_PRESENT;
    winrt::file_handle empty;
    HANDLE inherited = nullptr;
    std::vector<BYTE> attributeBuffer;
    std::unique_ptr<_PROC_THREAD_ATTRIBUTE_LIST, decltype(&DeleteProcThreadAttributeList)> attributes(nullptr, DeleteProcThreadAttributeList);
    if (isHidden)
    {
        flags |= CREATE_NO_WINDOW;
        // pauseなどで止まらないよう、入力は空にする。待ち受けポートを引き継がせないため、渡すハンドルを限定する
        SECURITY_ATTRIBUTES inherit{ sizeof(inherit), nullptr, TRUE };
        empty.attach(CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr));
        inherited = empty.get();
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
        attributeBuffer.resize(size);
        const auto list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributeBuffer.data());
        if (!empty || !InitializeProcThreadAttributeList(list, 1, 0, &size))
        {
            return name + L" の実行を準備できません: " + lastError();
        }
        attributes.reset(list);
        if (!UpdateProcThreadAttribute(list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &inherited, sizeof(inherited), nullptr, nullptr))
        {
            return name + L" の実行を準備できません: " + lastError();
        }
        startup.lpAttributeList = list;
        startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        startup.StartupInfo.hStdInput = inherited;
        startup.StartupInfo.hStdOutput = inherited;
        startup.StartupInfo.hStdError = inherited;
    }
    else
    {
        flags |= CREATE_NEW_CONSOLE;
        // 直前に入力を送ったプロセスだけが前面に画面を出せるため、何も起きないマウス入力を送る
        INPUT input{};
        input.type = INPUT_MOUSE;
        SendInput(1, &input, sizeof(input));
    }
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, isHidden, flags, nullptr, path.parent_path().c_str(), &startup.StartupInfo, &process))
    {
        return name + L" を実行できません: " + lastError();
    }
    const winrt::handle processHandle{ process.hProcess };
    CloseHandle(process.hThread);
    if (!isHidden)
    {
        return {};
    }
    DWORD exitCode = 0;
    WaitForSingleObject(processHandle.get(), INFINITE);
    GetExitCodeProcess(processHandle.get(), &exitCode);
    return exitCode == 0 ? L"" : name + L" が失敗しました（終了コード " + std::to_wstring(static_cast<int>(exitCode)) + L"）";
}
