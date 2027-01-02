#include "Layout.h"
#include "AppSwitcher.h"
#include "FullKeyboard.h"
#include "ImageLoader.h"
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#include <algorithm>
#include <stdexcept>

using winrt::Windows::Data::Json::JsonArray;
using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValue;

namespace
{
    constexpr int MAX_CELLS = 40;

    void put(JsonObject& object, const wchar_t* name, const winrt::hstring& value)
    {
        object.SetNamedValue(name, JsonValue::CreateStringValue(value));
    }

    void put(JsonObject& object, const wchar_t* name, int value)
    {
        object.SetNamedValue(name, JsonValue::CreateNumberValue(value));
    }

    int getInteger(const JsonObject& object, const wchar_t* name, int minimum, int maximum)
    {
        const double value = object.GetNamedNumber(name);
        if (value < minimum || value > maximum || value != static_cast<int>(value))
        {
            throw std::runtime_error(winrt::to_string(name) + " の値が範囲外です");
        }
        return static_cast<int>(value);
    }

    std::vector<KeyStroke> readKeys(const JsonObject& source, const wchar_t* name)
    {
        const winrt::hstring text = source.GetNamedString(name, L"");
        std::vector<KeyStroke> keys;
        if (!text.empty() && !parseKeys(text, keys))
        {
            throw std::runtime_error("キーの指定が正しくありません: " + winrt::to_string(text));
        }
        return keys;
    }

    Binding readBinding(const JsonObject& source)
    {
        Binding binding;
        binding.keys = readKeys(source, L"keys");
        const winrt::hstring mode = source.GetNamedString(L"long", L"none");
        if (mode == L"repeat")
        {
            binding.longPress = LongPress::Repeat;
        }
        else if (mode == L"alternate")
        {
            binding.longPress = LongPress::Alternate;
            binding.alternate = readKeys(source, L"alternate");
        }
        else if (mode != L"none")
        {
            throw std::runtime_error("長押しの指定が正しくありません: " + winrt::to_string(mode));
        }
        return binding;
    }

    // マウスボタンの仮想キー。クリックの種類でなければ0
    WORD clickButton(std::wstring_view kind)
    {
        return kind == L"leftClick" ? VK_LBUTTON : kind == L"rightClick" ? VK_RBUTTON : kind == L"middleClick" ? VK_MBUTTON : 0;
    }

    int addImage(Layout& layout, const winrt::hstring& source, bool isIcon)
    {
        auto& images = layout.images;
        const auto found = std::find_if(images.begin(), images.end(), [&](const ImageRequest& item)
        {
            return item.isIcon == isIcon && item.source == source;
        });
        const int index = static_cast<int>(found - images.begin());
        if (found == images.end())
        {
            images.push_back({ std::wstring(source), isIcon });
        }
        return index;
    }

    JsonObject makeFace(const JsonObject& source, const std::string& id, Layout& layout, const std::filesystem::path& imageFolder)
    {
        JsonObject face;
        put(face, L"id", winrt::to_hstring(id));
        put(face, L"label", source.GetNamedString(L"label", L""));
        put(face, L"color", source.GetNamedString(L"color", L"#2b2b2e"));
        // 画像の指定がないボタンには、アプリや機能のアイコンを出す。キーを送るボタンは文字だけにする
        const winrt::hstring kind = source.GetNamedString(L"kind", L"");
        const bool canShowIcon = !kind.empty() && kind != L"key" && kind != L"modifier";
        const winrt::hstring image = source.GetNamedString(L"image", L"");
        const bool isIcon = image.empty() && canShowIcon && source.GetNamedBoolean(L"icon", true);
        if (!image.empty() || isIcon)
        {
            put(face, L"image", addImage(layout, isIcon ? winrt::hstring(iconSource(std::wstring(kind), std::wstring(source.GetNamedString(L"target", L"")))) : image, isIcon));
            face.SetNamedValue(L"icon", JsonValue::CreateBooleanValue(isIcon || (!imageFolder.empty() && isCutoutImage(imageFolder / std::wstring_view(image)))));
            face.SetNamedValue(L"showLabel", JsonValue::CreateBooleanValue(source.GetNamedBoolean(L"showLabel", isIcon)));
        }
        return face;
    }

