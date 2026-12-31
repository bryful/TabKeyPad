#include "FullKeyboard.h"
#include <winrt/Windows.Foundation.Collections.h>
#include <string>
#include <vector>

using winrt::Windows::Data::Json::JsonArray;
using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValue;

namespace
{
    // 寸法は、標準のキー1個の幅を100とした割合。タブレットの画面いっぱいに伸ばして表示する
    constexpr int WIDTH = 1500;
    constexpr int HEIGHT = 800;
    constexpr int TOP_HEIGHT = 96;
    constexpr int ROW_TOP = 108;
    constexpr int ROW_HEIGHT = 138;
    constexpr int ENTER_NOTCH = 25; // Enterの下段が上段より狭い分

    constexpr const wchar_t* NORMAL = L"#2b2b2e";
    constexpr const wchar_t* SPECIAL = L"#43434a";
    constexpr const wchar_t* BACK = L"#24507d";

    constexpr WORD VK_HANKAKU = 0xf3;
    constexpr WORD VK_HIRAGANA = 0xf2;

    struct Key
    {
        const wchar_t* label; // 空白で改行
        WORD vk;              // 0は、前の画面へ戻るボタン
        int width = 100;
        const wchar_t* color = SPECIAL;
        bool isRepeated = false;
        const wchar_t* shifted = nullptr; // Shiftを押したときの文字
    };

    Key character(const wchar_t* label, WORD vk, const wchar_t* shifted = nullptr)
    {
        return { label, vk, 100, NORMAL, true, shifted };
    }

    std::vector<Key> functionRow()
    {
        static constexpr const wchar_t* LABELS[] = { L"F1", L"F2", L"F3", L"F4", L"F5", L"F6", L"F7", L"F8", L"F9", L"F10", L"F11", L"F12" };
        std::vector<Key> row{ { L"戻る", 0, 160, BACK }, { L"Esc", VK_ESCAPE, 120, NORMAL } };
        for (int i = 0; i < 12; ++i)
        {
            row.push_back({ LABELS[i], static_cast<WORD>(VK_F1 + i), 93, NORMAL });
        }
        row.push_back({ L"Del", VK_DELETE, 104, NORMAL, true });
        return row;
    }

    std::vector<std::vector<Key>> mainRows()
    {
        return
        {
            {
                { L"半角/ 全角", VK_HANKAKU }, character(L"1", L'1', L"!"), character(L"2", L'2', L"\""), character(L"3", L'3', L"#"),
                character(L"4", L'4', L"$"), character(L"5", L'5', L"%"), character(L"6", L'6', L"&"), character(L"7", L'7', L"'"),
                character(L"8", L'8', L"("), character(L"9", L'9', L")"), character(L"0", L'0'), character(L"-", VK_OEM_MINUS, L"="),
                character(L"^", VK_OEM_7, L"~"), character(L"¥", VK_OEM_5, L"|"), { L"⌫", VK_BACK, 100, SPECIAL, true }
            },
            {
                { L"Tab", VK_TAB, 150 }, character(L"q", L'Q', L"Q"), character(L"w", L'W', L"W"), character(L"e", L'E', L"E"),
                character(L"r", L'R', L"R"), character(L"t", L'T', L"T"), character(L"y", L'Y', L"Y"), character(L"u", L'U', L"U"),
                character(L"i", L'I', L"I"), character(L"o", L'O', L"O"), character(L"p", L'P', L"P"), character(L"@", VK_OEM_3, L"`"),
                character(L"[", VK_OEM_4, L"{"), { L"Enter", VK_RETURN, 150, SPECIAL, true }
            },
            {
                { L"Caps", VK_CAPITAL, 175 }, character(L"a", L'A', L"A"), character(L"s", L'S', L"S"), character(L"d", L'D', L"D"),
                character(L"f", L'F', L"F"), character(L"g", L'G', L"G"), character(L"h", L'H', L"H"), character(L"j", L'J', L"J"),
                character(L"k", L'K', L"K"), character(L"l", L'L', L"L"), character(L";", VK_OEM_PLUS, L"+"), character(L":", VK_OEM_1, L"*"),
                character(L"]", VK_OEM_6, L"}")
            },
            {
                { L"Shift", VK_LSHIFT, 200 }, character(L"z", L'Z', L"Z"), character(L"x", L'X', L"X"), character(L"c", L'C', L"C"),
                character(L"v", L'V', L"V"), character(L"b", L'B', L"B"), character(L"n", L'N', L"N"), character(L"m", L'M', L"M"),
                character(L",", VK_OEM_COMMA, L"<"), character(L".", VK_OEM_PERIOD, L">"), character(L"/", VK_OEM_2, L"?"),
                character(L"＼", VK_OEM_102, L"＿"), { L"↑", VK_UP, 100, SPECIAL, true }, { L"Shift", VK_LSHIFT }
            },
            {
                { L"Ctrl", VK_LCONTROL, 125 }, { L"Win", VK_LWIN }, { L"Alt", VK_LMENU, 125 }, { L"無変換", VK_NONCONVERT, 125 },
                { L"Space", VK_SPACE, 400, SPECIAL, true }, { L"変換", VK_CONVERT, 125 }, { L"かな", VK_HIRAGANA }, { L"Ctrl", VK_LCONTROL },
                { L"←", VK_LEFT, 100, SPECIAL, true }, { L"↓", VK_DOWN, 100, SPECIAL, true }, { L"→", VK_RIGHT, 100, SPECIAL, true }
            }
        };
    }

