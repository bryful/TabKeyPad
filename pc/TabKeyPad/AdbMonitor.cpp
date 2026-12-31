#include "AdbMonitor.h"
#include <winsock2.h>
#include <windows.h>
#include <ws2tcpip.h>
#include <winrt/base.h>
#include <charconv>
#include <memory>
#include <sstream>
#include <vector>

namespace
{
    constexpr uint16_t ADB_PORT = 5037;
    constexpr DWORD COMMAND_TIMEOUT = 15000;

    struct SocketHandle
    {
        SOCKET value = INVALID_SOCKET;
        ~SocketHandle()
        {
            if (value != INVALID_SOCKET)
            {
                closesocket(value);
            }
        }
    };

    bool receiveExact(SOCKET socket, char* buffer, size_t size, const std::stop_token& stop)
    {
        while (size > 0)
        {
            if (stop.stop_requested())
            {
                return false;
            }
            fd_set readable;
            FD_ZERO(&readable);
            FD_SET(socket, &readable);
            const timeval timeout{ 0, 300 * 1000 };
            const int ready = select(0, &readable, nullptr, nullptr, &timeout);
            if (ready == 0)
            {
                continue;
            }
            const int received = ready < 0 ? -1 : recv(socket, buffer, static_cast<int>(size), 0);
            if (received <= 0)
            {
                return false;
            }
            buffer += received;
            size -= received;
        }
        return true;
    }

    void waitFor(DWORD milliseconds, const std::stop_token& stop)
    {
        for (DWORD waited = 0; waited < milliseconds && !stop.stop_requested(); waited += 100)
        {
            Sleep(100);
        }
    }

    std::wstring environment(const wchar_t* name)
    {
        std::wstring value(GetEnvironmentVariableW(name, nullptr, 0), L'\0');
        if (!value.empty())
        {
            value.resize(GetEnvironmentVariableW(name, value.data(), static_cast<DWORD>(value.size())));
        }
        return value;
    }
}

std::filesystem::path findAdb()
{
    std::vector<std::filesystem::path> folders;
    if (const std::wstring local = environment(L"LOCALAPPDATA"); !local.empty())
    {
        folders.push_back(std::filesystem::path(local) / L"Android" / L"Sdk");
    }
    for (const wchar_t* name : { L"ANDROID_HOME", L"ANDROID_SDK_ROOT" })
    {
        if (const std::wstring folder = environment(name); !folder.empty())
        {
            folders.push_back(folder);
        }
    }
    for (const auto& folder : folders)
    {
        std::error_code error;
        const auto path = folder / L"platform-tools" / L"adb.exe";
        if (std::filesystem::is_regular_file(path, error))
        {
            return path;
        }
    }
    wchar_t found[MAX_PATH];
    const DWORD length = SearchPathW(nullptr, L"adb.exe", nullptr, MAX_PATH, found, nullptr);
    return length > 0 && length < MAX_PATH ? std::filesystem::path(found) : std::filesystem::path();
}

AdbMonitor::AdbMonitor(std::filesystem::path adb, uint16_t port, std::wstring token, std::function<void(std::wstring)> report)
    : adb_(std::move(adb)), port_(port), token_(std::move(token)), report_(std::move(report)),
      thread_([this](std::stop_token stop) { run(stop); })
{
}

bool AdbMonitor::isTabletFound() const
{
    return isTabletFound_;
}

void AdbMonitor::wakeTablet()
{
    request_ = Request::Wake;
}

void AdbMonitor::sleepTablet()
{
    request_ = Request::Sleep;
}

void AdbMonitor::removeMissing(const std::set<std::string>& online)
{
    std::erase_if(tablets_, [&online](const std::string& serial) { return !online.contains(serial); });
    isTabletFound_ = !tablets_.empty();
}

