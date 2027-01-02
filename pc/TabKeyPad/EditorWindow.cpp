#include "EditorWindow.h"
#include "AppSwitcher.h"
#include "ScriptRunner.h"
#include "ImageLoader.h"
#include "KeyNames.h"
#include "resource.h"
#include <commctrl.h>
#include <commdlg.h>
#include <objidl.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <windowsx.h>
#include <winrt/base.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace Gdiplus
{
    // NOMINMAXの環境でgdiplus.hが必要とする
    using std::max;
    using std::min;
}
#include <gdiplus.h>

namespace
{
    constexpr const wchar_t* WINDOW_CLASS = L"TabKeyPad.Editor";
    constexpr const wchar_t* CANVAS_CLASS = L"TabKeyPad.Canvas";
    constexpr const wchar_t* TITLE = L"TabKeyPad 編集";
    constexpr size_t MAX_UNDO = 100;
    constexpr int PANEL_WIDTH = 320;

    // 寸法はタブレットアプリと同じ
    constexpr float GAP = 8;
    constexpr float MARGIN = 12;
    constexpr float TOP = 60;
    constexpr float PAIR_GAP = 3;
    constexpr float LABEL_HEIGHT = 20;
    constexpr float ICON_MARGIN = 7;
    constexpr unsigned ACCENT = 0xffff5a36;

    constexpr int MINUTES[] = { 0, 1, 3, 5, 10, 30 };
    constexpr int SLEEP_MINUTES[] = { 0, 30, 60, 120, 180, 360, 720 };

    std::wstring minutesText(int minutes)
    {
        return (minutes % 60 == 0 ? std::to_wstring(minutes / 60) + L"時間" : std::to_wstring(minutes) + L"分") + L"触れなかったら";
    }

    enum Command
    {
        ROW_BACK = 90,
        ROW_KIND = 100, ROW_PART, ROW_LABEL, ROW_KEYS, ROW_LONG, ROW_ALTERNATE, ROW_TARGET, ROW_SIZE, ROW_DIRECTION,
        ROW_SWAP, ROW_COLOR, ROW_IMAGE, ROW_SHOW_LABEL, ROW_ICON, ROW_DELETE,
        ROW_PAGE_NAME, ROW_PAGE_APP, ROW_AUTO_PAGE, ROW_FIXED_ROW, ROW_DIM, ROW_OFF, ROW_VIBRATION, ROW_SOUND, ROW_ARGUMENTS, ROW_WINDOW, ROW_LATCH, ROW_SLEEP,
        BUTTON_KEYS = 200, BUTTON_ALTERNATE, BUTTON_TARGET, BUTTON_NO_IMAGE, BUTTON_PAGE_APP,
        COMMAND_SAVE = 300, COMMAND_CLOSE, COMMAND_UNDO, COMMAND_REDO, COMMAND_COPY, COMMAND_PASTE, COMMAND_DELETE, COMMAND_DEFAULT,
        COMMAND_ADD_PAGE, COMMAND_DELETE_PAGE, COMMAND_PAGE_LEFT, COMMAND_PAGE_RIGHT, COMMAND_SETTINGS,
        MENU_FILE = 900, MENU_NEW, MENU_FIRST = 1000
    };

    EditorWindow* recorder = nullptr; // フック関数へ渡す手段がないため、記録中だけ使う

    std::wstring windowText(HWND window)
    {
        std::wstring text(GetWindowTextLengthW(window), L'\0');
        if (!text.empty())
        {
            text.resize(GetWindowTextW(window, text.data(), static_cast<int>(text.size()) + 1));
        }
        return text;
    }

    bool parseColor(const std::wstring& text, COLORREF& color)
    {
        if (text.size() != 7 || text[0] != L'#' || text.find_first_not_of(L"0123456789abcdefABCDEF", 1) != std::wstring::npos)
        {
            return false;
        }
        const unsigned long value = std::wcstoul(text.c_str() + 1, nullptr, 16);
        color = RGB(value >> 16 & 255, value >> 8 & 255, value & 255);
        return true;
    }

    void addRoundRect(Gdiplus::GraphicsPath& path, const Gdiplus::RectF& area, float radius)
    {
        const float size = radius * 2;
        path.AddArc(area.X, area.Y, size, size, 180, 90);
        path.AddArc(area.GetRight() - size, area.Y, size, size, 270, 90);
        path.AddArc(area.GetRight() - size, area.GetBottom() - size, size, size, 0, 90);
        path.AddArc(area.X, area.GetBottom() - size, size, size, 90, 90);
        path.CloseFigure();
    }

    void fillRoundRect(Gdiplus::Graphics& graphics, const Gdiplus::RectF& area, float radius, unsigned color)
    {
        Gdiplus::GraphicsPath path;
        addRoundRect(path, area, radius);
        const Gdiplus::SolidBrush brush{ Gdiplus::Color(color) };
        graphics.FillPath(&brush, &path);
    }

    void strokeRoundRect(Gdiplus::Graphics& graphics, Gdiplus::RectF area, float radius, float width, unsigned color)
    {
        area.Inflate(-width / 2, -width / 2);
        Gdiplus::GraphicsPath path;
        addRoundRect(path, area, radius);
        const Gdiplus::Pen pen(Gdiplus::Color(color), width);
        graphics.DrawPath(&pen, &path);
    }

    // drawTextは空白で改行するため、1行で出す文字は空白を置き換える
    std::wstring singleLine(std::wstring text)
    {
        std::replace(text.begin(), text.end(), L' ', L'\u00a0');
        return text;
    }

    // 登録用のキー名。parseKeysで読み戻せるものだけを返す
    std::wstring recordedName(WORD vk)
    {
        std::wstring name = keyName(vk);
        std::vector<KeyStroke> keys;
        if (parseKeys(name, keys))
        {
            return name;
        }
        const UINT character = MapVirtualKeyW(vk, MAPVK_VK_TO_CHAR) & 0x7fff;
        name = character > L' ' && character < 0x7f ? std::wstring(1, static_cast<wchar_t>(character)) : L"";
        return !name.empty() && parseKeys(name, keys) ? name : L"";
    }

    WORD plainModifier(WORD vk)
    {
        switch (vk)
        {
        case VK_SHIFT: case VK_LSHIFT: case VK_RSHIFT: return VK_LSHIFT;
        case VK_CONTROL: case VK_LCONTROL: case VK_RCONTROL: return VK_LCONTROL;
        case VK_MENU: case VK_LMENU: case VK_RMENU: return VK_LMENU;
        case VK_LWIN: case VK_RWIN: return VK_LWIN;
        default: return 0;
        }
    }

    std::wstring joinKeys(const std::vector<WORD>& modifiers, const std::wstring& last)
    {
        std::wstring text;
        for (const WORD vk : std::initializer_list<WORD>{ VK_LCONTROL, VK_LSHIFT, VK_LMENU, VK_LWIN })
        {
            if (std::find(modifiers.begin(), modifiers.end(), vk) != modifiers.end())
            {
                text += (text.empty() ? L"" : L"+") + keyName(vk);
            }
        }
        return last.empty() ? text : text + (text.empty() ? L"" : L"+") + last;
    }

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
}

EditorWindow::EditorWindow(HINSTANCE instance, std::filesystem::path imageFolder, const std::string& json, std::string defaultJson,
    std::function<void(const std::string&)> save, std::function<void()> closed)
    : instance_(instance), imageFolder_(std::move(imageFolder)), defaultJson_(std::move(defaultJson)), save_(std::move(save)),
      closed_(std::move(closed)), document_(LayoutDocument::load(json)), savedJson_(document_.toJson())
{
    Gdiplus::GdiplusStartupInput input;
    if (Gdiplus::GdiplusStartup(&gdiplus_, &input, nullptr) != Gdiplus::Ok)
    {
        throw std::runtime_error("描画機能を初期化できません");
    }
    WNDCLASSW windowClass{};
    windowClass.lpfnWndProc = windowProc;
    windowClass.hInstance = instance_;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hIcon = LoadIconW(instance_, MAKEINTRESOURCEW(IDI_APP));
    windowClass.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    windowClass.lpszClassName = WINDOW_CLASS;
    RegisterClassW(&windowClass);
    windowClass.style = CS_HREDRAW | CS_VREDRAW;
    windowClass.lpfnWndProc = canvasProc;
    windowClass.hbrBackground = nullptr;
    windowClass.lpszClassName = CANVAS_CLASS;
    RegisterClassW(&windowClass);

    const UINT dpi = GetDpiForSystem();
    window_ = CreateWindowExW(WS_EX_CONTROLPARENT, WINDOW_CLASS, TITLE, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT,
        MulDiv(1320, dpi, 96), MulDiv(780, dpi, 96), nullptr, nullptr, instance_, this);
    winrt::check_bool(window_ != nullptr);
    createMenu();
    createControls();
    applyFont();
    showProperties();
    setHint(L"空いているマスを右クリックすると追加、ドラッグで移動します。アプリや画像はドロップで登録できます。");
}