    bool isModifier(WORD vk)
    {
        return vk == VK_LSHIFT || vk == VK_LCONTROL || vk == VK_LMENU || vk == VK_LWIN;
    }
}

JsonObject makeFullKeyboard(Layout& layout)
{
    const auto setText = [](const JsonObject& object, const wchar_t* name, const winrt::hstring& value)
    {
        object.SetNamedValue(name, JsonValue::CreateStringValue(value));
    };
    const auto setNumber = [](const JsonObject& object, const wchar_t* name, int value)
    {
        object.SetNamedValue(name, JsonValue::CreateNumberValue(value));
    };
    JsonArray cells;
    const auto addRow = [&](const std::vector<Key>& row, int y, int height)
    {
        int x = 0;
        for (const Key& key : row)
        {
            const std::string id = "k" + std::to_string(cells.Size());
            const bool isEnter = key.vk == VK_RETURN;
            JsonObject cell;
            setText(cell, L"id", winrt::to_hstring(id));
            setText(cell, L"label", key.label);
            setText(cell, L"color", key.color);
            setNumber(cell, L"x", x);
            setNumber(cell, L"y", y);
            setNumber(cell, L"w", key.width);
            setNumber(cell, L"h", isEnter ? height * 2 : height);
            if (isEnter)
            {
                setNumber(cell, L"notch", ENTER_NOTCH);
            }
            if (key.shifted != nullptr)
            {
                setText(cell, L"shift", key.shifted);
            }
            if (key.vk == 0)
            {
                cell.SetNamedValue(L"back", JsonValue::CreateBooleanValue(true));
            }
            else
            {
                Button button;
                button.binding.keys = { { key.vk } };
                button.binding.longPress = key.isRepeated ? LongPress::Repeat : LongPress::None;
                if (isModifier(key.vk))
                {
                    button.kind = ButtonKind::Modifier;
                    setText(cell, L"mod", winrt::hstring(keyName(key.vk)));
                }
                layout.buttons[id] = std::move(button);
            }
            cells.Append(cell);
            x += key.width;
        }
    };
    addRow(functionRow(), 0, TOP_HEIGHT);
    int y = ROW_TOP;
    for (const auto& row : mainRows())
    {
        addRow(row, y, ROW_HEIGHT);
        y += ROW_HEIGHT;
    }
    JsonObject keyboard;
    setNumber(keyboard, L"w", WIDTH);
    setNumber(keyboard, L"h", HEIGHT);
    keyboard.SetNamedValue(L"keys", cells);
    return keyboard;
}
