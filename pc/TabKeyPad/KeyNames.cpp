#include "KeyNames.h"
#include <algorithm>
#include <cwctype>

namespace
{
    struct NamedKey
    {
        const wchar_t* name;
        WORD vk;
    };

    constexpr NamedKey NAMED_KEYS[] =
    {
        { L"Shift", VK_LSHIFT }, { L"Ctrl", VK_LCONTROL }, { L"Alt", VK_LMENU }, { L"Win", VK_LWIN },
        { L"RShift", VK_RSHIFT }, { L"RCtrl", VK_RCONTROL }, { L"RAlt", VK_RMENU }, { L"RWin", VK_RWIN },
        { L"Esc", VK_ESCAPE }, { L"Tab", VK_TAB }, { L"Enter", VK_RETURN }, { L"Space", VK_SPACE },
        { L"BackSpace", VK_BACK }, { L"Delete", VK_DELETE }, { L"Insert", VK_INSERT },
        { L"Home", VK_HOME }, { L"End", VK_END }, { L"PageUp", VK_PRIOR }, { L"PageDown", VK_NEXT },
        { L"Up", VK_UP }, { L"Down", VK_DOWN }, { L"Left", VK_LEFT }, { L"Right", VK_RIGHT },
        { L"PrintScreen", VK_SNAPSHOT }, { L"Pause", VK_PAUSE }, { L"CapsLock", VK_CAPITAL }, { L"Apps", VK_APPS },
        { L"Henkan", VK_CONVERT }, { L"Muhenkan", VK_NONCONVERT },
        { L"NumPlus", VK_ADD }, { L"NumMinus", VK_SUBTRACT }, { L"NumMultiply", VK_MULTIPLY },
        { L"NumDivide", VK_DIVIDE }, { L"NumDecimal", VK_DECIMAL },
        { L"VolumeUp", VK_VOLUME_UP }, { L"VolumeDown", VK_VOLUME_DOWN }, { L"VolumeMute", VK_VOLUME_MUTE },
        { L"MediaNext", VK_MEDIA_NEXT_TRACK }, { L"MediaPrev", VK_MEDIA_PREV_TRACK },
        { L"MediaPlay", VK_MEDIA_PLAY_PAUSE }, { L"MediaStop", VK_MEDIA_STOP },
    };

    bool equalsIgnoreCase(std::wstring_view a, std::wstring_view b)
    {
        return CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(), static_cast<int>(b.size()), TRUE) == CSTR_EQUAL;
    }

    bool parseNumber(std::wstring_view text, int maximum, int& value)
    {
        if (text.empty() || text.size() > 2 || !std::all_of(text.begin(), text.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; }))
        {
            return false;
        }
        value = 0;
        for (const wchar_t c : text)
        {
            value = value * 10 + (c - L'0');
        }
        return value <= maximum;
    }

    bool parseToken(std::wstring_view token, KeyStroke& key)
    {
        for (const NamedKey& named : NAMED_KEYS)
        {
            if (equalsIgnoreCase(token, named.name))
            {
                key.vk = named.vk;
                return true;
            }
        }
        if (token.size() == 1)
        {
            const wchar_t c = token[0];
            if ((c >= L'0' && c <= L'9') || (c >= L'A' && c <= L'Z'))
            {
                key.vk = c;
            }
            else if (c >= L'a' && c <= L'z')
            {
                key.vk = static_cast<WORD>(c - L'a' + L'A');
            }
            else if (c > L' ' && c < 0x7f)
            {
                key.ch = c;
            }
            else
            {
                return false;
            }
            return true;
        }
        int number = 0;
        if ((token[0] == L'F' || token[0] == L'f') && parseNumber(token.substr(1), 24, number) && number >= 1)
        {
            key.vk = static_cast<WORD>(VK_F1 + number - 1);
            return true;
        }
        if (token.size() == 4 && equalsIgnoreCase(token.substr(0, 3), L"Num") && parseNumber(token.substr(3), 9, number))
        {
            key.vk = static_cast<WORD>(VK_NUMPAD0 + number);
            return true;
        }
        return false;
    }

    bool isExtendedKey(WORD vk)
    {
        switch (vk)
        {
        case VK_RCONTROL: case VK_RMENU: case VK_LWIN: case VK_RWIN: case VK_APPS:
        case VK_INSERT: case VK_DELETE: case VK_HOME: case VK_END: case VK_PRIOR: case VK_NEXT:
        case VK_UP: case VK_DOWN: case VK_LEFT: case VK_RIGHT: case VK_DIVIDE: case VK_SNAPSHOT:
            return true;
        default:
            return false;
        }
    }
}

