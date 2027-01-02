#include "../TabKeyPad/AppSwitcher.h"
#include "../TabKeyPad/ImageLibrary.h"
#include "../TabKeyPad/ImageLoader.h"
#include "../TabKeyPad/KeyEngine.h"
#include "../TabKeyPad/LayoutDocument.h"
#include "../TabKeyPad/ScriptRunner.h"
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <tuple>

namespace
{
    int failureCount = 0;
    std::wstring events;

    void check(const char* name, const std::wstring& actual, const std::wstring& expected)
    {
        const bool isOk = actual == expected;
        failureCount += isOk ? 0 : 1;
        std::cout << (isOk ? "OK   " : "FAIL ") << name << "\n";
        if (!isOk)
        {
            std::cout << "  expected: " << winrt::to_string(expected) << "\n  actual:   " << winrt::to_string(actual) << "\n";
        }
        events.clear();
    }

    Button makeKey(const wchar_t* keys, LongPress longPress = LongPress::None, const wchar_t* alternate = L"", int pair = -1)
    {
        Button button;
        parseKeys(keys, button.binding.keys);
        parseKeys(alternate, button.binding.alternate);
        button.binding.longPress = longPress;
        button.pairIndex = pair;
        return button;
    }

    Button makeModifier(const wchar_t* key)
    {
        Button button = makeKey(key);
        button.kind = ButtonKind::Modifier;
        return button;
    }