EditorWindow::~EditorWindow()
{
    stopRecording();
    if (window_ != nullptr)
    {
        SetWindowLongPtrW(window_, GWLP_USERDATA, 0);
        SetWindowLongPtrW(canvas_, GWLP_USERDATA, 0);
        DestroyWindow(window_);
    }
    DeleteObject(font_);
    images_.clear();
    Gdiplus::GdiplusShutdown(gdiplus_);
}

void EditorWindow::show()
{
    ShowWindow(window_, IsIconic(window_) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(window_);
}

bool EditorWindow::translate(MSG& message)
{
    if (message.hwnd != window_ && !IsChild(window_, message.hwnd))
    {
        return false;
    }
    if (message.message == WM_KEYDOWN)
    {
        wchar_t name[32]{};
        GetClassNameW(message.hwnd, name, ARRAYSIZE(name));
        const bool isEditing = isSameName(name, WC_EDITW);
        const bool isControl = GetKeyState(VK_CONTROL) < 0;
        int command = 0;
        if (isControl && message.wParam == 'S')
        {
            command = COMMAND_SAVE;
        }
        else if (isEditing)
        {
            command = 0; // 文字の編集を優先する
        }
        else if (isControl)
        {
            command = message.wParam == 'Z' ? (GetKeyState(VK_SHIFT) < 0 ? COMMAND_REDO : COMMAND_UNDO)
                : message.wParam == 'Y' ? COMMAND_REDO : message.wParam == 'C' ? COMMAND_COPY : message.wParam == 'V' ? COMMAND_PASTE : 0;
        }
        else if (message.wParam == VK_DELETE)
        {
            command = COMMAND_DELETE;
        }
        if (command != 0)
        {
            handleCommand(command, 0);
            return true;
        }
    }
    return IsDialogMessageW(window_, &message) != FALSE;
}

bool EditorWindow::confirmClose()
{
    if (document_.toJson() == savedJson_)
    {
        return true;
    }
    show();
    const int answer = MessageBoxW(window_, L"変更を保存しますか？", TITLE, MB_YESNOCANCEL | MB_ICONQUESTION);
    if (answer == IDYES)
    {
        save();
        return document_.toJson() == savedJson_;
    }
    return answer == IDNO;
}

LRESULT CALLBACK EditorWindow::windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message == WM_NCCREATE)
    {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        static_cast<EditorWindow*>(create->lpCreateParams)->window_ = window;
    }
    auto* const editor = reinterpret_cast<EditorWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    return editor != nullptr ? editor->handleMessage(message, wParam, lParam) : DefWindowProcW(window, message, wParam, lParam);
}

LRESULT CALLBACK EditorWindow::canvasProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message == WM_NCCREATE)
    {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        static_cast<EditorWindow*>(create->lpCreateParams)->canvas_ = window;
    }
    auto* const editor = reinterpret_cast<EditorWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    return editor != nullptr ? editor->handleCanvas(message, wParam, lParam) : DefWindowProcW(window, message, wParam, lParam);
}

LRESULT EditorWindow::handleMessage(UINT message, WPARAM wParam, LPARAM lParam)
{
    switch (message)
    {
    case WM_SIZE:
        arrange();
        return 0;
    case WM_GETMINMAXINFO:
        reinterpret_cast<MINMAXINFO*>(lParam)->ptMinTrackSize = { scale(860), scale(750) };
        return 0;
    case WM_DPICHANGED:
    {
        const RECT& area = *reinterpret_cast<const RECT*>(lParam);
        applyFont();
        SetWindowPos(window_, nullptr, area.left, area.top, area.right - area.left, area.bottom - area.top, SWP_NOZORDER | SWP_NOACTIVATE);
        arrange();
        return 0;
    }
    case WM_ACTIVATE:
        if (LOWORD(wParam) == WA_INACTIVE)
        {
            stopRecording();
        }
        break;
    case WM_COMMAND:
        handleCommand(LOWORD(wParam), HIWORD(wParam));
        return 0;
    case WM_CLOSE:
        if (confirmClose())
        {
            ShowWindow(window_, SW_HIDE);
            closed_();
        }
        return 0;
    }
    return DefWindowProcW(window_, message, wParam, lParam);
}

LRESULT EditorWindow::handleCanvas(UINT message, WPARAM wParam, LPARAM lParam)
{
    const POINT point{ GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
    switch (message)
    {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT:
    {
        PAINTSTRUCT paintStruct{};
        const HDC context = BeginPaint(canvas_, &paintStruct);
        paint(context);
        EndPaint(canvas_, &paintStruct);
        return 0;
    }
    case WM_LBUTTONDOWN:
    {
        SetFocus(canvas_);
        for (size_t i = 0; i < tabs_.size(); ++i)
        {
            if (PtInRect(&tabs_[i], point))
            {
                selectPage(static_cast<int>(i));
                return 0;
            }
        }
        int x = 0;
        int y = 0;
        if (!cellAt(point, x, y))
        {
            select(0);
            return 0;
        }
        if (const EditItem* item = document_.itemAt(page_, x, y))
        {
            const int id = item->id;
            select(id, item->kind == ItemKind::Pair ? partAt(*item, point) : 0);
            drag_ = { id, point, point, false };
            SetCapture(canvas_);
            return 0;
        }
        select(0);
        return 0;
    }
    case WM_RBUTTONUP:
    {
        int x = 0;
        int y = 0;
        if (drag_.id != 0 || !cellAt(point, x, y) || document_.itemAt(page_, x, y) != nullptr)
        {
            return 0;
        }
        SetFocus(canvas_);
        select(0);
        POINT position = point;
        ClientToScreen(canvas_, &position);
        const HMENU menu = CreatePopupMenu();
        AppendMenuW(menu, MF_STRING, MENU_NEW, L"新規ボタン");
        const int command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, position.x, position.y, 0, window_, nullptr);
        DestroyMenu(menu);
        if (command == MENU_NEW)
        {
            beginChange();
            const int id = document_.add(page_, x, y);
            endChange();
            select(id);
        }
        return 0;
    }
    case WM_MOUSEMOVE:
        if (drag_.id != 0)
        {
            drag_.current = point;
            drag_.isMoved = drag_.isMoved || std::abs(point.x - drag_.start.x) > scale(4) || std::abs(point.y - drag_.start.y) > scale(4);
            InvalidateRect(canvas_, nullptr, FALSE);
        }
        return 0;
    case WM_LBUTTONUP:
        if (drag_.id != 0)
        {
            finishDrag(point);
            ReleaseCapture();
        }
        return 0;
    case WM_CAPTURECHANGED:
        drag_ = {};
        InvalidateRect(canvas_, nullptr, FALSE);
        return 0;
    case WM_DROPFILES:
        dropFiles(reinterpret_cast<HDROP>(wParam));
        return 0;
    }
    return DefWindowProcW(canvas_, message, wParam, lParam);
}

void EditorWindow::createMenu()
{
    const HMENU menu = CreateMenu();
    const auto append = [menu](const wchar_t* title, std::initializer_list<std::pair<int, const wchar_t*>> items)
    {
        const HMENU popup = CreatePopupMenu();
        for (const auto& [id, text] : items)
        {
            AppendMenuW(popup, id == 0 ? MF_SEPARATOR : MF_STRING, id, text);
        }
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(popup), title);
    };
    append(L"ファイル(&F)", { { COMMAND_SAVE, L"保存してタブレットに反映(&S)\tCtrl+S" }, { 0, L"" }, { COMMAND_CLOSE, L"閉じる(&X)" } });
    append(L"編集(&E)", { { COMMAND_UNDO, L"元に戻す(&U)\tCtrl+Z" }, { COMMAND_REDO, L"やり直し(&R)\tCtrl+Y" }, { 0, L"" },
        { COMMAND_COPY, L"ボタンをコピー(&C)\tCtrl+C" }, { COMMAND_PASTE, L"貼り付け(&P)\tCtrl+V" }, { COMMAND_DELETE, L"ボタンを削除(&D)\tDelete" },
        { 0, L"" }, { COMMAND_DEFAULT, L"すべて初期配置に戻す(&I)" } });
    append(L"ページ(&P)", { { COMMAND_ADD_PAGE, L"追加(&A)" }, { COMMAND_DELETE_PAGE, L"このページを削除(&D)" }, { 0, L"" },
        { COMMAND_PAGE_LEFT, L"左へ移動(&L)" }, { COMMAND_PAGE_RIGHT, L"右へ移動(&R)" } });
    append(L"設定(&S)", { { COMMAND_SETTINGS, L"ページと全体の設定を開く(&O)" } });
    SetMenu(window_, menu);
}