    JsonArray readButtons(const JsonArray& source, const std::string& prefix, Layout& layout, const std::filesystem::path& imageFolder)
    {
        JsonArray view;
        int number = 0;
        for (const auto& value : source)
        {
            const JsonObject item = value.GetObject();
            const std::string id = prefix + std::to_string(number++);
            const winrt::hstring kind = item.GetNamedString(L"kind");
            JsonObject cell;
            if (kind == L"pair")
            {
                const int pairIndex = static_cast<int>(layout.pairClicks.size());
                layout.pairClicks.push_back(readBinding(item.GetNamedObject(L"click")));
                const bool reversed = item.GetNamedBoolean(L"reversed", false);
                JsonArray parts;
                for (const bool isUp : { !reversed, reversed })
                {
                    const JsonObject part = item.GetNamedObject(isUp ? L"up" : L"down");
                    const std::string partId = id + (isUp ? "u" : "d");
                    Button button;
                    button.binding = readBinding(part);
                    button.pairIndex = pairIndex;
                    layout.buttons[partId] = std::move(button);
                    parts.Append(makeFace(part, partId, layout, imageFolder));
                }
                cell.SetNamedValue(L"parts", parts);
                cell.SetNamedValue(L"vertical", JsonValue::CreateBooleanValue(item.GetNamedBoolean(L"vertical", false)));
            }
            else
            {
                Button button;
                cell = makeFace(item, id, layout, imageFolder);
                if (kind == L"key")
                {
                    button.binding = readBinding(item);
                }
                else if (const WORD vk = clickButton(kind); vk != 0)
                {
                    // キーと同じく、指を離すまで押し続ける
                    button.binding.keys.push_back({ vk });
                }
                else if (kind == L"modifier")
                {
                    button.kind = ButtonKind::Modifier;
                    button.binding.keys = readKeys(item, L"keys");
                    if (button.binding.keys.size() != 1 || button.binding.keys[0].vk == 0)
                    {
                        throw std::runtime_error("修飾キーには名前付きのキーを1つだけ指定してください");
                    }
                    put(cell, L"mod", winrt::hstring(keyName(button.binding.keys[0].vk)));
                }
                else if (kind == L"launch" || kind == L"page")
                {
                    button.kind = kind == L"page" ? ButtonKind::Page : ButtonKind::Launch;
                    button.target = item.GetNamedString(L"target", L"");
                    button.process = item.GetNamedString(L"process", L"");
                }
                else if (kind == L"url")
                {
                    button.kind = ButtonKind::Launch;
                    button.target = normalizeUrl(std::wstring(item.GetNamedString(L"target", L"")));
                }
                else if (kind == L"script")
                {
                    button.kind = ButtonKind::Script;
                    button.target = item.GetNamedString(L"target", L"");
                    button.arguments = item.GetNamedString(L"arguments", L"");
                    const winrt::hstring window = item.GetNamedString(L"window", SCRIPT_WINDOW_NAMES[0]);
                    const auto found = std::find(std::begin(SCRIPT_WINDOW_NAMES), std::end(SCRIPT_WINDOW_NAMES), window);
                    if (found == std::end(SCRIPT_WINDOW_NAMES))
                    {
                        throw std::runtime_error("画面の出し方の指定が正しくありません: " + winrt::to_string(window));
                    }
                    button.scriptWindow = static_cast<ScriptWindow>(found - std::begin(SCRIPT_WINDOW_NAMES));
                }
                else if (kind == L"screenOff")
                {
                    button.kind = ButtonKind::ScreenOff;
                    cell.SetNamedValue(L"off", JsonValue::CreateBooleanValue(true));
                }
                else if (kind == L"sleep")
                {
                    button.kind = ButtonKind::Sleep;
                    cell.SetNamedValue(L"sleep", JsonValue::CreateBooleanValue(true));
                }
                else if (kind == L"keyboard")
                {
                    button.kind = ButtonKind::Keyboard;
                    cell.SetNamedValue(L"openKeyboard", JsonValue::CreateBooleanValue(true));
                }
                else
                {
                    throw std::runtime_error("種類の指定が正しくありません: " + winrt::to_string(kind));
                }
                layout.buttons[id] = std::move(button);
            }
            put(cell, L"x", getInteger(item, L"x", 0, MAX_CELLS));
            put(cell, L"y", getInteger(item, L"y", 0, MAX_CELLS));
            put(cell, L"w", getInteger(item, L"w", 1, MAX_CELLS));
            put(cell, L"h", getInteger(item, L"h", 1, MAX_CELLS));
            view.Append(cell);
        }
        return view;
    }
}