    void testEngine()
    {
        KeyEngine engine([](WORD vk, bool down) { events += (down ? L"+" : L"-") + keyName(vk) + L" "; });
        const Button shift = makeModifier(L"Shift");
        const Button ctrl = makeModifier(L"Ctrl");
        const Button a = makeKey(L"A");
        const Button undo = makeKey(L"Ctrl+Z", LongPress::Repeat);
        const Button save = makeKey(L"Ctrl+S", LongPress::Alternate, L"Ctrl+Shift+S");
        const Button up = makeKey(L"F1", LongPress::Repeat, L"", 0);
        const Button down = makeKey(L"F2", LongPress::Repeat, L"", 0);
        const Binding click = makeKey(L"F3").binding;
        const Binding noClick;
        const auto tap = [&engine](const Button& button, int64_t now)
        {
            engine.press(9, button, nullptr, now);
            engine.release(9, false, now + 50);
        };

        engine.press(1, shift, nullptr, 0);
        engine.press(2, a, nullptr, 10);
        engine.release(2, false, 20);
        engine.release(1, false, 30);
        check("同時押し", events, L"+Shift +A -A -Shift ");

        tap(shift, 100);
        tap(a, 200);
        tap(a, 300);
        check("修飾キーを次の1打だけ", events, L"+Shift +A -A -Shift +A -A ");

        tap(shift, 100);
        tap(shift, 200);
        tap(a, 300);
        tap(a, 400);
        check("修飾キーのロック", events, L"+Shift +A -A +A -A ");
        tap(shift, 500);
        check("ロックの解除", events, L"-Shift ");

        engine.press(1, shift, nullptr, 0);
        engine.release(1, false, 1000);
        check("修飾キーの長押し", events, L"+Shift -Shift ");

        tap(ctrl, 0);
        tap(undo, 100);
        check("同じ修飾キーの重なり", events, L"+Ctrl +Z -Z -Ctrl ");

        tap(shift, 0);
        engine.pointerClicked();
        check("ペンのクリックで1打", events, L"+Shift -Shift ");
        engine.press(1, shift, nullptr, 0);
        engine.pointerClicked();
        engine.release(1, false, 100);
        check("押しながらペンで描く", events, L"+Shift -Shift ");
        tap(shift, 0);
        tap(shift, 100);
        engine.pointerClicked();
        check("ロック中はペンで解除しない", events, L"+Shift ");
        engine.releaseAll();
        check("ロック中の全解放", events, L"-Shift ");

        const Button plain = makeKey(L"B");
        engine.setLatchEnabled(false);
        tap(shift, 0);
        check("固定オフのタップ", events, L"+Shift -Shift ");
        tap(shift, 0);
        tap(shift, 100);
        check("固定オフの2回タップ", events, L"+Shift -Shift +Shift -Shift ");
        engine.press(1, shift, nullptr, 0);
        engine.press(2, plain, nullptr, 50);
        engine.release(2, false, 100);
        engine.release(1, false, 150);
        check("固定オフでも押している間は効く", events, L"+Shift +B -B -Shift ");
        engine.setLatchEnabled(true);

        engine.press(1, undo, nullptr, 0);
        engine.tick(399);
        engine.tick(400);
        engine.tick(420);
        engine.tick(433);
        engine.release(1, false, 440);
        engine.tick(900);
        check("リピート", events, L"+Ctrl +Z +Z +Z -Z -Ctrl ");

        tap(save, 0);
        check("短押し", events, L"+Ctrl +S -S -Ctrl ");
        engine.press(1, save, nullptr, 0);
        engine.tick(500);
        engine.release(1, false, 600);
        check("長押しの別機能", events, L"+Ctrl +Shift +S -S -Shift -Ctrl ");
        engine.press(1, save, nullptr, 0);
        engine.release(1, true, 100);
        check("取り消し", events, L"");

        engine.press(1, up, &click, 0);
        engine.release(1, false, 30);
        check("UPを短くタップ", events, L"+F1 -F1 ");
        engine.press(1, up, &click, 0);
        engine.tick(79);
        check("待ち時間中は送らない", events, L"");
        engine.press(2, down, &click, 79);
        engine.release(1, false, 100);
        engine.release(2, false, 120);
        check("同時押しでクリック", events, L"+F3 -F3 ");
        engine.press(1, up, &click, 0);
        engine.tick(80);
        engine.press(2, down, &click, 200);
        engine.tick(280);
        engine.release(1, false, 300);
        engine.release(2, false, 300);
        check("時間差があれば別々", events, L"+F1 +F2 -F1 -F2 ");
        engine.press(1, up, &noClick, 0);
        check("クリック未設定なら待たない", events, L"+F1 ");
        engine.release(1, false, 10);
        events.clear();
        engine.press(1, shift, nullptr, 0);
        engine.press(2, up, &click, 10);
        engine.release(1, false, 20);
        engine.release(2, false, 30);
        check("待ち時間中に修飾キーを離す", events, L"+Shift +F1 -Shift -F1 ");

        Button leftClick;
        leftClick.binding.keys.push_back({ VK_LBUTTON });
        tap(shift, 0);
        engine.press(1, leftClick, nullptr, 100);
        engine.tick(2000);
        check("クリックは離すまで押し続ける", events, L"+Shift +LeftClick ");
        engine.release(1, false, 2100);
        check("クリックでも修飾キーは次の1打だけ", events, L"-LeftClick -Shift ");
        engine.press(1, leftClick, nullptr, 0);
        engine.releaseAll();
        check("切断時にマウスのボタンも離す", events, L"+LeftClick -LeftClick ");

        engine.press(1, ctrl, nullptr, 0);
        engine.press(2, a, nullptr, 10);
        engine.press(3, up, &click, 20);
        engine.releaseAll();
        engine.release(2, false, 30);
        engine.tick(2000);
        check("切断時の全解放", events, L"+Ctrl +A -A -Ctrl ");
    }

    void testKeys()
    {
        std::vector<KeyStroke> keys;
        check("Ctrl++の解析", parseKeys(L"Ctrl++", keys) && keys.size() == 2 && keys[1].ch == L'+' ? L"ok" : L"ng", L"ok");
        check("Ctrl+-の解析", parseKeys(L"Ctrl+-", keys) && keys.size() == 2 && keys[1].ch == L'-' ? L"ok" : L"ng", L"ok");
        check("不正なキー", parseKeys(L"Ctrl+", keys) || parseKeys(L"Hoge", keys) || parseKeys(L"F25", keys) ? L"ng" : L"ok", L"ok");
        // どのアプリも通常使わないF24で、実際にWindowsへ届くことを確かめる
        const bool isDownSent = sendKey(VK_F24, true);
        Sleep(30);
        const bool isDown = (GetAsyncKeyState(VK_F24) & 0x8000) != 0;
        const bool isUpSent = sendKey(VK_F24, false);
        Sleep(30);
        const bool isUp = (GetAsyncKeyState(VK_F24) & 0x8000) == 0;
        check("SendInput(F24)", isDownSent && isDown && isUpSent && isUp ? L"ok" : L"ng", L"ok");
    }