EditorWindow::Row EditorWindow::makeRow(const wchar_t* label, const wchar_t* type, DWORD style, int id, const wchar_t* text, const wchar_t* button, int buttonId)
{
    const auto create = [this](const wchar_t* className, const wchar_t* caption, DWORD controlStyle, DWORD extended, int controlId)
    {
        return CreateWindowExW(extended, className, caption, WS_CHILD | controlStyle, 0, 0, 0, 0, window_,
            reinterpret_cast<HMENU>(static_cast<INT_PTR>(controlId)), instance_, nullptr);
    };
    Row row;
    if (label != nullptr)
    {
        row.label = create(WC_STATICW, label, 0, 0, -1);
    }
    const bool isEdit = isSameName(type, WC_EDITW);
    row.control = create(type, text, style | WS_TABSTOP, isEdit ? WS_EX_CLIENTEDGE : 0, id);
    if (button != nullptr)
    {
        row.button = create(WC_BUTTONW, button, WS_TABSTOP, 0, buttonId);
    }
    rows_[id] = row;
    rowOrder_.push_back(id);
    return row;
}

void EditorWindow::createControls()
{
    canvas_ = CreateWindowExW(0, CANVAS_CLASS, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 0, 0, window_, nullptr, instance_, this);
    winrt::check_bool(canvas_ != nullptr);
    DragAcceptFiles(canvas_, TRUE);

    constexpr DWORD COMBO = CBS_DROPDOWNLIST | WS_VSCROLL;
    makeRow(nullptr, WC_BUTTONW, 0, ROW_BACK, L"← ページと全体の設定へ戻る");
    makeRow(L"種類", WC_COMBOBOXW, COMBO, ROW_KIND);
    makeRow(L"編集するボタン", WC_COMBOBOXW, COMBO, ROW_PART);
    makeRow(L"文字（空白で改行）", WC_EDITW, ES_AUTOHSCROLL, ROW_LABEL);
    makeRow(L"割り当てるキー", WC_EDITW, ES_AUTOHSCROLL, ROW_KEYS, L"", L"押して登録", BUTTON_KEYS);
    makeRow(L"長押し", WC_COMBOBOXW, COMBO, ROW_LONG);
    makeRow(L"長押しのキー", WC_EDITW, ES_AUTOHSCROLL, ROW_ALTERNATE, L"", L"押して登録", BUTTON_ALTERNATE);
    makeRow(L"起動先", WC_EDITW, ES_AUTOHSCROLL, ROW_TARGET, L"", L"選択...", BUTTON_TARGET);
    makeRow(L"引数（なければ空）", WC_EDITW, ES_AUTOHSCROLL, ROW_ARGUMENTS);
    makeRow(L"実行中の黒い画面", WC_COMBOBOXW, COMBO, ROW_WINDOW);
    makeRow(L"大きさ", WC_COMBOBOXW, COMBO, ROW_SIZE);
    makeRow(L"向き", WC_COMBOBOXW, COMBO, ROW_DIRECTION);
    makeRow(nullptr, WC_BUTTONW, 0, ROW_SWAP, L"UPとDOWNの並びを入れ替え");
    makeRow(nullptr, WC_BUTTONW, 0, ROW_COLOR, L"背景色...");
    makeRow(nullptr, WC_BUTTONW, 0, ROW_IMAGE, L"画像を選ぶ...", L"画像を外す", BUTTON_NO_IMAGE);
    // アイコンの切り替えで文字の行が出入りするため、押した場所がずれないようにアイコンを先に置く
    makeRow(nullptr, WC_BUTTONW, BS_AUTOCHECKBOX, ROW_ICON, L"アプリのアイコンを出す");
    makeRow(nullptr, WC_BUTTONW, BS_AUTOCHECKBOX, ROW_SHOW_LABEL, L"画像と一緒に文字を出す");
    makeRow(nullptr, WC_BUTTONW, 0, ROW_DELETE, L"このボタンを削除");
    makeRow(L"ページ名", WC_EDITW, ES_AUTOHSCROLL, ROW_PAGE_NAME);
    makeRow(L"このページを自動で出すアプリ（;で複数）", WC_EDITW, ES_AUTOHSCROLL, ROW_PAGE_APP, L"", L"追加...", BUTTON_PAGE_APP);
    makeRow(nullptr, WC_BUTTONW, BS_AUTOCHECKBOX, ROW_AUTO_PAGE, L"使用中のアプリに合わせてページを切り替える");
    makeRow(nullptr, WC_BUTTONW, BS_AUTOCHECKBOX, ROW_FIXED_ROW, L"上1列を全ページで固定する");
    makeRow(nullptr, WC_BUTTONW, BS_AUTOCHECKBOX, ROW_LATCH, L"Shiftなどをタップで効かせる・固定する");
    makeRow(L"使っていないときにタブレットを暗くする", WC_COMBOBOXW, COMBO, ROW_DIM);
    makeRow(L"使っていないときにタブレットの画面を消す", WC_COMBOBOXW, COMBO, ROW_OFF);
    makeRow(L"使っていないときにタブレットをスリープさせる", WC_COMBOBOXW, COMBO, ROW_SLEEP);
    makeRow(L"ボタンを押したときの振動", WC_COMBOBOXW, COMBO, ROW_VIBRATION);
    makeRow(L"ボタンを押したときのクリック音", WC_COMBOBOXW, COMBO, ROW_SOUND);

    hint_ = CreateWindowExW(0, WC_STATICW, L"", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, window_, nullptr, instance_, nullptr);
    saveButton_ = CreateWindowExW(0, WC_BUTTONW, L"保存してタブレットに反映", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0, 0, 0, window_,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(COMMAND_SAVE)), instance_, nullptr);
}

void EditorWindow::applyFont()
{
    NONCLIENTMETRICSW metrics{ sizeof(metrics) };
    SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, GetDpiForWindow(window_));
    const HFONT font = CreateFontIndirectW(&metrics.lfMessageFont);
    EnumChildWindows(window_, [](HWND child, LPARAM value) -> BOOL
    {
        SendMessageW(child, WM_SETFONT, static_cast<WPARAM>(value), TRUE);
        return TRUE;
    }, reinterpret_cast<LPARAM>(font));
    DeleteObject(font_);
    font_ = font;
}

void EditorWindow::arrange()
{
    if (saveButton_ == nullptr)
    {
        return;
    }
    RECT area{};
    GetClientRect(window_, &area);
    const int margin = scale(12);
    const int width = scale(PANEL_WIDTH) - margin * 2;
    const int left = area.right - width - margin;
    const int height = scale(26);
    const int buttonWidth = scale(88);
    MoveWindow(canvas_, 0, 0, left - margin, area.bottom, TRUE);
    const int bottom = area.bottom - margin - scale(36);
    int y = margin;
    for (const int id : rowOrder_)
    {
        const Row& row = rows_[id];
        for (const HWND window : { row.label, row.control, row.button })
        {
            if (window != nullptr)
            {
                ShowWindow(window, row.isVisible && (window != row.button || row.isButtonVisible) ? SW_SHOW : SW_HIDE);
            }
        }
        if (!row.isVisible)
        {
            continue;
        }
        if (id == ROW_DELETE)
        {
            // 他の行の増減で動くと誤って押すため、下端に固定する
            MoveWindow(row.control, left, bottom - scale(68) - height, width, height, TRUE);
            continue;
        }
        if (row.label != nullptr)
        {
            MoveWindow(row.label, left, y, width, scale(17), TRUE);
            y += scale(18);
        }
        const bool isCombo = id == ROW_KIND || id == ROW_PART || id == ROW_LONG || id == ROW_SIZE || id == ROW_DIRECTION || id == ROW_DIM || id == ROW_OFF || id == ROW_SLEEP || id == ROW_VIBRATION || id == ROW_SOUND || id == ROW_WINDOW;
        MoveWindow(row.control, left, y, row.button != nullptr && row.isButtonVisible ? width - buttonWidth - scale(6) : width, isCombo ? scale(240) : height, TRUE);
        if (row.button != nullptr)
        {
            MoveWindow(row.button, left + width - buttonWidth, y, buttonWidth, height, TRUE);
        }
        y += height + scale(8);
    }
    MoveWindow(saveButton_, left, bottom, width, scale(36), TRUE);
    MoveWindow(hint_, left, bottom - scale(60), width, scale(54), TRUE);
}