std::wstring iconSource(const std::wstring& kind, const std::wstring& target)
{
    return kind == L"launch" ? target : kind == L"url" ? BROWSER : BUILT_IN_ICON + kind;
}

Layout parseLayout(const std::string& json, const std::filesystem::path& imageFolder)
{
    try
    {
        const JsonObject root = JsonObject::Parse(winrt::to_hstring(json));
        Layout layout;
        JsonObject view;
        put(view, L"t", L"layout");
        put(view, L"cell", getInteger(root, L"cell", 32, 512));
        put(view, L"columns", getInteger(root, L"columns", 1, MAX_CELLS));
        put(view, L"rows", getInteger(root, L"rows", 1, MAX_CELLS));
        view.SetNamedValue(L"fixedRow", JsonValue::CreateBooleanValue(root.GetNamedBoolean(L"fixedRow", true)));
        view.SetNamedValue(L"fixed", readButtons(root.GetNamedArray(L"fixed"), "f", layout, imageFolder));
        put(view, L"dimMinutes", root.HasKey(L"dimMinutes") ? getInteger(root, L"dimMinutes", 0, 1440) : DEFAULT_DIM_MINUTES);
        put(view, L"offMinutes", root.HasKey(L"offMinutes") ? getInteger(root, L"offMinutes", 0, 1440) : DEFAULT_OFF_MINUTES);
        put(view, L"sleepMinutes", root.HasKey(L"sleepMinutes") ? getInteger(root, L"sleepMinutes", 0, 1440) : DEFAULT_SLEEP_MINUTES);
        put(view, L"vibration", root.HasKey(L"vibration") ? getInteger(root, L"vibration", 0, 3) : DEFAULT_VIBRATION);
        put(view, L"sound", root.HasKey(L"sound") ? getInteger(root, L"sound", 0, 3) : DEFAULT_SOUND);
        layout.isAutoPage = root.GetNamedBoolean(L"autoPage", true);
        layout.isLatchEnabled = root.GetNamedBoolean(L"modifierLatch", true);
        JsonArray pages;
        for (const auto& value : root.GetNamedArray(L"pages"))
        {
            const JsonObject page = value.GetObject();
            const std::string prefix = "p" + std::to_string(layout.pageNames.size()) + "b";
            const winrt::hstring name = page.GetNamedString(L"name");
            layout.pageNames.emplace_back(name);
            layout.pageApps.emplace_back(page.GetNamedString(L"app", L""));
            JsonObject pageView;
            put(pageView, L"name", name);
            pageView.SetNamedValue(L"buttons", readButtons(page.GetNamedArray(L"buttons"), prefix, layout, imageFolder));
            pages.Append(pageView);
        }
        if (layout.pageNames.empty())
        {
            throw std::runtime_error("ページがありません");
        }
        view.SetNamedValue(L"pages", pages);
        view.SetNamedValue(L"keyboard", makeFullKeyboard(layout));
        layout.viewMessage = winrt::to_string(view.Stringify());
        return layout;
    }
    catch (const winrt::hresult_error& error)
    {
        throw std::runtime_error("JSONの形式が正しくありません: " + winrt::to_string(error.message()));
    }
}