    void testDocument(const std::string& json)
    {
        const auto verify = [](const char* name, bool isOk) { check(name, isOk ? L"ok" : L"ng", L"ok"); };
        LayoutDocument document = LayoutDocument::load(json);
        const std::string saved = document.toJson();
        verify("編集データの往復", parseLayout(saved).viewMessage == parseLayout(json).viewMessage && LayoutDocument::load(saved).toJson() == saved);

        document.dimMinutes = 30;
        verify("暗くするまでの時間", LayoutDocument::load(document.toJson()).dimMinutes == 30 && parseLayout(document.toJson()).viewMessage.find("\"dimMinutes\":30") != std::string::npos
            && parseLayout(json).viewMessage.find("\"dimMinutes\":5") != std::string::npos);

        LayoutDocument screen = LayoutDocument::load(json);
        screen.offMinutes = 3;
        screen.vibration = 0;
        verify("振動", LayoutDocument::load(screen.toJson()).vibration == 0 && parseLayout(screen.toJson()).viewMessage.find("\"vibration\":0") != std::string::npos
            && parseLayout(json).viewMessage.find("\"vibration\":2") != std::string::npos);
        verify("修飾キーの固定の初期値", parseLayout(json).isLatchEnabled && screen.isLatchEnabled);
        screen.isLatchEnabled = false;
        verify("修飾キーの固定オフ", !LayoutDocument::load(screen.toJson()).isLatchEnabled && !parseLayout(screen.toJson()).isLatchEnabled);
        screen.sound = 3;
        verify("クリック音", LayoutDocument::load(screen.toJson()).sound == 3 && parseLayout(screen.toJson()).viewMessage.find("\"sound\":3") != std::string::npos
            && parseLayout(json).viewMessage.find("\"sound\":2") != std::string::npos);
        const int off = screen.add(0, 0, 1);
        verify("画面を消すボタン", screen.setKind(0, off, ItemKind::ScreenOff) && screen.find(0, off)->main.label == L"画面を 消す"
            && LayoutDocument::load(screen.toJson()).toJson() == screen.toJson() && LayoutDocument::load(screen.toJson()).offMinutes == 3
            && parseLayout(screen.toJson()).viewMessage.find("\"off\":true") != std::string::npos
            && parseLayout(json).viewMessage.find("\"offMinutes\":10") != std::string::npos);

        check("URLの補完", normalizeUrl(L"  example.com/a ") + L"|" + normalizeUrl(L"HTTP://localhost:80") + L"|" + normalizeUrl(L" ") + L"|" + normalizeUrl(L"https://a.jp/?u=http://b"),
            L"https://example.com/a|http://localhost:80||https://a.jp/?u=http://b");
        const int url = screen.add(0, 1, 1);
        verify("URLボタン", screen.setKind(0, url, ItemKind::Url) && screen.find(0, url)->target.empty() && screen.find(0, url)->main.isLabelShown);
        screen.find(0, url)->target = L"example.com";
        const Layout opened = parseLayout(screen.toJson());
        verify("URLボタンの読み込み", LayoutDocument::load(screen.toJson()).toJson() == screen.toJson()
            && std::any_of(opened.buttons.begin(), opened.buttons.end(), [](const auto& item) { return item.second.kind == ButtonKind::Launch && item.second.target == L"https://example.com"; })
            && std::any_of(opened.images.begin(), opened.images.end(), [](const ImageRequest& item) { return item.isIcon && item.source == L"https://"; }));
        screen.setKind(0, url, ItemKind::Launch);
        screen.find(0, url)->target = L"https://example.com/";
        verify("アプリからURLへ", screen.setKind(0, url, ItemKind::Url) && screen.find(0, url)->target == L"https://example.com/");

        const int script = screen.add(0, 2, 1);
        verify("スクリプトボタン", screen.setKind(0, script, ItemKind::Script) && screen.find(0, script)->target.empty());
        screen.find(0, script)->target = L"C:\\a b\\x.ps1";
        screen.find(0, script)->arguments = L"-Name \"あ\"";
        screen.find(0, script)->scriptWindow = ScriptWindow::Keep;
        const Layout runnable = parseLayout(screen.toJson());
        verify("スクリプトボタンの読み込み", LayoutDocument::load(screen.toJson()).toJson() == screen.toJson()
            && std::any_of(runnable.buttons.begin(), runnable.buttons.end(), [](const auto& item)
            {
                const Button& button = item.second;
                return button.kind == ButtonKind::Script && button.target == L"C:\\a b\\x.ps1" && button.arguments == L"-Name \"あ\"" && button.scriptWindow == ScriptWindow::Keep;
            }));

        const int keyboard = screen.add(0, 3, 1);
        verify("フルキーボードを開くボタン", screen.setKind(0, keyboard, ItemKind::Keyboard) && screen.find(0, keyboard)->main.label == L"キーボード"
            && LayoutDocument::load(screen.toJson()).toJson() == screen.toJson()
            && parseLayout(screen.toJson()).viewMessage.find("\"openKeyboard\":true") != std::string::npos);

        const int sleep = screen.add(0, 4, 1);
        verify("スリープの初期値", screen.sleepMinutes == 180 && parseLayout(json).viewMessage.find("\"sleepMinutes\":180") != std::string::npos);
        screen.sleepMinutes = 60;
        verify("スリープさせるボタン", screen.setKind(0, sleep, ItemKind::Sleep) && screen.find(0, sleep)->main.label == L"スリープ"
            && LayoutDocument::load(screen.toJson()).toJson() == screen.toJson() && LayoutDocument::load(screen.toJson()).sleepMinutes == 60
            && parseLayout(screen.toJson()).viewMessage.find("\"sleep\":true") != std::string::npos
            && parseLayout(screen.toJson()).viewMessage.find("\"sleepMinutes\":60") != std::string::npos);

        const int click = screen.add(0, 5, 1);
        for (const auto& [kind, label, vk] : { std::tuple{ ItemKind::LeftClick, L"左 クリック", VK_LBUTTON }, { ItemKind::RightClick, L"右 クリック", VK_RBUTTON }, { ItemKind::MiddleClick, L"中 クリック", VK_MBUTTON } })
        {
            const bool isSet = screen.setKind(0, click, kind) && screen.find(0, click)->main.label == label;
            const Layout clickable = parseLayout(screen.toJson());
            verify("マウスクリックのボタン", isSet && LayoutDocument::load(screen.toJson()).toJson() == screen.toJson()
                && std::any_of(clickable.buttons.begin(), clickable.buttons.end(), [vk](const auto& item)
                {
                    const Button& button = item.second;
                    return button.kind == ButtonKind::Key && button.binding.longPress == LongPress::None && button.binding.keys.size() == 1 && button.binding.keys[0].vk == vk;
                }));
        }
        screen.find(0, click)->main.label = L"決定";
        verify("付けた名前は変えない", screen.setKind(0, click, ItemKind::LeftClick) && screen.find(0, click)->main.label == L"決定");

        LayoutDocument pictures = LayoutDocument::load(json);
        const size_t initialCount = pictures.usedImages().size();
        pictures.find(0, pictures.add(0, 0, 1))->main.image = L"a.png";
        const int pictured = pictures.add(0, 2, 1);
        pictures.setKind(0, pictured, ItemKind::Pair);
        pictures.find(0, pictured)->up.image = L"b.png";
        pictures.find(0, pictured)->down.image = L"c.png";
        const std::vector<std::wstring> used = LayoutDocument::load(pictures.toJson()).usedImages();
        const auto isUsed = [&used](const wchar_t* name) { return std::find(used.begin(), used.end(), name) != used.end(); };
        verify("使っている画像", used.size() >= initialCount + 3 && isUsed(L"a.png") && isUsed(L"b.png") && isUsed(L"c.png"));

        LayoutDocument icons = LayoutDocument::load(json);
        int column = 0;
        for (const ItemKind kind : { ItemKind::ScreenOff, ItemKind::Page, ItemKind::Keyboard, ItemKind::Script, ItemKind::Sleep, ItemKind::Modifier, ItemKind::LeftClick, ItemKind::RightClick, ItemKind::MiddleClick })
        {
            icons.setKind(0, icons.add(0, column++, 1), kind);
        }
        std::wstring sources;
        for (const ImageRequest& image : parseLayout(icons.toJson()).images)
        {
            sources += image.isIcon && image.source.starts_with(BUILT_IN_ICON) ? image.source.substr(std::size(BUILT_IN_ICON) - 1) + L" " : L"";
        }
        verify("内蔵アイコン", sources == L"screenOff page keyboard script sleep leftClick rightClick middleClick " && LayoutDocument::load(icons.toJson()).toJson() == icons.toJson());

        const int free = document.add(0, 0, 1);
        verify("追加", free != 0 && document.add(0, 0, 1) == 0 && document.add(0, 12, 1) == 0);
        const int tool = document.itemAt(0, 0, 3)->id;
        verify("移動", document.move(0, tool, 5, 1) && document.itemAt(0, 5, 1)->id == tool && document.itemAt(0, 0, 3) == nullptr);
        const int other = document.itemAt(0, 1, 3)->id;
        verify("入れ替え", document.move(0, tool, 1, 3) && document.itemAt(0, 5, 1)->id == other);
        const int pair = document.itemAt(0, 3, 4)->id;
        verify("重なる移動は拒否", !document.move(0, pair, 0, 3) && document.itemAt(0, 3, 4)->id == pair);
        verify("固定列へ移すと全ページ共通", document.move(0, tool, 11, 0) && document.itemAt(2, 11, 0) != nullptr && document.fixed.size() == 9);
        verify("固定列には縦長を置けない", !document.resize(0, tool, 1, 2));
        verify("固定列から戻す", document.move(2, tool, 6, 1) && document.itemAt(0, 11, 0) == nullptr && document.itemAt(2, 6, 1)->id == tool);
        verify("端では内側へ寄せる", document.move(2, tool, 11, 1) && document.resize(2, tool, 2, 1) && document.itemAt(2, 10, 1)->id == tool);
        verify("UP/DOWN組へ変更", document.setKind(0, free, ItemKind::Pair) && document.find(0, free)->isVertical && document.find(0, free)->h == 2);
        verify("キーへ戻す", document.setKind(0, free, ItemKind::Key) && document.find(0, free)->h == 1);
        const EditItem copied = *document.find(0, pair);
        const int pasted = document.paste(1, copied);
        verify("別ページへ貼り付け", pasted != 0 && pasted != pair && document.find(1, pasted)->w == 2);
        document.setKind(0, free, ItemKind::Page);
        document.renamePage(0, L"絵 \"A\"");
        verify("ページ名の変更", document.find(0, free)->target == L"絵 \"A\"" && LayoutDocument::load(document.toJson()).pages[0].name == L"絵 \"A\"");
        document.hasFixedRow = false;
        verify("固定列なし", document.itemAt(0, 0, 0) == nullptr && document.add(0, 0, 0) != 0);
        document.hasFixedRow = true;
        verify("隠れた数", document.hiddenCount(0) == 1);
        document.remove(0, free);
        verify("削除", document.find(0, free) == nullptr);
    }