void EditorWindow::setCombo(HWND combo, const std::vector<std::wstring>& items, int selected)
{
    SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    for (const std::wstring& item : items)
    {
        SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item.c_str()));
    }
    SendMessageW(combo, CB_SETCURSEL, selected, 0);
}

void EditorWindow::showMinutes(int id, std::span<const int> choices, int minutes, const wchar_t* never)
{
    std::vector<std::wstring> items;
    for (const int value : choices)
    {
        items.push_back(value == 0 ? never : minutesText(value));
    }
    const int selected = static_cast<int>(std::find(choices.begin(), choices.end(), minutes) - choices.begin());
    if (selected == static_cast<int>(choices.size()))
    {
        items.push_back(minutesText(minutes));
    }
    setCombo(rows_[id].control, items, selected);
}

void EditorWindow::showProperties()
{
    isUpdating_ = true;
    const auto setText = [this](int id, const std::wstring& text)
    {
        // 入力中の欄を書き直すとカーソルが先頭へ戻るため、違うときだけ変える
        if (windowText(rows_[id].control) != text)
        {
            SetWindowTextW(rows_[id].control, text.c_str());
        }
    };
    const auto setCheck = [this](int id, bool value)
    {
        SendMessageW(rows_[id].control, BM_SETCHECK, value ? BST_CHECKED : BST_UNCHECKED, 0);
    };
    std::map<int, bool> visible;
    if (const EditItem* item = selected())
    {
        const EditPart* const part = selectedPart();
        const EditAction& action = *selectedAction();
        const bool isPair = item->kind == ItemKind::Pair;
        const bool hasKeys = isPair || item->kind == ItemKind::Key;
        const bool isLaunch = item->kind == ItemKind::Launch;
        const bool isUrl = item->kind == ItemKind::Url;
        const bool isScript = item->kind == ItemKind::Script;
        visible[ROW_BACK] = true;
        visible[ROW_KIND] = true;
        setCombo(rows_[ROW_KIND].control, { L"キー・ショートカット", L"修飾キー", L"アプリの切替・起動", L"ページ移動", L"UP/DOWN組（同時押しでクリック）", L"タブレットの画面を消す", L"URLをブラウザで開く", L"スクリプトを実行", L"フルキーボードを開く", L"タブレットをスリープさせる", L"マウスの左クリック", L"マウスの右クリック", L"マウスの中クリック" }, static_cast<int>(item->kind));
        visible[ROW_PART] = isPair;
        setCombo(rows_[ROW_PART].control, { L"UP", L"DOWN", L"同時押し（クリック）" }, part_);
        visible[ROW_LABEL] = part != nullptr;
        visible[ROW_KEYS] = hasKeys || item->kind == ItemKind::Modifier;
        setText(ROW_KEYS, action.keys);
        visible[ROW_LONG] = hasKeys;
        setCombo(rows_[ROW_LONG].control, { L"何もしない（押したまま）", L"リピート", L"別の機能" }, static_cast<int>(action.longPress));
        visible[ROW_ALTERNATE] = hasKeys && action.longPress == LongPress::Alternate;
        setText(ROW_ALTERNATE, action.alternate);
        visible[ROW_TARGET] = isLaunch || isUrl || isScript || item->kind == ItemKind::Page;
        SetWindowTextW(rows_[ROW_TARGET].label, isLaunch ? L"起動するアプリ、フォルダー、URL" : isUrl ? L"開くURL" : isScript ? L"実行するファイル（.ps1 .bat .cmd）" : L"移動先のページ名");
        rows_[ROW_TARGET].isButtonVisible = !isUrl;
        setText(ROW_TARGET, item->target);
        visible[ROW_ARGUMENTS] = isScript;
        setText(ROW_ARGUMENTS, item->arguments);
        visible[ROW_WINDOW] = isScript;
        setCombo(rows_[ROW_WINDOW].control, { L"出さない（失敗したら通知）", L"出す", L"出して、終わっても閉じない" }, static_cast<int>(item->scriptWindow));
        visible[ROW_SIZE] = !isPair;
        std::vector<std::wstring> sizes{ L"1マス", L"2マス横", L"2マス縦" };
        int size = item->w == 1 && item->h == 1 ? 0 : item->w == 2 && item->h == 1 ? 1 : item->w == 1 && item->h == 2 ? 2 : 3;
        if (size == 3)
        {
            sizes.push_back(std::to_wstring(item->w) + L"×" + std::to_wstring(item->h) + L"マス");
        }
        setCombo(rows_[ROW_SIZE].control, sizes, size);
        visible[ROW_DIRECTION] = isPair;
        setCombo(rows_[ROW_DIRECTION].control, { L"縦", L"横" }, item->isVertical ? 0 : 1);
        visible[ROW_SWAP] = isPair;
        visible[ROW_DELETE] = true;
        if (part != nullptr)
        {
            setText(ROW_LABEL, part->label);
            const bool isIcon = canShowIcon(item->kind) && item->isIconShown && part->image.empty();
            visible[ROW_COLOR] = true;
            visible[ROW_IMAGE] = true;
            EnableWindow(rows_[ROW_IMAGE].button, !part->image.empty());
            visible[ROW_SHOW_LABEL] = isIcon || !part->image.empty();
            setCheck(ROW_SHOW_LABEL, part->isLabelShown);
            visible[ROW_ICON] = canShowIcon(item->kind) && part->image.empty();
            SetWindowTextW(rows_[ROW_ICON].control, isUrl ? L"ブラウザのアイコンを出す" : isLaunch ? L"アプリのアイコンを出す" : L"アイコンを出す");
            setCheck(ROW_ICON, item->isIconShown);
        }
    }
    else
    {
        for (const int id : { ROW_PAGE_NAME, ROW_PAGE_APP, ROW_AUTO_PAGE, ROW_FIXED_ROW, ROW_LATCH, ROW_DIM, ROW_OFF, ROW_SLEEP, ROW_VIBRATION, ROW_SOUND })
        {
            visible[id] = true;
        }
        setText(ROW_PAGE_NAME, document_.pages[page_].name);
        setText(ROW_PAGE_APP, document_.pages[page_].app);
        setCheck(ROW_AUTO_PAGE, document_.isAutoPage);
        setCheck(ROW_FIXED_ROW, document_.hasFixedRow);
        setCheck(ROW_LATCH, document_.isLatchEnabled);
        showMinutes(ROW_DIM, MINUTES, document_.dimMinutes, L"暗くしない");
        showMinutes(ROW_OFF, MINUTES, document_.offMinutes, L"消さない");
        showMinutes(ROW_SLEEP, SLEEP_MINUTES, document_.sleepMinutes, L"スリープさせない");
        setCombo(rows_[ROW_VIBRATION].control, { L"なし", L"弱", L"標準", L"強" }, document_.vibration);
        setCombo(rows_[ROW_SOUND].control, { L"なし", L"小", L"標準", L"大" }, document_.sound);
    }
    for (auto& [id, row] : rows_)
    {
        row.isVisible = visible[id];
    }
    isUpdating_ = false;
    arrange();
    SetWindowTextW(window_, (std::wstring(document_.toJson() == savedJson_ ? L"" : L"* ") + TITLE).c_str());
    InvalidateRect(canvas_, nullptr, FALSE);
}