bool parseKeys(std::wstring_view text, std::vector<KeyStroke>& result)
{
    result.clear();
    size_t position = 0;
    while (position < text.size())
    {
        // 先頭が'+'なら、区切りではなく'+'キーそのもの
        size_t end = text.find(L'+', position + 1);
        if (end == std::wstring_view::npos)
        {
            end = text.size();
        }
        KeyStroke key;
        if (!parseToken(text.substr(position, end - position), key))
        {
            result.clear();
            return false;
        }
        result.push_back(key);
        if (end == text.size())
        {
            return true;
        }
        position = end + 1;
    }
    result.clear();
    return false;
}

std::vector<WORD> resolveKeys(const std::vector<KeyStroke>& keys)
{
    std::vector<WORD> result;
    const auto add = [&result](WORD vk)
    {
        if (std::find(result.begin(), result.end(), vk) == result.end())
        {
            result.push_back(vk);
        }
    };
    for (const KeyStroke& key : keys)
    {
        if (key.vk != 0)
        {
            add(key.vk);
            continue;
        }
        // 記号の位置は配列によって違うため、入力先の配列で調べる
        const HKL layout = GetKeyboardLayout(GetWindowThreadProcessId(GetForegroundWindow(), nullptr));
        const SHORT scan = VkKeyScanExW(key.ch, layout);
        if (scan == -1)
        {
            continue;
        }
        if (HIBYTE(scan) & 1)
        {
            add(VK_LSHIFT);
        }
        add(LOBYTE(scan));
    }
    return result;
}

bool sendKey(WORD vk, bool down)
{
    INPUT input{};
    if (vk == VK_LBUTTON || vk == VK_RBUTTON || vk == VK_MBUTTON)
    {
        input.type = INPUT_MOUSE;
        if (vk == VK_MBUTTON)
        {
            input.mi.dwFlags = down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP;
        }
        // SendInputは物理的なボタンを指すため、Windowsの設定で左右を入れ替えている場合は逆を送る
        else if ((vk == VK_LBUTTON) != (GetSystemMetrics(SM_SWAPBUTTON) != 0))
        {
            input.mi.dwFlags = down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP;
        }
        else
        {
            input.mi.dwFlags = down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP;
        }
        return SendInput(1, &input, sizeof(input)) == 1;
    }
    input.type = INPUT_KEYBOARD;
    input.ki.wVk = vk;
    const UINT scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    const bool isMediaKey = vk >= VK_BROWSER_BACK && vk <= VK_LAUNCH_APP2;
    if (scan != 0 && !isMediaKey && vk != VK_PAUSE && vk != VK_SNAPSHOT)
    {
        input.ki.wVk = 0;
        input.ki.wScan = static_cast<WORD>(scan);
        input.ki.dwFlags = KEYEVENTF_SCANCODE;
    }
    if (isExtendedKey(vk))
    {
        input.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
    }
    if (!down)
    {
        input.ki.dwFlags |= KEYEVENTF_KEYUP;
    }
    return SendInput(1, &input, sizeof(input)) == 1;
}

std::wstring keyName(WORD vk)
{
    for (const NamedKey& named : NAMED_KEYS)
    {
        if (named.vk == vk)
        {
            return named.name;
        }
    }
    if ((vk >= L'0' && vk <= L'9') || (vk >= L'A' && vk <= L'Z'))
    {
        return std::wstring(1, static_cast<wchar_t>(vk));
    }
    if (vk >= VK_F1 && vk <= VK_F24)
    {
        return L"F" + std::to_wstring(vk - VK_F1 + 1);
    }
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9)
    {
        return L"Num" + std::to_wstring(vk - VK_NUMPAD0);
    }
    if (vk == VK_LBUTTON || vk == VK_RBUTTON || vk == VK_MBUTTON)
    {
        return vk == VK_LBUTTON ? L"LeftClick" : vk == VK_RBUTTON ? L"RightClick" : L"MiddleClick";
    }
    return L"VK" + std::to_wstring(vk);
}