    // 全キーが画面内で重ならず、正しいキーに結び付いているか確かめる
    void testKeyboard(const Layout& layout)
    {
        using winrt::Windows::Data::Json::JsonObject;
        const JsonObject keyboard = JsonObject::Parse(winrt::to_hstring(layout.viewMessage)).GetNamedObject(L"keyboard");
        double area = 0;
        bool isValid = true;
        std::wstring keys;
        for (const auto& value : keyboard.GetNamedArray(L"keys"))
        {
            const JsonObject key = value.GetObject();
            const double w = key.GetNamedNumber(L"w");
            const double h = key.GetNamedNumber(L"h");
            area += w * h - key.GetNamedNumber(L"notch", 0) * h / 2;
            isValid = isValid && key.GetNamedNumber(L"x") + w <= keyboard.GetNamedNumber(L"w") && key.GetNamedNumber(L"y") + h <= keyboard.GetNamedNumber(L"h");
            const auto found = layout.buttons.find(winrt::to_string(key.GetNamedString(L"id")));
            isValid = isValid && (found != layout.buttons.end()) != key.GetNamedBoolean(L"back", false);
            if (found == layout.buttons.end())
            {
                continue;
            }
            const WORD vk = found->second.binding.keys[0].vk;
            const std::wstring label(key.GetNamedString(L"label"));
            if (label.size() == 1 && label[0] > L' ' && label[0] < 0x7f)
            {
                // 刻印の文字と、日本語配列でそのキーが出す文字を比べる
                static const HKL japanese = LoadKeyboardLayoutW(L"00000411", KLF_NOTELLSHELL);
                const std::wstring shifted(key.GetNamedString(L"shift", L""));
                const bool isMatched = VkKeyScanExW(label[0], japanese) == vk && (shifted.empty() || VkKeyScanExW(shifted[0], japanese) == (vk | 0x100));
                keys += isMatched ? L"" : label;
            }
        }
        check("フルキーボードの配置", isValid && area == 1500 * 96 + 1500 * 138 * 5 ? L"ok" : L"ng", L"ok");
        check("フルキーボードの刻印とキー", keys, L"");
    }