void EditorWindow::handleCommand(int id, int code)
{
    if (isUpdating_)
    {
        return;
    }
    if (id == ROW_LABEL || id == ROW_KEYS || id == ROW_ALTERNATE || id == ROW_TARGET || id == ROW_ARGUMENTS || id == ROW_PAGE_NAME || id == ROW_PAGE_APP)
    {
        if (code == EN_CHANGE)
        {
            handleEdit(id);
        }
        else if (code == EN_KILLFOCUS)
        {
            editingId_ = 0;
        }
        return;
    }
    if (id == ROW_KIND || id == ROW_PART || id == ROW_LONG || id == ROW_SIZE || id == ROW_DIRECTION || id == ROW_DIM || id == ROW_OFF || id == ROW_SLEEP || id == ROW_VIBRATION || id == ROW_SOUND || id == ROW_WINDOW)
    {
        if (code == CBN_SELCHANGE)
        {
            handleCombo(id);
        }
        return;
    }
    EditItem* const item = selected();
    switch (id)
    {
    case ROW_BACK:
    case COMMAND_SETTINGS:
        select(0);
        break;
    case COMMAND_SAVE:
        save();
        break;
    case COMMAND_CLOSE:
        PostMessageW(window_, WM_CLOSE, 0, 0);
        break;
    case COMMAND_UNDO:
        restore(undo_, redo_);
        break;
    case COMMAND_REDO:
        restore(redo_, undo_);
        break;
    case COMMAND_COPY:
        if (item != nullptr)
        {
            copied_ = std::make_unique<EditItem>(*item);
            setHint(L"コピーしました。別のページにも貼り付けられます。");
        }
        break;
    case COMMAND_PASTE:
        if (copied_)
        {
            beginChange();
            const int pasted = document_.paste(page_, *copied_);
            endChange();
            pasted != 0 ? select(pasted) : setHint(L"貼り付けるための空きがありません。");
        }
        break;
    case COMMAND_DELETE:
    case ROW_DELETE:
        if (item != nullptr)
        {
            beginChange();
            document_.remove(page_, selected_);
            endChange();
            select(0);
        }
        break;
    case COMMAND_DEFAULT:
        if (MessageBoxW(window_, L"すべてのページと固定列を初期配置に戻しますか？\n保存するまでは「元に戻す」で取り消せます。", TITLE, MB_OKCANCEL | MB_ICONWARNING) == IDOK)
        {
            beginChange();
            document_ = LayoutDocument::load(defaultJson_);
            endChange();
            selectPage(0);
        }
        break;
    case COMMAND_ADD_PAGE:
        addPage();
        break;
    case COMMAND_DELETE_PAGE:
        deletePage();
        break;
    case COMMAND_PAGE_LEFT:
        movePage(-1);
        break;
    case COMMAND_PAGE_RIGHT:
        movePage(1);
        break;
    case ROW_SWAP:
        if (item != nullptr)
        {
            beginChange();
            selected()->isReversed = !selected()->isReversed;
            endChange();
        }
        break;
    case ROW_COLOR:
        chooseColor();
        break;
    case ROW_IMAGE:
        chooseImage();
        break;
    case BUTTON_NO_IMAGE:
        if (selectedPart() != nullptr)
        {
            beginChange();
            selectedPart()->image.clear();
            selectedPart()->isLabelShown = canShowIcon(selected()->kind) && selected()->isIconShown;
            endChange();
        }
        break;
    case ROW_SHOW_LABEL:
        if (selectedPart() != nullptr)
        {
            beginChange();
            selectedPart()->isLabelShown = !selectedPart()->isLabelShown;
            endChange();
        }
        break;
    case ROW_ICON:
        if (item != nullptr)
        {
            beginChange();
            selected()->isIconShown = !selected()->isIconShown;
            selected()->main.isLabelShown = selected()->isIconShown;
            endChange();
        }
        break;
    case ROW_AUTO_PAGE:
        beginChange();
        document_.isAutoPage = !document_.isAutoPage;
        endChange();
        break;
    case ROW_LATCH:
        beginChange();
        document_.isLatchEnabled = !document_.isLatchEnabled;
        endChange();
        break;
    case ROW_FIXED_ROW:
        beginChange();
        document_.hasFixedRow = !document_.hasFixedRow;
        endChange();
        if (const int count = document_.hiddenCount(page_); count > 0)
        {
            setHint(L"このページの上1列にある" + std::to_wstring(count) + L"個は、固定列の表示中は隠れます。");
        }
        break;
    case BUTTON_KEYS:
        startRecording(ROW_KEYS, rows_[ROW_KEYS].button);
        break;
    case BUTTON_ALTERNATE:
        startRecording(ROW_ALTERNATE, rows_[ROW_ALTERNATE].button);
        break;
    case BUTTON_TARGET:
        chooseTarget(rows_[ROW_TARGET].button);
        break;
    case BUTTON_PAGE_APP:
        chooseApp(rows_[ROW_PAGE_APP].button);
        break;
    }
}

void EditorWindow::handleEdit(int id)
{
    const std::wstring text = windowText(rows_[id].control);
    const bool isPageRow = id == ROW_PAGE_NAME || id == ROW_PAGE_APP;
    if (!isPageRow && selected() == nullptr)
    {
        return;
    }
    if (editingId_ != id)
    {
        beginChange();
        editingId_ = id;
    }
    setHint(L"");
    if (id == ROW_PAGE_NAME)
    {
        document_.renamePage(page_, text);
    }
    else if (id == ROW_PAGE_APP)
    {
        document_.pages[page_].app = text;
    }
    else if (id == ROW_LABEL && selectedPart() != nullptr)
    {
        selectedPart()->label = text;
    }
    else if (id == ROW_TARGET)
    {
        selected()->target = text;
        selected()->process.clear();
    }
    else if (id == ROW_ARGUMENTS)
    {
        selected()->arguments = text;
    }
    else if (id == ROW_KEYS || id == ROW_ALTERNATE)
    {
        (id == ROW_KEYS ? selectedAction()->keys : selectedAction()->alternate) = text;
        std::vector<KeyStroke> keys;
        if (!text.empty() && !parseKeys(text, keys))
        {
            setHint(L"キーの指定が正しくありません。例: Ctrl+Shift+Z、F5、Space");
        }
    }
    showProperties();
}

void EditorWindow::handleCombo(int id)
{
    const int index = static_cast<int>(SendMessageW(rows_[id].control, CB_GETCURSEL, 0, 0));
    if (id == ROW_VIBRATION)
    {
        if (index >= 0)
        {
            beginChange();
            document_.vibration = index;
            endChange();
        }
        return;
    }
    if (id == ROW_SOUND)
    {
        if (index >= 0)
        {
            beginChange();
            document_.sound = index;
            endChange();
        }
        return;
    }
    if (id == ROW_DIM || id == ROW_OFF)
    {
        if (index >= 0 && index < static_cast<int>(std::size(MINUTES)))
        {
            beginChange();
            (id == ROW_DIM ? document_.dimMinutes : document_.offMinutes) = MINUTES[index];
            endChange();
        }
        return;
    }
    if (id == ROW_SLEEP)
    {
        if (index >= 0 && index < static_cast<int>(std::size(SLEEP_MINUTES)))
        {
            beginChange();
            document_.sleepMinutes = SLEEP_MINUTES[index];
            endChange();
        }
        return;
    }
    if (selected() == nullptr || index < 0)
    {
        return;
    }
    if (id == ROW_PART)
    {
        select(selected_, index);
        return;
    }
    beginChange();
    bool isChanged = true;
    if (id == ROW_KIND)
    {
        isChanged = document_.setKind(page_, selected_, static_cast<ItemKind>(index)) || selected()->kind == static_cast<ItemKind>(index);
        part_ = 0;
    }
    else if (id == ROW_LONG)
    {
        selectedAction()->longPress = static_cast<LongPress>(index);
    }
    else if (id == ROW_WINDOW)
    {
        selected()->scriptWindow = static_cast<ScriptWindow>(index);
    }
    else if (id == ROW_SIZE && index < 3)
    {
        isChanged = document_.resize(page_, selected_, index == 1 ? 2 : 1, index == 2 ? 2 : 1);
    }
    else if (id == ROW_DIRECTION)
    {
        isChanged = document_.resize(page_, selected_, index == 0 ? 1 : 2, index == 0 ? 2 : 1);
        if (isChanged)
        {
            selected()->isVertical = index == 0;
        }
    }
    endChange();
    setHint(isChanged ? L"" : L"空いているマスが足りないため、変更できません。");
}

void EditorWindow::setHint(const std::wstring& text)
{
    SetWindowTextW(hint_, text.c_str());
}

void EditorWindow::beginChange()
{
    editingId_ = 0;
    undo_.push_back(document_);
    if (undo_.size() > MAX_UNDO)
    {
        undo_.erase(undo_.begin());
    }
    redo_.clear();
}

void EditorWindow::endChange()
{
    // 何も変わらなかった操作は、取り消しの対象に残さない
    if (!undo_.empty() && undo_.back().toJson() == document_.toJson())
    {
        undo_.pop_back();
    }
    showProperties();
}

