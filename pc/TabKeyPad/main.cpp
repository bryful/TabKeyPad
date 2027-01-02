#include "Server.h" // winsock2.hをwindows.hより先に読み込む
#include "AdbMonitor.h"
#include "AppSwitcher.h"
#include "EditorWindow.h"
#include "ImageLoader.h"
#include "KeyEngine.h"
#include "ScriptRunner.h"
#include "resource.h"
#include <bcrypt.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <thread>

// 現在のWindowsの見た目の部品を使う
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

using winrt::Windows::Data::Json::JsonArray;
using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValue;

namespace
{
    constexpr uint16_t PORT = 49731;
    constexpr UINT WM_APP_SOCKET = WM_APP + 1;
    constexpr UINT WM_APP_REPORT = WM_APP + 2;
    constexpr UINT WM_APP_TRAY = WM_APP + 3;
    constexpr UINT WM_APP_CLICK = WM_APP + 4;
    constexpr UINT WM_APP_FOREGROUND = WM_APP + 5;
    constexpr UINT WM_APP_EDITOR_CLOSED = WM_APP + 6;
    constexpr UINT WM_APP_OPEN_EDITOR = WM_APP + 7;
    constexpr UINT_PTR TIMER_ENGINE = 1;
    constexpr UINT_PTR TIMER_IDLE = 2;
    constexpr uint64_t IDLE_LIMIT = 2000;
    constexpr UINT MENU_EXIT = 1;
    constexpr UINT MENU_FOLDER = 2;
    constexpr UINT MENU_EDITOR = 3;
    constexpr UINT MENU_AUTO_START = 4;
    constexpr UINT MENU_SCREEN_ON = 5;
    constexpr UINT MENU_SCREEN_OFF = 6;
    constexpr UINT MENU_SLEEP = 7;
    constexpr const wchar_t* APP_NAME = L"TabKeyPad";
    constexpr const wchar_t* RUN_KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

    HWND hookWindow = nullptr; // フック関数へ渡す手段がないため、ここだけ共有する

    std::string readFile(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file)
        {
            throw std::runtime_error("ファイルを開けません: " + winrt::to_string(path.wstring()));
        }
        std::string text{ std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
        if (text.starts_with("\xEF\xBB\xBF"))
        {
            text.erase(0, 3);
        }
        return text;
    }

    void writeFile(const std::filesystem::path& path, std::string_view text)
    {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        file.write(text.data(), static_cast<std::streamsize>(text.size()));
        file.close();
        if (!file)
        {
            throw std::runtime_error("ファイルに書き込めません: " + winrt::to_string(path.wstring()));
        }
    }