bool AdbMonitor::waitForData(uintptr_t socket, std::stop_token stop)
{
    while (!stop.stop_requested())
    {
        if (const Request request = request_.exchange(Request::None); request != Request::None)
        {
            const bool isWake = request == Request::Wake;
            const std::set<std::string> tablets = tablets_;
            for (const std::string& serial : tablets)
            {
                const std::wstring device(winrt::to_hstring(serial));
                std::string output;
                if (!runAdb(L"-s \"" + device + L"\" shell input keyevent " + (isWake ? L"WAKEUP" : L"SLEEP"), output))
                {
                    report_((isWake ? L"タブレットの画面を点けられません: " : L"タブレットをスリープさせられません: ") + std::wstring(winrt::to_hstring(output)));
                    continue;
                }
                if (isWake)
                {
                    setupDevice(device, stop);
                }
            }
        }
        fd_set readable;
        FD_ZERO(&readable);
        FD_SET(socket, &readable);
        const timeval timeout{ 0, 300 * 1000 };
        if (select(0, &readable, nullptr, nullptr, &timeout) != 0)
        {
            return true; // 受信できる。エラーの場合も、続く受信で分かる
        }
    }
    return false;
}

void AdbMonitor::run(std::stop_token stop)
{
    std::set<std::string> known;
    while (!stop.stop_requested())
    {
        std::string output;
        if (!runAdb(L"start-server", output))
        {
            report_(L"adbを開始できません: " + std::wstring(winrt::to_hstring(output)));
            waitFor(10000, stop);
            continue;
        }
        if (!track(known, stop))
        {
            known.clear(); // adbサーバーが終わると、中継の設定も消える
            removeMissing(known);
        }
        waitFor(2000, stop);
    }
}

bool AdbMonitor::track(std::set<std::string>& known, std::stop_token stop)
{
    SocketHandle socket{ ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP) };
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(ADB_PORT);
    if (socket.value == INVALID_SOCKET || connect(socket.value, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) == SOCKET_ERROR)
    {
        return false;
    }
    constexpr std::string_view REQUEST = "0012host:track-devices";
    char status[4];
    if (::send(socket.value, REQUEST.data(), static_cast<int>(REQUEST.size()), 0) != static_cast<int>(REQUEST.size())
        || !receiveExact(socket.value, status, sizeof(status), stop) || std::string_view(status, 4) != "OKAY")
    {
        return false;
    }
    // 接続状態が変わるたびに、16進4桁の長さと端末一覧が届く
    char header[4];
    while (waitForData(socket.value, stop) && receiveExact(socket.value, header, sizeof(header), stop))
    {
        size_t size = 0;
        if (std::from_chars(header, header + 4, size, 16).ptr != header + 4)
        {
            return false;
        }
        std::string body(size, '\0');
        if (!receiveExact(socket.value, body.data(), size, stop))
        {
            return false;
        }
        std::set<std::string> online;
        std::istringstream lines(body);
        std::string line;
        while (std::getline(lines, line))
        {
            const size_t tab = line.find('\t');
            if (tab == std::string::npos)
            {
                continue;
            }
            const std::string serial = line.substr(0, tab);
            const std::string state = line.substr(tab + 1);
            if (state == "device")
            {
                online.insert(serial);
            }
            else if (state == "unauthorized")
            {
                report_(L"タブレットでUSBデバッグを許可してください");
            }
        }
        std::erase_if(known, [&online](const std::string& serial) { return !online.contains(serial); });
        removeMissing(online);
        bool isFailed = false;
        for (const std::string& serial : online)
        {
            if (known.contains(serial))
            {
                continue;
            }
            if (setupDevice(std::wstring(winrt::to_hstring(serial)), stop))
            {
                known.insert(serial);
            }
            else
            {
                isFailed = true;
            }
        }
        if (isFailed)
        {
            return true;
        }
    }
    return false;
}