void EditorWindow::restore(std::vector<LayoutDocument>& from, std::vector<LayoutDocument>& to)
{
    if (from.empty())
    {
        return;
    }
    editingId_ = 0;
    to.push_back(std::move(document_));
    document_ = std::move(from.back());
    from.pop_back();
    page_ = std::min(page_, static_cast<int>(document_.pages.size()) - 1);
    select(document_.find(page_, selected_) != nullptr ? selected_ : 0, part_);
}

void EditorWindow::select(int id, int part)
{
    stopRecording();
    editingId_ = 0;
    selected_ = id;
    part_ = part;
    showProperties();
}

void EditorWindow::selectPage(int page)
{
    page_ = page;
    select(0);
}

void EditorWindow::save()
{
    stopRecording();
    try
    {
        for (const EditPage& page : document_.pages)
        {
            if (page.name.empty())
            {
                throw std::runtime_error("名前のないページがあります");
            }
        }
        const std::string json = document_.toJson();
        save_(json);
        savedJson_ = json;
        setHint(L"保存しました。");
    }
    catch (const std::exception& error)
    {
        MessageBoxW(window_, (L"保存できません。\n" + std::wstring(winrt::to_hstring(error.what()))).c_str(), TITLE, MB_ICONERROR);
    }
    catch (const winrt::hresult_error& error)
    {
        MessageBoxW(window_, (L"保存できません。\n" + std::wstring(error.message())).c_str(), TITLE, MB_ICONERROR);
    }
    showProperties();
}

float EditorWindow::unit() const
{
    RECT area{};
    GetClientRect(canvas_, &area);
    const float pitch = document_.cell + GAP;
    return std::max(0.1f, std::min(area.right / (document_.columns * pitch - GAP + MARGIN * 2), area.bottom / (document_.rows * pitch - GAP + TOP + MARGIN)));
}

bool EditorWindow::cellAt(POINT point, int& x, int& y) const
{
    const float pitch = (document_.cell + GAP) * unit();
    x = static_cast<int>(std::floor((point.x - MARGIN * unit()) / pitch));
    y = static_cast<int>(std::floor((point.y - TOP * unit()) / pitch));
    return x >= 0 && y >= 0 && x < document_.columns && y < document_.rows;
}

int EditorWindow::partAt(const EditItem& item, POINT point) const
{
    const float pitch = (document_.cell + GAP) * unit();
    const float position = item.isVertical ? (point.y - TOP * unit()) / pitch - item.y : (point.x - MARGIN * unit()) / pitch - item.x;
    const bool isSecond = position * 2 >= (item.isVertical ? item.h : item.w);
    return isSecond != item.isReversed ? 1 : 0;
}

void EditorWindow::finishDrag(POINT point)
{
    const Drag drag = drag_;
    drag_ = {};
    const EditItem* const item = document_.find(page_, drag.id);
    if (!drag.isMoved || item == nullptr)
    {
        return;
    }
    const float pitch = (document_.cell + GAP) * unit();
    const int x = item->x + static_cast<int>(std::lround((point.x - drag.start.x) / pitch));
    const int y = item->y + static_cast<int>(std::lround((point.y - drag.start.y) / pitch));
    beginChange();
    const bool isMoved = document_.move(page_, drag.id, x, y);
    endChange();
    setHint(isMoved ? L"" : L"そこには置けません。空きが足りません。");
}

void EditorWindow::dropFiles(HDROP drop)
{
    wchar_t file[1024];
    POINT point{};
    DragQueryPoint(drop, &point);
    const UINT length = DragQueryFileW(drop, 0, file, ARRAYSIZE(file));
    DragFinish(drop);
    int x = 0;
    int y = 0;
    if (length == 0 || !cellAt(point, x, y))
    {
        return;
    }
    const EditItem* item = document_.itemAt(page_, x, y);
    const int part = item != nullptr && item->kind == ItemKind::Pair ? partAt(*item, point) : 0;
    int id = item != nullptr ? item->id : 0;
    if (id == 0)
    {
        beginChange();
        id = document_.add(page_, x, y);
        endChange();
    }
    select(id, part);
    isImageFile(file) ? setImage(file) : setTarget(file);
}