    std::filesystem::path dataFolder()
    {
        PWSTR value = nullptr;
        const HRESULT result = SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &value);
        const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> owner(value, CoTaskMemFree);
        winrt::check_hresult(result);
        const auto folder = std::filesystem::path(value) / APP_NAME;
        std::filesystem::create_directories(folder);
        return folder;
    }

    std::wstring startCommand()
    {
        wchar_t path[1024];
        const DWORD length = GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
        winrt::check_bool(length > 0 && length < ARRAYSIZE(path));
        return L"\"" + std::wstring(path) + L"\"";
    }

    // 別の場所のTabKeyPad.exeが登録されている場合はfalse
    bool isAutoStart()
    {
        wchar_t value[1100];
        DWORD size = sizeof(value);
        return RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, APP_NAME, RRF_RT_REG_SZ, nullptr, value, &size) == ERROR_SUCCESS
            && isSameName(value, startCommand());
    }

    void setAutoStart(bool isEnabled)
    {
        const std::wstring command = startCommand();
        const LSTATUS result = isEnabled
            ? RegSetKeyValueW(HKEY_CURRENT_USER, RUN_KEY, APP_NAME, REG_SZ, command.c_str(), static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)))
            : RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_KEY, APP_NAME);
        winrt::check_win32(result);
    }

    std::string_view defaultLayout()
    {
        const HRSRC resource = FindResourceW(nullptr, MAKEINTRESOURCEW(IDR_DEFAULT_LAYOUT), RT_RCDATA);
        const HGLOBAL data = resource != nullptr ? LoadResource(nullptr, resource) : nullptr;
        if (data == nullptr)
        {
            throw std::runtime_error("初期レイアウトを読み込めません");
        }
        return { static_cast<const char*>(LockResource(data)), SizeofResource(nullptr, resource) };
    }

    std::string loadToken(const std::filesystem::path& path)
    {
        const auto isValid = [](const std::string& text)
        {
            return text.size() == 32 && text.find_first_not_of("0123456789abcdef") == std::string::npos;
        };
        if (std::filesystem::exists(path))
        {
            const std::string token = readFile(path);
            if (isValid(token))
            {
                return token;
            }
        }
        unsigned char bytes[16];
        if (BCryptGenRandom(nullptr, bytes, sizeof(bytes), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
        {
            throw std::runtime_error("接続用のトークンを作成できません");
        }
        std::string token;
        for (const unsigned char byte : bytes)
        {
            token.push_back("0123456789abcdef"[byte >> 4]);
            token.push_back("0123456789abcdef"[byte & 15]);
        }
        writeFile(path, token);
        return token;
    }

    LRESULT CALLBACK mouseHook(int code, WPARAM wParam, LPARAM lParam)
    {
        if (code == HC_ACTION && (wParam == WM_LBUTTONDOWN || wParam == WM_LBUTTONUP || wParam == WM_RBUTTONDOWN || wParam == WM_RBUTTONUP))
        {
            PostMessageW(hookWindow, WM_APP_CLICK, wParam == WM_LBUTTONUP || wParam == WM_RBUTTONUP, 0);
        }
        return CallNextHookEx(nullptr, code, wParam, lParam);
    }

    void CALLBACK foregroundChanged(HWINEVENTHOOK, DWORD, HWND window, LONG, LONG, DWORD, DWORD)
    {
        PostMessageW(hookWindow, WM_APP_FOREGROUND, 0, reinterpret_cast<LPARAM>(window));
    }

    // isNoticeなら状態表示は変えず、画面の隅に通知を出す
    void postReport(HWND window, std::wstring text, bool isNotice = false)
    {
        auto message = std::make_unique<std::wstring>(std::move(text));
        if (PostMessageW(window, WM_APP_REPORT, isNotice, reinterpret_cast<LPARAM>(message.get())))
        {
            message.release();
        }
    }

    class App
    {
    public:
        App(HWND window, bool isDryRun)
            : window_(window), folder_(dataFolder()), isDryRun_(isDryRun),
              log_(folder_ / L"log.txt", std::ios::binary | std::ios::trunc),
              engine_([this](WORD vk, bool down) { sendKeyEvent(vk, down); })
        {
            const auto layoutPath = folder_ / L"layout.json";
            if (!std::filesystem::exists(layoutPath))
            {
                writeFile(layoutPath, defaultLayout());
            }
            try
            {
                layout_ = parseLayout(readFile(layoutPath), folder_ / L"images");
            }
            catch (const std::runtime_error& error)
            {
                throw std::runtime_error(winrt::to_string(layoutPath.wstring()) + "\n" + error.what());
            }
            engine_.setLatchEnabled(layout_.isLatchEnabled);
            loadImages();
            token_ = loadToken(folder_ / L"token.txt");

            server_.onHello = [this](std::string_view line) { return isValidHello(line); };
            server_.onConnected = [this] { handleConnected(); };
            server_.onLine = [this](std::string_view line) { handleLine(line); };
            server_.onDisconnected = [this] { handleDisconnected(); };
            if (const int error = server_.start(window_, WM_APP_SOCKET, PORT); error != 0)
            {
                throw std::runtime_error("ポート" + std::to_string(PORT) + "で待ち受けできません (エラー " + std::to_string(error) + ")");
            }

            tray_.cbSize = sizeof(tray_);
            tray_.hWnd = window_;
            tray_.uID = 1;
            tray_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
            tray_.uCallbackMessage = WM_APP_TRAY;
            // 画面の拡大率に合う大きさを選ぶ
            winrt::check_hresult(LoadIconMetric(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APP), LIM_SMALL, &tray_.hIcon));
            addTrayIcon();
            setStatus(L"タブレット未接続");
            SetTimer(window_, TIMER_IDLE, 500, nullptr);

            watchForeground();
            if (layout_.isAutoPage)
            {
                handleForeground(GetForegroundWindow());
            }
            const auto adb = findAdb();
            if (adb.empty())
            {
                setStatus(L"adb.exeが見つかりません");
                return;
            }
            adb_ = std::make_unique<AdbMonitor>(adb, PORT, std::wstring(winrt::to_hstring(token_)), [window](std::wstring text)
            {
                postReport(window, std::move(text));
            });
        }

        ~App()
        {
            engine_.releaseAll();
            setHook(false);
            if (foregroundHook_ != nullptr)
            {
                UnhookWinEvent(foregroundHook_);
            }
            Shell_NotifyIconW(NIM_DELETE, &tray_);
            DestroyIcon(tray_.hIcon);
        }

        App(const App&) = delete;
        App& operator=(const App&) = delete;

        void handleSocket(WPARAM wParam, LPARAM lParam)
        {
            server_.handleMessage(wParam, lParam);
        }

        void handleTimer(WPARAM id)
        {
            if (id == TIMER_IDLE)
            {
                server_.closeIdle(GetTickCount64(), IDLE_LIMIT);
                return;
            }
            engine_.tick(now());
            updateEngineState();
        }

        void handleReport(std::unique_ptr<std::wstring> text)
        {
            if (!server_.isConnected())
            {
                setStatus(*text);
            }
            else
            {
                writeLog(*text);
            }
        }

        void handleClick(bool isUp)
        {
            // 修飾キーを有効にした後に始まったクリックだけを1打と数える
            if (!isUp)
            {
                isClicking_ = true;
            }
            else if (isClicking_)
            {
                isClicking_ = false;
                engine_.pointerClicked();
                updateEngineState();
            }
        }

        void handleForeground(HWND window)
        {
            const std::wstring name = window != nullptr ? windowProcess(window).filename().wstring() : L"";
            if (name.empty())
            {
                return;
            }
            // 対応するページがないアプリでは、今のページを変えない
            const auto& apps = layout_.pageApps;
            const auto found = std::find_if(apps.begin(), apps.end(), [&name](const std::wstring& app) { return isListed(app, name); });
            const int index = static_cast<int>(found - apps.begin());
            if (found != apps.end() && index != page_)
            {
                selectPage(index);
                updateEngineState();
            }
        }

        void showMenu()
        {
            POINT point{};
            GetCursorPos(&point);
            const HMENU menu = CreatePopupMenu();
            AppendMenuW(menu, MF_STRING | MF_DISABLED, 0, status_.c_str());
            AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(menu, MF_STRING, MENU_EDITOR, L"編集画面を開く");
            SetMenuDefaultItem(menu, MENU_EDITOR, FALSE);
            const bool isFound = adb_ && adb_->isTabletFound();
            const bool canTurnOn = server_.isConnected() || isFound;
            AppendMenuW(menu, MF_STRING | (canTurnOn ? MF_ENABLED : MF_GRAYED), MENU_SCREEN_ON, L"タブレットの画面を点ける");
            AppendMenuW(menu, MF_STRING | (server_.isConnected() ? MF_ENABLED : MF_GRAYED), MENU_SCREEN_OFF, L"タブレットの画面を消す");
            AppendMenuW(menu, MF_STRING | (isFound ? MF_ENABLED : MF_GRAYED), MENU_SLEEP, L"タブレットをスリープさせる");
            AppendMenuW(menu, MF_STRING, MENU_FOLDER, L"設定フォルダーを開く");
            const bool isStarting = isAutoStart();
            AppendMenuW(menu, MF_STRING | (isStarting ? MF_CHECKED : MF_UNCHECKED), MENU_AUTO_START, L"PC起動時に自動で起動");
            AppendMenuW(menu, MF_STRING, MENU_EXIT, L"終了");
            SetForegroundWindow(window_);
            const UINT command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, 0, window_, nullptr);
            DestroyMenu(menu);
            if (command == MENU_FOLDER)
            {
                ShellExecuteW(nullptr, L"open", folder_.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            }
            else if (command == MENU_SCREEN_ON)
            {
                // 接続中なら端末は起きているので、アプリの消灯を戻すだけでよい
                if (server_.isConnected())
                {
                    server_.send(R"({"t":"screen","on":true})");
                }
                else if (adb_)
                {
                    adb_->wakeTablet();
                }
            }
            else if (command == MENU_SCREEN_OFF)
            {
                server_.send(R"({"t":"screen","on":false})");
            }
            else if (command == MENU_SLEEP && adb_)
            {
                adb_->sleepTablet();
            }
            else if (command == MENU_AUTO_START)
            {
                try
                {
                    setAutoStart(!isStarting);
                }
                catch (const winrt::hresult_error& error)
                {
                    MessageBoxW(nullptr, (L"自動起動を変更できません。\n" + std::wstring(error.message())).c_str(), APP_NAME, MB_ICONERROR);
                }
            }
            else if (command == MENU_EDITOR)
            {
                openEditor();
            }
            else if (command == MENU_EXIT && (!editor_ || editor_->confirmClose()))
            {
                DestroyWindow(window_);
            }
        }

        void openEditor()
        {
            if (!editor_)
            {
                try
                {
                    editor_ = std::make_unique<EditorWindow>(GetModuleHandleW(nullptr), folder_ / L"images", readFile(folder_ / L"layout.json"),
                        std::string(defaultLayout()), [this](const std::string& json) { saveLayout(json); },
                        [window = window_] { PostMessageW(window, WM_APP_EDITOR_CLOSED, 0, 0); });
                }
                catch (const std::exception& error)
                {
                    MessageBoxW(nullptr, winrt::to_hstring(error.what()).c_str(), APP_NAME, MB_ICONERROR);
                    return;
                }
                catch (const winrt::hresult_error& error)
                {
                    MessageBoxW(nullptr, error.message().c_str(), APP_NAME, MB_ICONERROR);
                    return;
                }
            }
            editor_->show();
        }

        void closeEditor()
        {
            editor_.reset();
        }

        bool translate(MSG& message)
        {
            return editor_ && editor_->translate(message);
        }

        void showNotice(const std::wstring& text)
        {
            NOTIFYICONDATAW notice = tray_;
            notice.uFlags = NIF_INFO;
            notice.dwInfoFlags = NIIF_WARNING;
            wcsncpy_s(notice.szInfoTitle, APP_NAME, _TRUNCATE);
            wcsncpy_s(notice.szInfo, text.c_str(), _TRUNCATE);
            Shell_NotifyIconW(NIM_MODIFY, &notice);
            writeLog(text);
        }

        void addTrayIcon()
        {
            Shell_NotifyIconW(NIM_ADD, &tray_);
        }

        void releaseKeys()
        {
            engine_.releaseAll();
            updateEngineState();
        }

    private:
        void saveLayout(const std::string& json)
        {
            Layout layout = parseLayout(json, folder_ / L"images"); // 誤りがあれば、何も変えずに例外で戻る
            const auto path = folder_ / L"layout.json";
            const auto temporary = folder_ / L"layout.json.tmp";
            writeFile(temporary, json);
            std::filesystem::copy_file(path, folder_ / L"layout.bak.json", std::filesystem::copy_options::overwrite_existing);
            std::filesystem::rename(temporary, path);

            // 押下中のキーは古いレイアウトを参照しているため、先に離す
            engine_.releaseAll();
            const std::wstring name = layout_.pageNames[page_];
            layout_ = std::move(layout);
            const auto& names = layout_.pageNames;
            const auto found = std::find(names.begin(), names.end(), name);
            page_ = found != names.end() ? static_cast<int>(found - names.begin()) : 0;
            engine_.setLatchEnabled(layout_.isLatchEnabled);
            loadImages();
            watchForeground();
            if (server_.isConnected())
            {
                sendLayout();
            }
            writeLog(L"レイアウトを保存しました");
        }

        void watchForeground()
        {
            if (layout_.isAutoPage && foregroundHook_ == nullptr)
            {
                foregroundHook_ = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, foregroundChanged, 0, 0, WINEVENT_OUTOFCONTEXT);
                if (foregroundHook_ == nullptr)
                {
                    writeLog(L"使用中のアプリを監視できません");
                }
            }
            else if (!layout_.isAutoPage && foregroundHook_ != nullptr)
            {
                UnhookWinEvent(foregroundHook_);
                foregroundHook_ = nullptr;
            }
        }

        static int64_t now()
        {
            return static_cast<int64_t>(GetTickCount64());
        }

        void writeLog(const std::wstring& text)
        {
            SYSTEMTIME time{};
            GetLocalTime(&time);
            wchar_t stamp[32];
            swprintf_s(stamp, L"%02u:%02u:%02u.%03u ", time.wHour, time.wMinute, time.wSecond, time.wMilliseconds);
            log_ << winrt::to_string(stamp + text) << "\r\n" << std::flush;
        }

        void setStatus(const std::wstring& text)
        {
            status_ = text;
            wcsncpy_s(tray_.szTip, (std::wstring(APP_NAME) + L" - " + text).c_str(), _TRUNCATE);
            Shell_NotifyIconW(NIM_MODIFY, &tray_);
            writeLog(text);
        }

        void loadImages()
        {
            images_.clear();
            for (const ImageRequest& image : layout_.images)
            {
                std::string data;
                try
                {
                    if (const std::string icon = image.isIcon ? loadBuiltInIcon(image.source) : ""; !icon.empty())
                    {
                        data = toBase64(icon);
                    }
                    else if (image.isIcon)
                    {
                        const auto path = resolveApp(image.source);
                        if (path.empty())
                        {
                            writeLog(L"アプリが見つかりません: " + image.source);
                        }
                        else
                        {
                            data = toBase64(loadIcon(path));
                        }
                    }
                    else
                    {
                        // 相対パスは設定フォルダーのimagesを基準にする
                        data = toBase64(loadImage(folder_ / L"images" / image.source));
                    }
                }
                catch (const winrt::hresult_error& error)
                {
                    writeLog(L"画像を読み込めません: " + image.source + L" " + std::wstring(error.message()));
                }
                images_.push_back(std::move(data));
            }
        }

        void switchApp(const Button& button)
        {
            // 押したままのキーを、切り替え先のアプリへ持ち越さない
            engine_.releaseAll();
            const AppTarget app{ button.target, button.process };
            if (activateApp(app))
            {
                return;
            }
            // 起動には時間がかかることがあるため、キー入力を止めないよう別スレッドで行う
            std::thread([app, window = window_]
            {
                winrt::init_apartment(winrt::apartment_type::single_threaded);
                if (std::wstring error = launchApp(app); !error.empty())
                {
                    postReport(window, std::move(error));
                }
                winrt::uninit_apartment();
            }).detach();
        }

        void startScript(const Button& button)
        {
            engine_.releaseAll();
            // 終わるまで待つことがあるため、キー入力を止めないよう別スレッドで行う
            std::thread([script = ScriptTarget{ button.target, button.arguments, button.scriptWindow }, window = window_]
            {
                if (std::wstring error = runScript(script); !error.empty())
                {
                    postReport(window, std::move(error), true);
                }
            }).detach();
        }

        void sendKeyEvent(WORD vk, bool down)
        {
            if (isDryRun_)
            {
                writeLog((down ? L"+" : L"-") + keyName(vk));
            }
            else if (!sendKey(vk, down))
            {
                writeLog(L"キーを送れません: " + keyName(vk));
            }
        }

        bool isValidHello(std::string_view line) const
        {
            JsonObject message;
            return JsonObject::TryParse(winrt::to_hstring(line), message)
                && message.GetNamedString(L"t", L"") == L"hello"
                && winrt::to_string(message.GetNamedString(L"token", L"")) == token_;
        }

        void handleConnected()
        {
            pageRequest_ = 0;
            sendLayout();
            setStatus(L"タブレット接続中");
        }

        void sendLayout()
        {
            ++pageVersion_;
            server_.send(layout_.viewMessage);
            for (size_t i = 0; i < images_.size(); ++i)
            {
                if (!images_[i].empty())
                {
                    server_.send(R"({"t":"image","i":)" + std::to_string(i) + R"(,"data":")" + images_[i] + R"("})");
                }
            }
            sendPage();
            modifierMessage_.clear();
            updateEngineState();
        }

        void handleDisconnected()
        {
            releaseKeys();
            setStatus(L"タブレット未接続");
        }

        void handleLine(std::string_view line)
        {
            try
            {
                const JsonObject message = JsonObject::Parse(winrt::to_hstring(line));
                const winrt::hstring type = message.GetNamedString(L"t");
                if (type == L"ping")
                {
                    server_.send(R"({"t":"pong"})");
                }
                else if (type == L"down")
                {
                    // 切り替え前のページで押されたキーは実行しない。番号を送らない旧版のタブレットでは確かめられない
                    if (static_cast<int>(message.GetNamedNumber(L"v", pageVersion_)) == pageVersion_)
                    {
                        press(static_cast<int>(message.GetNamedNumber(L"p")), winrt::to_string(message.GetNamedString(L"id")));
                    }
                }
                else if (type == L"up" || type == L"cancel")
                {
                    engine_.release(static_cast<int>(message.GetNamedNumber(L"p")), type == L"cancel", now());
                }
                else if (type == L"page")
                {
                    pageRequest_ = static_cast<int>(message.GetNamedNumber(L"n", 0));
                    selectPage(static_cast<int>(message.GetNamedNumber(L"i")));
                }
                else if (type == L"sleep" && adb_)
                {
                    adb_->sleepTablet();
                }
                updateEngineState();
            }
            catch (const winrt::hresult_error& error)
            {
                writeLog(L"不正な受信データ: " + std::wstring(error.message()));
            }
        }

        void press(int touchId, const std::string& id)
        {
            const auto found = layout_.buttons.find(id);
            if (found == layout_.buttons.end())
            {
                return;
            }
            const Button& button = found->second;
            if (button.kind == ButtonKind::Page)
            {
                const auto page = std::find(layout_.pageNames.begin(), layout_.pageNames.end(), button.target);
                selectPage(static_cast<int>(page - layout_.pageNames.begin()));
            }
            else if (button.kind == ButtonKind::Launch)
            {
                switchApp(button);
            }
            else if (button.kind == ButtonKind::Script)
            {
                startScript(button);
            }
            else
            {
                engine_.press(touchId, button, button.pairIndex >= 0 ? &layout_.pairClicks[button.pairIndex] : nullptr, now());
            }
        }

        void selectPage(int index)
        {
            if (index >= 0 && index < static_cast<int>(layout_.pageNames.size()))
            {
                engine_.releaseAll();
                page_ = index;
                ++pageVersion_;
            }
            // タブレットが応答を待ち続けないよう、範囲外の要求にも今のページを返す
            sendPage();
        }

        void sendPage()
        {
            server_.send(R"({"t":"page","i":)" + std::to_string(page_) + R"(,"n":)" + std::to_string(pageRequest_) + R"(,"v":)" + std::to_string(pageVersion_) + "}");
        }

        void updateEngineState()
        {
            if (engine_.isTimerNeeded() != isTimerRunning_)
            {
                isTimerRunning_ = !isTimerRunning_;
                isTimerRunning_ ? SetTimer(window_, TIMER_ENGINE, USER_TIMER_MINIMUM, nullptr) : KillTimer(window_, TIMER_ENGINE);
            }
            setHook(engine_.hasActiveModifier());

            const auto toArray = [](const std::vector<WORD>& keys)
            {
                JsonArray array;
                for (const WORD vk : keys)
                {
                    array.Append(JsonValue::CreateStringValue(keyName(vk)));
                }
                return array;
            };
            JsonObject message;
            message.SetNamedValue(L"t", JsonValue::CreateStringValue(L"mods"));
            message.SetNamedValue(L"once", toArray(engine_.latchedKeys()));
            message.SetNamedValue(L"locked", toArray(engine_.lockedKeys()));
            std::string text = winrt::to_string(message.Stringify());
            if (text != modifierMessage_)
            {
                modifierMessage_ = std::move(text);
                server_.send(modifierMessage_);
            }
        }

        void setHook(bool isNeeded)
        {
            // マウス操作への影響を避けるため、修飾キーが有効な間だけ監視する
            if (isNeeded && hook_ == nullptr)
            {
                isClicking_ = false;
                hook_ = SetWindowsHookExW(WH_MOUSE_LL, mouseHook, GetModuleHandleW(nullptr), 0);
                if (hook_ == nullptr)
                {
                    writeLog(L"クリックを監視できません");
                }
            }
            else if (!isNeeded && hook_ != nullptr)
            {
                UnhookWindowsHookEx(hook_);
                hook_ = nullptr;
            }
        }

        HWND window_;
        std::filesystem::path folder_;
        bool isDryRun_;
        std::ofstream log_;
        Layout layout_;
        std::vector<std::string> images_; // layout_.imagesと同じ並びのPNG(Base64)。読めなかったものは空
        std::string token_;
        KeyEngine engine_;
        Server server_;
        NOTIFYICONDATAW tray_{};
        std::wstring status_;
        std::string modifierMessage_;
        HHOOK hook_ = nullptr;
        HWINEVENTHOOK foregroundHook_ = nullptr;
        bool isClicking_ = false;
        bool isTimerRunning_ = false;
        int page_ = 0;
        int pageRequest_ = 0; // 最後に処理した、タブレットからのページ要求の番号
        int pageVersion_ = 0; // ページの切り替えとレイアウトの送信のたびに増やす
        std::unique_ptr<EditorWindow> editor_;
        std::unique_ptr<AdbMonitor> adb_;
    };

    LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
    {
        static const UINT taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
        App* const app = reinterpret_cast<App*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (message == WM_APP_REPORT)
        {
            std::unique_ptr<std::wstring> text(reinterpret_cast<std::wstring*>(lParam));
            if (app != nullptr)
            {
                wParam != 0 ? app->showNotice(*text) : app->handleReport(std::move(text));
            }
            return 0;
        }
        if (app != nullptr)
        {
            switch (message)
            {
            case WM_APP_SOCKET:
                app->handleSocket(wParam, lParam);
                return 0;
            case WM_TIMER:
                app->handleTimer(wParam);
                return 0;
            case WM_APP_CLICK:
                app->handleClick(wParam != 0);
                return 0;
            case WM_APP_FOREGROUND:
                app->handleForeground(reinterpret_cast<HWND>(lParam));
                return 0;
            case WM_APP_EDITOR_CLOSED:
                app->closeEditor();
                return 0;
            case WM_APP_OPEN_EDITOR:
                app->openEditor();
                return 0;
            case WM_APP_TRAY:
                if (LOWORD(lParam) == WM_RBUTTONUP || LOWORD(lParam) == WM_LBUTTONUP)
                {
                    app->showMenu();
                }
                return 0;
            case WM_ENDSESSION:
                if (wParam != 0)
                {
                    app->releaseKeys();
                }
                return 0;
            }
            if (message == taskbarCreated)
            {
                app->addTrayIcon();
                return 0;
            }
        }
        if (message == WM_DESTROY)
        {
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(window, message, wParam, lParam);
    }

    void run(HINSTANCE instance, bool isDryRun)
    {
        WSADATA data{};
        if (const int error = WSAStartup(MAKEWORD(2, 2), &data); error != 0)
        {
            throw std::runtime_error("通信機能を初期化できません (エラー " + std::to_string(error) + ")");
        }
        WNDCLASSW windowClass{};
        windowClass.lpfnWndProc = windowProc;
        windowClass.hInstance = instance;
        windowClass.lpszClassName = APP_NAME;
        RegisterClassW(&windowClass);
        const HWND window = CreateWindowExW(WS_EX_TOOLWINDOW, APP_NAME, APP_NAME, WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance, nullptr);
        winrt::check_bool(window != nullptr);
        hookWindow = window;
        {
            App app(window, isDryRun);
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&app));
            MSG message{};
            while (GetMessageW(&message, nullptr, 0, 0) > 0)
            {
                if (!app.translate(message))
                {
                    TranslateMessage(&message);
                    DispatchMessageW(&message);
                }
            }
            SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        }
        WSACleanup();
    }
}