    // 空白・記号・日本語を含む場所で実行し、引数、作業フォルダー、終了コードを確かめる
    void testScripts()
    {
        const auto folder = std::filesystem::temp_directory_path() / (L"TabKeyPad テスト & (" + std::to_wstring(GetCurrentProcessId()) + L")");
        std::filesystem::create_directories(folder);
        const auto write = [&folder](const wchar_t* name, const std::string& text)
        {
            std::ofstream(folder / name, std::ios::binary) << text;
            return (folder / name).wstring();
        };
        const auto firstLine = [&folder](const wchar_t* name)
        {
            std::ifstream file(folder / name);
            std::string text;
            std::getline(file, text);
            return std::wstring(winrt::to_hstring(text));
        };
        const std::wstring ps1 = write(L"実行 1.ps1", "param($Name, [int]$Code)\r\nSet-Content -Path out.txt -Value $Name -Encoding ascii\r\nexit $Code\r\n");
        std::wstring result = runScript({ ps1, L"-Name \"a b\"" });
        check("PowerShellの実行", result + L"|" + firstLine(L"out.txt"), L"|a b");
        check("PowerShellの失敗", runScript({ ps1, L"-Name a -Code 3" }), L"実行 1.ps1 が失敗しました（終了コード 3）");
        check("入力待ちで止まらない", runScript({ write(L"ask.ps1", "$ErrorActionPreference='Stop'\r\nRead-Host 'x'\r\n"), L"" }), L"ask.ps1 が失敗しました（終了コード 1）");
        const std::wstring bat = write(L"実行 2.bat", "@echo off\r\n>bat.txt echo %1\r\npause\r\nexit /b %2\r\n");
        result = runScript({ bat, L"\"c & d\" 0" });
        check("バッチの実行", result + L"|" + firstLine(L"bat.txt"), L"|\"c & d\"");
        check("バッチの失敗", runScript({ bat, L"x 5" }), L"実行 2.bat が失敗しました（終了コード 5）");
        check("ないスクリプト", runScript({ (folder / L"no.ps1").wstring(), L"" }), (folder / L"no.ps1").wstring() + L" が見つかりません");
        check("種類の違うファイル", runScript({ write(L"a.txt", "x"), L"" }).empty() || runScript({}).empty() ? L"ng" : L"ok", L"ok");
        std::error_code error;
        std::filesystem::remove_all(folder, error);
    }