void EditorWindow::paint(HDC target)
{
    RECT area{};
    GetClientRect(canvas_, &area);
    if (area.right <= 0 || area.bottom <= 0)
    {
        return;
    }
    Gdiplus::Bitmap buffer(area.right, area.bottom, PixelFormat32bppPARGB);
    Gdiplus::Graphics graphics(&buffer);
    graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    graphics.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
    graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    graphics.Clear(Gdiplus::Color(0xff0c0c0d));

    const float u = unit();
    const float pitch = document_.cell + GAP;
    tabs_.clear();
    const Gdiplus::FontFamily family(L"Yu Gothic UI");
    const Gdiplus::Font tabFont(&family, 16 * u, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    float left = MARGIN * u;
    for (size_t i = 0; i < document_.pages.size(); ++i)
    {
        const std::wstring name = singleLine(document_.pages[i].name);
        Gdiplus::RectF size;
        graphics.MeasureString(name.c_str(), -1, &tabFont, Gdiplus::PointF(0, 0), &size);
        const Gdiplus::RectF tab(left, 4 * u, size.Width + 32 * u, 40 * u);
        const bool isSelected = static_cast<int>(i) == page_;
        if (isSelected)
        {
            fillRoundRect(graphics, tab, 6 * u, 0xff303033);
        }
        drawText(graphics, name, tab, 16 * u, isSelected ? 0xffffffff : 0xffaeaeaa);
        tabs_.push_back({ static_cast<LONG>(tab.X), static_cast<LONG>(tab.Y), static_cast<LONG>(tab.GetRight()), static_cast<LONG>(tab.GetBottom()) });
        left = tab.GetRight() + 4 * u;
    }
    if (document_.hasFixedRow)
    {
        fillRoundRect(graphics, { (MARGIN - 6) * u, (TOP - 5) * u, (document_.columns * pitch - GAP + 12) * u, (document_.cell + 10) * u }, 12 * u, 0xff212124);
    }
    const Gdiplus::SolidBrush dot(Gdiplus::Color(0xff5b5b5f));
    for (int y = 0; y < document_.rows; ++y)
    {
        for (int x = 0; x < document_.columns; ++x)
        {
            const float centerX = (MARGIN + x * pitch + document_.cell / 2.0f) * u;
            const float centerY = (TOP + y * pitch + document_.cell / 2.0f) * u;
            graphics.FillEllipse(&dot, centerX - 2 * u, centerY - 2 * u, 4 * u, 4 * u);
        }
    }

    // ドラッグ中のものを最後に描き、手前に出す
    auto items = document_.visibleItems(page_);
    std::stable_partition(items.begin(), items.end(), [this](const EditItem* item) { return item->id != drag_.id; });
    for (const EditItem* item : items)
    {
        Gdiplus::RectF outer((MARGIN + item->x * pitch) * u, (TOP + item->y * pitch) * u, (item->w * pitch - GAP) * u, (item->h * pitch - GAP) * u);
        if (item->id == drag_.id && drag_.isMoved)
        {
            outer.Offset(static_cast<float>(drag_.current.x - drag_.start.x), static_cast<float>(drag_.current.y - drag_.start.y));
        }
        if (item->kind == ItemKind::Pair)
        {
            fillRoundRect(graphics, outer, 11 * u, 0xff4b4b4f);
            const float inset = PAIR_GAP * u;
            for (int i = 0; i < 2; ++i)
            {
                Gdiplus::RectF inner = outer;
                inner.Inflate(-inset, -inset);
                if (item->isVertical)
                {
                    inner.Height = (inner.Height - inset) / 2;
                    inner.Y += i * (inner.Height + inset);
                }
                else
                {
                    inner.Width = (inner.Width - inset) / 2;
                    inner.X += i * (inner.Width + inset);
                }
                const int part = (i == 1) != item->isReversed ? 1 : 0;
                drawKey(graphics, part == 0 ? item->up : item->down, inner, *item);
                if (item->id == selected_ && (part_ == part || part_ == 2))
                {
                    strokeRoundRect(graphics, inner, 9 * u, 3 * u, 0xffffffff);
                }
            }
        }
        else
        {
            drawKey(graphics, item->main, outer, *item);
        }
        if (item->id == selected_)
        {
            outer.Inflate(4 * u, 4 * u);
            strokeRoundRect(graphics, outer, 12 * u, 3 * u, ACCENT);
        }
    }
    Gdiplus::Graphics(target).DrawImage(&buffer, 0, 0);
}

void EditorWindow::drawKey(Gdiplus::Graphics& graphics, const EditPart& part, const Gdiplus::RectF& area, const EditItem& item)
{
    const float u = unit();
    COLORREF color = RGB(0x2b, 0x2b, 0x2e);
    parseColor(part.color, color);
    fillRoundRect(graphics, area, 9 * u, Gdiplus::Color::MakeARGB(255, GetRValue(color), GetGValue(color), GetBValue(color)));
    const bool isIcon = canShowIcon(item.kind) && item.isIconShown && part.image.empty();
    Gdiplus::Bitmap* const bitmap = isIcon ? image(iconSource(item), true) : part.image.empty() ? nullptr : image(part.image, false);
    if (bitmap == nullptr)
    {
        drawText(graphics, part.label, area, document_.cell * 0.27f * u, 0xffffffff);
        return;
    }
    const float labelHeight = part.isLabelShown ? LABEL_HEIGHT * u : 0;
    if (isIcon)
    {
        const float size = std::min(area.Width, area.Height - labelHeight) - ICON_MARGIN * 2 * u;
        graphics.DrawImage(bitmap, Gdiplus::RectF(area.X + (area.Width - size) / 2, area.Y + (area.Height - labelHeight - size) / 2, size, size));
    }
    else
    {
        const float ratio = std::max(area.Width / bitmap->GetWidth(), area.Height / bitmap->GetHeight());
        const float width = bitmap->GetWidth() * ratio;
        const float height = bitmap->GetHeight() * ratio;
        Gdiplus::GraphicsPath path;
        addRoundRect(path, area, 9 * u);
        graphics.SetClip(&path);
        graphics.DrawImage(bitmap, Gdiplus::RectF(area.X + (area.Width - width) / 2, area.Y + (area.Height - height) / 2, width, height));
        if (part.isLabelShown)
        {
            const Gdiplus::SolidBrush shade(Gdiplus::Color(0xaa000000));
            graphics.FillRectangle(&shade, area.X, area.GetBottom() - labelHeight, area.Width, labelHeight);
        }
        graphics.ResetClip();
    }
    if (part.isLabelShown)
    {
        drawText(graphics, singleLine(part.label), { area.X, area.GetBottom() - labelHeight, area.Width, labelHeight }, 13 * u, 0xffffffff);
    }
}

void EditorWindow::drawText(Gdiplus::Graphics& graphics, const std::wstring& text, const Gdiplus::RectF& area, float size, unsigned color)
{
    std::vector<std::wstring> lines;
    for (size_t position = 0; position <= text.size();)
    {
        const size_t end = std::min(text.find(L' ', position), text.size());
        lines.push_back(text.substr(position, end - position));
        position = end + 1;
    }
    const Gdiplus::FontFamily family(L"Yu Gothic UI");
    const Gdiplus::StringFormat* const typographic = Gdiplus::StringFormat::GenericTypographic();
    const auto widest = [&](float fontSize)
    {
        const Gdiplus::Font font(&family, fontSize, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        float width = 0;
        for (const std::wstring& line : lines)
        {
            Gdiplus::RectF bounds;
            graphics.MeasureString(line.c_str(), -1, &font, Gdiplus::PointF(0, 0), typographic, &bounds);
            width = std::max(width, bounds.Width);
        }
        return width;
    };
    const float available = std::max(1.0f, area.Width - 10 * unit());
    if (const float width = widest(size); width > available)
    {
        size *= available / width;
    }
    const Gdiplus::Font font(&family, std::max(1.0f, size), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    const Gdiplus::SolidBrush brush{ Gdiplus::Color(color) };
    Gdiplus::StringFormat format(typographic);
    format.SetAlignment(Gdiplus::StringAlignmentCenter);
    format.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    format.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap | Gdiplus::StringFormatFlagsNoClip);
    const float lineHeight = size * 1.15f;
    float y = area.Y + area.Height / 2 - lineHeight * lines.size() / 2;
    for (const std::wstring& line : lines)
    {
        graphics.DrawString(line.c_str(), -1, &font, Gdiplus::RectF(area.X, y, area.Width, lineHeight), &format, &brush);
        y += lineHeight;
    }
}

Gdiplus::Bitmap* EditorWindow::image(const std::wstring& source, bool isIcon)
{
    const auto key = std::make_pair(source, isIcon);
    if (const auto found = images_.find(key); found != images_.end())
    {
        return found->second.get();
    }
    // 読めないものも覚えておき、描画のたびに読み直さない
    std::unique_ptr<Gdiplus::Bitmap>& result = images_[key];
    try
    {
        std::string png = isIcon ? loadBuiltInIcon(source) : std::string();
        if (png.empty())
        {
            const std::filesystem::path path = isIcon ? resolveApp(source) : imageFolder_ / source;
            if (path.empty())
            {
                return nullptr;
            }
            png = isIcon ? loadIcon(path) : loadImage(path);
        }
        winrt::com_ptr<IStream> stream;
        stream.attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(png.data()), static_cast<UINT>(png.size())));
        auto bitmap = std::make_unique<Gdiplus::Bitmap>(stream.get());
        if (bitmap->GetLastStatus() == Gdiplus::Ok)
        {
            result = std::move(bitmap);
        }
    }
    catch (const winrt::hresult_error&)
    {
        // 文字の表示に切り替わるので、編集は続けられる
    }
    return result.get();
}

void EditorWindow::addPage()
{
    beginChange();
    std::wstring name = L"新しいページ";
    const auto isUsed = [this](const std::wstring& value)
    {
        return std::any_of(document_.pages.begin(), document_.pages.end(), [&value](const EditPage& page) { return page.name == value; });
    };
    for (int number = 2; isUsed(name); ++number)
    {
        name = L"新しいページ" + std::to_wstring(number);
    }
    document_.pages.insert(document_.pages.begin() + page_ + 1, EditPage{ name, L"", {} });
    endChange();
    selectPage(page_ + 1);
}

void EditorWindow::deletePage()
{
    if (document_.pages.size() == 1)
    {
        setHint(L"最後のページは削除できません。");
        return;
    }
    beginChange();
    document_.pages.erase(document_.pages.begin() + page_);
    page_ = std::min(page_, static_cast<int>(document_.pages.size()) - 1);
    selected_ = 0;
    endChange();
    setHint(L"ページを削除しました。「元に戻す」で取り消せます。");
}

void EditorWindow::movePage(int direction)
{
    const int destination = page_ + direction;
    if (destination < 0 || destination >= static_cast<int>(document_.pages.size()))
    {
        return;
    }
    beginChange();
    std::swap(document_.pages[page_], document_.pages[destination]);
    page_ = destination;
    endChange();
}

void EditorWindow::chooseTarget(HWND button)
{
    EditItem* const item = selected();
    if (item == nullptr)
    {
        return;
    }
    const auto chooseFile = [this](const wchar_t* filter)
    {
        wchar_t file[1024]{};
        OPENFILENAMEW dialog{ sizeof(dialog) };
        dialog.hwndOwner = window_;
        dialog.lpstrFilter = filter;
        dialog.lpstrFile = file;
        dialog.nMaxFile = ARRAYSIZE(file);
        dialog.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_NODEREFERENCELINKS;
        if (GetOpenFileNameW(&dialog))
        {
            setTarget(file);
        }
    };
    if (item->kind == ItemKind::Script)
    {
        chooseFile(L"スクリプト\0*.ps1;*.bat;*.cmd\0");
        return;
    }
    RECT area{};
    GetWindowRect(button, &area);
    const HMENU menu = CreatePopupMenu();
    std::vector<RunningApp> apps;
    if (item->kind == ItemKind::Page)
    {
        for (size_t i = 0; i < document_.pages.size(); ++i)
        {
            AppendMenuW(menu, MF_STRING, MENU_FIRST + i, document_.pages[i].name.c_str());
        }
    }
    else
    {
        AppendMenuW(menu, MF_STRING, MENU_FILE, L"ファイルを選ぶ...");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING | MF_DISABLED, 0, L"起動中のアプリ");
        apps = listRunningApps();
        for (size_t i = 0; i < apps.size(); ++i)
        {
            AppendMenuW(menu, MF_STRING, MENU_FIRST + i, apps[i].name.c_str());
        }
    }
    const int command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTALIGN, area.right, area.bottom, 0, window_, nullptr);
    DestroyMenu(menu);
    if (command == MENU_FILE)
    {
        chooseFile(L"アプリとショートカット\0*.exe;*.lnk\0すべてのファイル\0*.*\0");
    }
    else if (command >= MENU_FIRST && selected() != nullptr)
    {
        const size_t index = static_cast<size_t>(command - MENU_FIRST);
        beginChange();
        EditItem& target = *selected();
        if (target.kind == ItemKind::Page)
        {
            target.target = document_.pages[index].name;
        }
        else
        {
            target.target = apps[index].target;
            target.process = apps[index].process;
            target.main.label = apps[index].name;
        }
        endChange();
    }
}