int WINAPI wWinMain(_In_ HINSTANCE instance, _In_opt_ HINSTANCE, _In_ PWSTR commandLine, _In_ int)
{
    const winrt::handle mutex{ CreateMutexW(nullptr, FALSE, L"Local\\TabKeyPad.SingleInstance") };
    if (GetLastError() == ERROR_ALREADY_EXISTS)
    {
        // 起動済みなら、そちらの編集画面を開く
        if (const HWND window = FindWindowW(APP_NAME, APP_NAME))
        {
            DWORD processId = 0;
            GetWindowThreadProcessId(window, &processId);
            AllowSetForegroundWindow(processId);
            PostMessageW(window, WM_APP_OPEN_EDITOR, 0, 0);
        }
        return 0;
    }
    try
    {
        winrt::init_apartment(winrt::apartment_type::single_threaded);
        run(instance, std::wstring_view(commandLine) == L"--dry-run");
        return 0;
    }
    catch (const std::exception& error)
    {
        MessageBoxW(nullptr, winrt::to_hstring(error.what()).c_str(), APP_NAME, MB_ICONERROR);
    }
    catch (const winrt::hresult_error& error)
    {
        MessageBoxW(nullptr, error.message().c_str(), APP_NAME, MB_ICONERROR);
    }
    return 1;
}