    // このPCのアプリを調べ、小さなアプリで起動と切り替えを確かめる
    void testApps(const Layout& layout)
    {
        for (const ImageRequest& image : layout.images)
        {
            const auto path = resolveApp(image.source);
            std::cout << "     " << winrt::to_string(image.source) << " -> " << winrt::to_string(path.wstring())
                << " icon " << (path.empty() ? 0 : loadIcon(path).size()) << "\n";
        }
        check("アプリ名の一覧", isListed(L"a.exe;B.exe", L"b.EXE") && isListed(L"a.exe;b.exe", L"a.exe") && !isListed(L"ab.exe", L"b.exe") && !isListed(L"", L"a.exe") ? L"ok" : L"ng", L"ok");
        check("ないアプリ", resolveApp(L"no-such-app.exe").empty() && !launchApp({ L"no-such-app.exe", L"" }).empty() ? L"ok" : L"ng", L"ok");
        const AppTarget app{ L"charmap.exe", L"" };
        if (activateApp(app))
        {
            std::cout << "     文字コード表が使用中のため、起動の確認を省略\n";
            return;
        }
        const HWND before = GetForegroundWindow();
        const auto waitForeground = [](bool isExpected)
        {
            bool isFront = false;
            for (int i = 0; i < 50 && isFront != isExpected; ++i)
            {
                Sleep(100);
                isFront = isSameName(windowProcess(GetForegroundWindow()).filename(), L"charmap.exe");
            }
            return isFront;
        };
        check("起動", launchApp(app), L"");
        bool isFront = waitForeground(true);
        const HWND window = FindWindowW(nullptr, L"文字コード表");
        ShowWindow(window, SW_MINIMIZE);
        Sleep(500);
        const bool isActivated = activateApp(app);
        isFront = isFront && waitForeground(true) && !IsIconic(window);
        check("最小化から前面へ", isActivated && isFront ? L"ok" : L"ng", L"ok");
        PostMessageW(window, WM_CLOSE, 0, 0);
        SetForegroundWindow(before);
    }