void EditorWindow::chooseApp(HWND button)
{
    RECT area{};
    GetWindowRect(button, &area);
    const HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING | MF_DISABLED, 0, L"起動中のアプリ");
    const std::vector<RunningApp> apps = listRunningApps();
    for (size_t i = 0; i < apps.size(); ++i)
    {
        AppendMenuW(menu, MF_STRING, MENU_FIRST + i, (apps[i].name + L" (" + apps[i].executable + L")").c_str());
    }
    const int command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTALIGN, area.right, area.bottom, 0, window_, nullptr);
    DestroyMenu(menu);
    if (command < MENU_FIRST)
    {
        return;
    }
    const std::wstring& name = apps[static_cast<size_t>(command - MENU_FIRST)].executable;
    std::wstring& app = document_.pages[page_].app;
    if (!isListed(app, name))
    {
        beginChange();
        app += (app.empty() ? L"" : L";") + name;
        endChange();
    }
}

void EditorWindow::chooseColor()
{
    if (selectedPart() == nullptr)
    {
        return;
    }
    static COLORREF customColors[16] = { RGB(0x2b, 0x2b, 0x2e), RGB(0x43, 0x43, 0x4a), RGB(0x24, 0x50, 0x7d), RGB(0x8c, 0x27, 0x27), RGB(0x21, 0x7a, 0x3c), RGB(0x5b, 0x3f, 0x8f), RGB(0x8a, 0x4a, 0x12) };
    CHOOSECOLORW dialog{ sizeof(dialog) };
    dialog.hwndOwner = window_;
    dialog.lpCustColors = customColors;
    dialog.Flags = CC_FULLOPEN | CC_RGBINIT;
    parseColor(selectedPart()->color, dialog.rgbResult);
    if (ChooseColorW(&dialog) && selectedPart() != nullptr)
    {
        wchar_t text[8];
        swprintf_s(text, L"#%02x%02x%02x", GetRValue(dialog.rgbResult), GetGValue(dialog.rgbResult), GetBValue(dialog.rgbResult));
        beginChange();
        selectedPart()->color = text;
        endChange();
    }
}

void EditorWindow::chooseImage()
{
    wchar_t file[1024]{};
    OPENFILENAMEW dialog{ sizeof(dialog) };
    dialog.hwndOwner = window_;
    dialog.lpstrFilter = L"画像\0*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.webp;*.ico;*.tif;*.tiff\0すべてのファイル\0*.*\0";
    dialog.lpstrFile = file;
    dialog.nMaxFile = ARRAYSIZE(file);
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&dialog))
    {
        setImage(file);
    }
}

void EditorWindow::setImage(const std::filesystem::path& path)
{
    if (selectedPart() == nullptr)
    {
        setHint(L"画像は、UPかDOWNのボタンに設定してください。");
        return;
    }
    try
    {
        loadImage(path); // 読めない画像は登録しない
        // 元のファイルを動かしても表示できるよう、設定フォルダーへ複製する
        std::filesystem::create_directories(imageFolder_);
        std::filesystem::path name = path.filename();
        if (!std::filesystem::equivalent(path.parent_path(), imageFolder_))
        {
            for (int number = 2; std::filesystem::exists(imageFolder_ / name); ++number)
            {
                name = path.stem().wstring() + L"-" + std::to_wstring(number) + path.extension().wstring();
            }
            std::filesystem::copy_file(path, imageFolder_ / name);
        }
        beginChange();
        selectedPart()->image = name;
        selectedPart()->isLabelShown = false;
        endChange();
        setHint(L"画像を設定しました。");
    }
    catch (const winrt::hresult_error&)
    {
        setHint(path.filename().wstring() + L" を画像として読み込めません。");
    }
    catch (const std::filesystem::filesystem_error&)
    {
        setHint(path.filename().wstring() + L" を設定フォルダーへ複製できません。");
    }
}

void EditorWindow::setTarget(const std::filesystem::path& path)
{
    if (selected() == nullptr)
    {
        return;
    }
    beginChange();
    const std::filesystem::path target = resolveShortcut(path);
    document_.setKind(page_, selected_, isScriptFile(target) ? ItemKind::Script : ItemKind::Launch);
    EditItem& item = *selected();
    item.target = target;
    item.process.clear();
    item.main.label = path.has_extension() ? path.stem() : path.filename();
    part_ = 0;
    endChange();
    setHint(item.main.label + L" を登録しました。");
}

void EditorWindow::startRecording(int editId, HWND button)
{
    if (recordHook_ != nullptr)
    {
        stopRecording();
        return;
    }
    recorder = this;
    recordEdit_ = editId;
    recordButton_ = button;
    recordModifiers_.clear();
    recordPressed_.clear();
    isRecorded_ = false;
    // Winキーなども登録できるよう、Windowsより先に受け取る
    recordHook_ = SetWindowsHookExW(WH_KEYBOARD_LL, recordHook, GetModuleHandleW(nullptr), 0);
    if (recordHook_ == nullptr)
    {
        setHint(L"キーの登録を開始できません。");
        return;
    }
    SetWindowTextW(button, L"中止");
    setHint(L"登録するキーを押してください。Ctrl+Shift+Zなどの組み合わせも押せます。");
}

void EditorWindow::stopRecording()
{
    if (recordHook_ != nullptr)
    {
        UnhookWindowsHookEx(recordHook_);
        recordHook_ = nullptr;
        recorder = nullptr;
        SetWindowTextW(recordButton_, L"押して登録");
        setHint(L"");
    }
}

LRESULT CALLBACK EditorWindow::recordHook(int code, WPARAM wParam, LPARAM lParam)
{
    if (code != HC_ACTION || recorder == nullptr)
    {
        return CallNextHookEx(nullptr, code, wParam, lParam);
    }
    EditorWindow& editor = *recorder;
    const auto& event = *reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
    const WORD vk = static_cast<WORD>(event.vkCode);
    const WORD modifier = plainModifier(vk);
    auto& pressed = editor.recordPressed_;
    if (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN)
    {
        if (std::find(pressed.begin(), pressed.end(), event.vkCode) == pressed.end())
        {
            pressed.push_back(event.vkCode);
            if (editor.isRecorded_)
            {
                return 1;
            }
            if (modifier != 0)
            {
                editor.recordModifiers_.push_back(modifier);
                return 1;
            }
            const std::wstring name = recordedName(vk);
            if (name.empty())
            {
                editor.setHint(L"このキーは登録できません。別のキーを押してください。");
                return 1;
            }
            editor.finishRecording(joinKeys(editor.recordModifiers_, name));
        }
        return 1;
    }
    // 記録前から押されていたキーは、離したことをWindowsへ伝える
    if (std::erase(pressed, event.vkCode) == 0)
    {
        return CallNextHookEx(nullptr, code, wParam, lParam);
    }
    if (!editor.isRecorded_ && modifier != 0)
    {
        // 修飾キーだけを押して離した
        editor.finishRecording(joinKeys(editor.recordModifiers_, L""));
    }
    if (editor.isRecorded_ && pressed.empty())
    {
        editor.stopRecording();
    }
    return 1;
}

void EditorWindow::finishRecording(const std::wstring& keys)
{
    isRecorded_ = true;
    EditAction* const action = selectedAction();
    if (action == nullptr)
    {
        return;
    }
    beginChange();
    (recordEdit_ == ROW_KEYS ? selectedAction()->keys : selectedAction()->alternate) = keys;
    endChange();
}

EditItem* EditorWindow::selected()
{
    return selected_ == 0 ? nullptr : document_.find(page_, selected_);
}

EditPart* EditorWindow::selectedPart()
{
    EditItem* const item = selected();
    if (item == nullptr || (item->kind == ItemKind::Pair && part_ == 2))
    {
        return nullptr;
    }
    return item->kind != ItemKind::Pair ? &item->main : part_ == 0 ? &item->up : &item->down;
}

EditAction* EditorWindow::selectedAction()
{
    EditItem* const item = selected();
    if (item == nullptr)
    {
        return nullptr;
    }
    EditPart* const part = selectedPart();
    return part != nullptr ? &part->action : &item->click;
}

int EditorWindow::scale(int value) const
{
    return MulDiv(value, GetDpiForWindow(window_), 96);
}