bool AdbMonitor::setupDevice(const std::wstring& serial, std::stop_token stop)
{
    const std::wstring device = L"-s \"" + serial + L"\" ";
    std::string output;
    // 起動直後の端末は応答しないことがあるため、少し待って繰り返す
    for (int attempt = 0; attempt < 5 && !stop.stop_requested(); ++attempt)
    {
        if (runAdb(device + L"shell pm list packages com.tabkeypad", output))
        {
            if (output.find("package:com.tabkeypad") == std::string::npos)
            {
                return true; // 開発用の別の端末には何もしない
            }
            const std::wstring port = std::to_wstring(port_);
            if (runAdb(device + L"reverse tcp:" + port + L" tcp:" + port, output)
                && runAdb(device + L"shell am start -n com.tabkeypad/.MainActivity --es token " + token_, output))
            {
                tablets_.insert(winrt::to_string(serial));
                isTabletFound_ = true;
                report_(L"タブレットを検出しました: " + serial);
                return true;
            }
        }
        std::string state;
        if (!runAdb(device + L"get-state", state))
        {
            return true; // USB切換器などで外れた。つながり直すと新しい通知が届く
        }
        waitFor(2000, stop);
    }
    report_(L"タブレットを準備できません: " + serial + L" " + std::wstring(winrt::to_hstring(output)));
    return false;
}

bool AdbMonitor::runAdb(const std::wstring& arguments, std::string& output) const
{
    output.clear();
    // 常駐するadbサーバーにハンドルが渡っても待ち続けないよう、出力は一時ファイルで受ける
    wchar_t folder[MAX_PATH + 1];
    wchar_t file[MAX_PATH + 1];
    if (GetTempPathW(MAX_PATH + 1, folder) == 0 || GetTempFileNameW(folder, L"tkp", 0, file) == 0)
    {
        output = "一時ファイルを作成できません";
        return false;
    }
    SECURITY_ATTRIBUTES inherit{ sizeof(inherit), nullptr, TRUE };
    winrt::file_handle handle{ CreateFileW(file, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        &inherit, CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr) };
    if (!handle)
    {
        output = "一時ファイルを開けません";
        DeleteFileW(file);
        return false;
    }
    // 常駐するadbサーバーが待ち受けポートまで引き継ぐと、次回の起動で使えなくなるため、出力先だけを渡す
    SIZE_T attributeSize = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attributeSize);
    std::vector<BYTE> attributeBuffer(attributeSize);
    const auto attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributeBuffer.data());
    if (!InitializeProcThreadAttributeList(attributes, 1, 0, &attributeSize))
    {
        output = "adb.exeの起動を準備できません";
        return false;
    }
    const std::unique_ptr<_PROC_THREAD_ATTRIBUTE_LIST, decltype(&DeleteProcThreadAttributeList)> attributeOwner(attributes, DeleteProcThreadAttributeList);
    HANDLE inherited = handle.get();
    if (!UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &inherited, sizeof(inherited), nullptr, nullptr))
    {
        output = "adb.exeの起動を準備できません";
        return false;
    }
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdOutput = handle.get();
    startup.StartupInfo.hStdError = handle.get();
    startup.lpAttributeList = attributes;
    PROCESS_INFORMATION process{};
    std::wstring command = L"\"" + adb_.wstring() + L"\" " + arguments;
    if (!CreateProcessW(adb_.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr, &startup.StartupInfo, &process))
    {
        output = "adb.exeを起動できません";
        return false;
    }
    const winrt::handle processHandle{ process.hProcess };
    CloseHandle(process.hThread);
    if (WaitForSingleObject(processHandle.get(), COMMAND_TIMEOUT) != WAIT_OBJECT_0)
    {
        TerminateProcess(processHandle.get(), 1);
        output = "adbが応答しません";
        return false;
    }
    DWORD exitCode = 1;
    GetExitCodeProcess(processHandle.get(), &exitCode);
    SetFilePointer(handle.get(), 0, nullptr, FILE_BEGIN);
    char buffer[2048];
    DWORD size = 0;
    while (ReadFile(handle.get(), buffer, sizeof(buffer), &size, nullptr) && size > 0)
    {
        output.append(buffer, size);
    }
    return exitCode == 0;
}