    void testImages(const std::filesystem::path& folder)
    {
        const auto viewOf = [&folder](const char* name)
        {
            return parseLayout(R"({"cell":96,"columns":12,"rows":7,"fixed":[],"pages":[{"name":"a","buttons":[{"x":0,"y":1,"w":1,"h":1,"kind":"key","keys":"A","label":"a","image":")"
                + std::string(name) + "\"}]}]}", folder).viewMessage;
        };
        check("背景が透明な画像はアイコンとして描く", isCutoutImage(folder / L"Copy.png") && viewOf("Copy.png").find("\"icon\":true") != std::string::npos ? L"ok" : L"ng", L"ok");

        // 背景が不透明な横長の画像と、透明な横長の画像
        const auto write = [](const std::filesystem::path& path, char alpha)
        {
            std::string data("BM\0\0\0\0\0\0\0\0\x7a\0\0\0\x6c\0\0\0\x04\0\0\0\x02\0\0\0\x01\0\x20\0\x03\0\0\0", 34);
            data.resize(54);
            data += std::string("\0\0\xff\0\0\xff\0\0\xff\0\0\0\0\0\0\xff", 16);
            data.resize(122);
            for (int i = 0; i < 8; ++i)
            {
                data += { 1, 2, 3, i == 0 ? '\xff' : alpha };
            }
            std::ofstream(path, std::ios::binary).write(data.data(), static_cast<std::streamsize>(data.size()));
        };
        const auto widthAndHeight = [](const std::string& png) { return png.substr(16, 8); };
        const auto temporary = std::filesystem::temp_directory_path() / L"TabKeyPadTests.bmp";
        write(temporary, '\xff');
        check("写真はボタンいっぱいに描く", !isCutoutImage(temporary) && widthAndHeight(loadImage(temporary)) == std::string("\0\0\0\x04\0\0\0\x02", 8) ? L"ok" : L"ng", L"ok");
        write(temporary, '\0');
        check("透明な画像は正方形にそろえる", isCutoutImage(temporary) && widthAndHeight(loadImage(temporary)) == std::string("\0\0\0\x04\0\0\0\x04", 8) ? L"ok" : L"ng", L"ok");
        std::filesystem::remove(temporary);
        check("読めない画像", isCutoutImage(temporary) ? L"ng" : L"ok", L"ok");
    }

    void testLibrary(const std::filesystem::path& samples)
    {
        const auto root = std::filesystem::temp_directory_path() / L"TabKeyPadTests.library";
        const auto folder = root / L"images";
        const auto other = root / L"other";
        std::filesystem::remove_all(root);
        check("ライブラリがまだない", listImages(folder).empty() ? L"ok" : L"ng", L"ok");
        std::filesystem::create_directories(other);
        const std::wstring first = addToLibrary(folder, samples / L"Copy.png");
        check("同じ画像は複製しない", first + L" " + addToLibrary(folder, samples / L"Copy.png") + L" " + addToLibrary(folder, folder / L"Copy.png"), L"Copy.png Copy.png Copy.png");
        std::filesystem::copy_file(samples / L"Copy.png", other / L"別名.png");
        check("名前が違っても内容が同じなら複製しない", addToLibrary(folder, other / L"別名.png"), L"Copy.png");
        std::filesystem::copy_file(samples / L"Cut.png", other / L"Copy.png");
        check("同じ名前で内容が違う画像", addToLibrary(folder, other / L"Copy.png"), L"Copy-2.png");
        std::filesystem::copy_file(folder / L"Copy.png", folder / L"Copy-3.png");
        std::ofstream(folder / L"memo.txt") << "a";
        std::wstring names;
        for (const std::wstring& name : listImages(folder))
        {
            names += name + L" ";
        }
        check("重複は一覧で1つにまとめる", names, L"Copy.png Copy-2.png ");
        std::vector<std::wstring> same = findSameImages(folder, L"Copy.png");
        std::sort(same.begin(), same.end());
        check("削除するときは重複もまとめる", same.size() == 2 && same[0] == L"Copy-3.png" && same[1] == L"Copy.png" && findSameImages(folder, L"なし.png").empty() ? L"ok" : L"ng", L"ok");
        std::ofstream(other / L"broken.png") << "a";
        bool isRejected = false;
        try
        {
            addToLibrary(folder, other / L"broken.png");
        }
        catch (const winrt::hresult_error&)
        {
            isRejected = !std::filesystem::exists(folder / L"broken.png");
        }
        check("読めない画像は登録しない", isRejected ? L"ok" : L"ng", L"ok");
        std::filesystem::remove_all(root);
    }

    void testLayout(const wchar_t* path)
    {
        std::ifstream file(path, std::ios::binary);
        const std::string json{ std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
        const Layout layout = parseLayout(json);
        check("初期レイアウト", layout.pageNames.size() == 5 && layout.buttons.contains("p0b4u") && layout.viewMessage.find('\n') == std::string::npos ? L"ok" : L"ng", L"ok");
        check("画像とページの設定", layout.images.size() == 10 && layout.isAutoPage && layout.pageApps[1] == L"afterfx.exe" ? L"ok" : L"ng", L"ok");
        testDocument(json);
        const auto samples = std::filesystem::absolute(path).parent_path() / L"..\\..\\SampleIcons";
        testImages(samples);
        testLibrary(samples);
        testKeyboard(layout);
        testScripts();
        testApps(layout);
        const char* const broken[] = { "", "{}", R"({"cell":128,"columns":9,"rows":5,"fixed":[],"pages":[]})",
            R"({"cell":96,"columns":12,"rows":7,"dimMinutes":-1,"fixed":[],"pages":[{"name":"a","buttons":[]}]})",
            R"({"cell":128,"columns":9,"rows":5,"fixed":[{"x":0,"y":0,"w":1,"h":1,"kind":"key","keys":"Foo"}],"pages":[{"name":"a","buttons":[]}]})" };
        for (const char* text : broken)
        {
            std::wstring result = L"例外なし";
            try
            {
                parseLayout(text);
            }
            catch (const std::runtime_error&)
            {
                result = L"例外";
            }
            check("不正なレイアウト", result, L"例外");
        }
    }
}

int wmain(int argc, wchar_t** argv)
{
    SetConsoleOutputCP(CP_UTF8);
    if (argc != 2)
    {
        std::cerr << "使い方: Tests.exe <default_layout.json>\n";
        return 2;
    }
    try
    {
        winrt::init_apartment();
        testEngine();
        testKeys();
        testLayout(argv[1]);
    }
    catch (const std::exception& error)
    {
        std::cerr << "例外: " << error.what() << "\n";
        return 1;
    }
    std::cout << (failureCount == 0 ? "すべて成功\n" : "失敗あり\n");
    return failureCount == 0 ? 0 : 1;
}
