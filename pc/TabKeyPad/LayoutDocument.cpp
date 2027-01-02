#include "LayoutDocument.h"
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#include <algorithm>
#include <stdexcept>

using winrt::Windows::Data::Json::JsonArray;
using winrt::Windows::Data::Json::JsonObject;
using winrt::Windows::Data::Json::JsonValue;

namespace
{
    constexpr const wchar_t* KIND_NAMES[] = { L"key", L"modifier", L"launch", L"page", L"pair", L"screenOff", L"url", L"script", L"keyboard", L"sleep", L"leftClick", L"rightClick", L"middleClick" };
    constexpr const wchar_t* LONG_NAMES[] = { L"none", L"repeat", L"alternate" };

    EditAction readAction(const JsonObject& source)
    {
        EditAction action;
        action.keys = source.GetNamedString(L"keys", L"");
        const winrt::hstring mode = source.GetNamedString(L"long", L"none");
        for (int i = 0; i < 3; ++i)
        {
            if (mode == LONG_NAMES[i])
            {
                action.longPress = static_cast<LongPress>(i);
            }
        }
        action.alternate = source.GetNamedString(L"alternate", L"");
        return action;
    }

    EditPart readPart(const JsonObject& source, bool isLabelShownByDefault)
    {
        EditPart part;
        part.label = source.GetNamedString(L"label", L"");
        part.color = source.GetNamedString(L"color", L"#2b2b2e");
        part.image = source.GetNamedString(L"image", L"");
        part.isLabelShown = source.GetNamedBoolean(L"showLabel", isLabelShownByDefault);
        part.action = readAction(source);
        return part;
    }

    std::vector<EditItem> readItems(const JsonArray& source, int& id)
    {
        std::vector<EditItem> items;
        for (const auto& value : source)
        {
            const JsonObject object = value.GetObject();
            EditItem item;
            item.id = ++id;
            item.x = static_cast<int>(object.GetNamedNumber(L"x"));
            item.y = static_cast<int>(object.GetNamedNumber(L"y"));
            item.w = static_cast<int>(object.GetNamedNumber(L"w"));
            item.h = static_cast<int>(object.GetNamedNumber(L"h"));
            const winrt::hstring kind = object.GetNamedString(L"kind");
            item.kind = static_cast<ItemKind>(std::find(std::begin(KIND_NAMES), std::end(KIND_NAMES), kind) - std::begin(KIND_NAMES));
            item.target = object.GetNamedString(L"target", L"");
            item.process = object.GetNamedString(L"process", L"");
            item.arguments = object.GetNamedString(L"arguments", L"");
            const winrt::hstring window = object.GetNamedString(L"window", SCRIPT_WINDOW_NAMES[0]);
            item.scriptWindow = static_cast<ScriptWindow>(std::find(std::begin(SCRIPT_WINDOW_NAMES), std::end(SCRIPT_WINDOW_NAMES), window) - std::begin(SCRIPT_WINDOW_NAMES));
            item.isIconShown = object.GetNamedBoolean(L"icon", true);
            const bool isIcon = canShowIcon(item.kind) && item.isIconShown && object.GetNamedString(L"image", L"").empty();
            item.main = readPart(object, isIcon);
            if (item.kind == ItemKind::Pair)
            {
                item.up = readPart(object.GetNamedObject(L"up"), false);
                item.down = readPart(object.GetNamedObject(L"down"), false);
                item.click = readAction(object.GetNamedObject(L"click"));
                item.isVertical = object.GetNamedBoolean(L"vertical", false);
                item.isReversed = object.GetNamedBoolean(L"reversed", false);
            }
            items.push_back(std::move(item));
        }
        return items;
    }

    std::wstring quote(const std::wstring& text)
    {
        return std::wstring(JsonValue::CreateStringValue(text).Stringify());
    }

    std::wstring toText(bool value)
    {
        return value ? L"true" : L"false";
    }

    std::wstring writeAction(const EditAction& action)
    {
        std::wstring text = L"\"keys\": " + quote(action.keys) + L", \"long\": \"" + LONG_NAMES[static_cast<int>(action.longPress)] + L"\"";
        if (action.longPress == LongPress::Alternate)
        {
            text += L", \"alternate\": " + quote(action.alternate);
        }
        return text;
    }

    std::wstring writeFace(const EditPart& part, bool isIcon)
    {
        std::wstring text = L"\"label\": " + quote(part.label) + L", \"color\": " + quote(part.color);
        if (!part.image.empty())
        {
            text += L", \"image\": " + quote(part.image);
        }
        if (part.isLabelShown != isIcon && (isIcon || !part.image.empty()))
        {
            text += L", \"showLabel\": " + toText(part.isLabelShown);
        }
        return text;
    }

    std::wstring writeItem(const EditItem& item)
    {
        std::wstring text = L"{\"x\": " + std::to_wstring(item.x) + L", \"y\": " + std::to_wstring(item.y)
            + L", \"w\": " + std::to_wstring(item.w) + L", \"h\": " + std::to_wstring(item.h)
            + L", \"kind\": \"" + KIND_NAMES[static_cast<int>(item.kind)] + L"\", ";
        if (item.kind == ItemKind::Pair)
        {
            return text + L"\"vertical\": " + toText(item.isVertical) + L", \"reversed\": " + toText(item.isReversed)
                + L", \"up\": {" + writeFace(item.up, false) + L", " + writeAction(item.up.action)
                + L"}, \"down\": {" + writeFace(item.down, false) + L", " + writeAction(item.down.action)
                + L"}, \"click\": {" + writeAction(item.click) + L"}}";
        }
        const bool isLaunch = item.kind == ItemKind::Launch;
        text += writeFace(item.main, canShowIcon(item.kind) && item.isIconShown && item.main.image.empty());
        if (item.kind == ItemKind::Key)
        {
            text += L", " + writeAction(item.main.action);
        }
        else if (item.kind == ItemKind::Modifier)
        {
            text += L", \"keys\": " + quote(item.main.action.keys);
        }
        else if (item.kind != ItemKind::ScreenOff && item.kind != ItemKind::Keyboard && item.kind != ItemKind::Sleep && !isClick(item.kind))
        {
            text += L", \"target\": " + quote(item.target);
        }
        if (isLaunch && !item.process.empty())
        {
            text += L", \"process\": " + quote(item.process);
        }
        if (item.kind == ItemKind::Script)
        {
            text += L", \"arguments\": " + quote(item.arguments) + L", \"window\": \"" + SCRIPT_WINDOW_NAMES[static_cast<int>(item.scriptWindow)] + L"\"";
        }
        if (canShowIcon(item.kind) && !item.isIconShown)
        {
            text += L", \"icon\": false";
        }
        return text + L"}";
    }

    std::wstring writeItems(const std::vector<EditItem>& items, const wchar_t* indent)
    {
        std::wstring text;
        for (const EditItem& item : items)
        {
            text += (text.empty() ? L"\n" : L",\n") + std::wstring(indent) + writeItem(item);
        }
        return text;
    }
}

std::wstring iconSource(const EditItem& item)
{
    return iconSource(KIND_NAMES[static_cast<int>(item.kind)], item.target);
}

LayoutDocument LayoutDocument::load(const std::string& json)
{
    parseLayout(json); // 形式の誤りはここで例外になる
    const JsonObject root = JsonObject::Parse(winrt::to_hstring(json));
    LayoutDocument document;
    document.cell = static_cast<int>(root.GetNamedNumber(L"cell"));
    document.columns = static_cast<int>(root.GetNamedNumber(L"columns"));
    document.rows = static_cast<int>(root.GetNamedNumber(L"rows"));
    document.hasFixedRow = root.GetNamedBoolean(L"fixedRow", true);
    document.isAutoPage = root.GetNamedBoolean(L"autoPage", true);
    document.isLatchEnabled = root.GetNamedBoolean(L"modifierLatch", true);
    document.dimMinutes = static_cast<int>(root.GetNamedNumber(L"dimMinutes", DEFAULT_DIM_MINUTES));
    document.offMinutes = static_cast<int>(root.GetNamedNumber(L"offMinutes", DEFAULT_OFF_MINUTES));
    document.sleepMinutes = static_cast<int>(root.GetNamedNumber(L"sleepMinutes", DEFAULT_SLEEP_MINUTES));
    document.vibration = static_cast<int>(root.GetNamedNumber(L"vibration", DEFAULT_VIBRATION));
    document.sound = static_cast<int>(root.GetNamedNumber(L"sound", DEFAULT_SOUND));
    int id = 0;
    document.fixed = readItems(root.GetNamedArray(L"fixed"), id);
    for (const auto& value : root.GetNamedArray(L"pages"))
    {
        const JsonObject page = value.GetObject();
        document.pages.push_back({ std::wstring(page.GetNamedString(L"name")), std::wstring(page.GetNamedString(L"app", L"")), readItems(page.GetNamedArray(L"buttons"), id) });
    }
    return document;
}

std::vector<std::wstring> LayoutDocument::usedImages() const
{
    std::vector<std::wstring> names;
    const auto collect = [&names](const std::vector<EditItem>& items)
    {
        for (const EditItem& item : items)
        {
            const bool isPair = item.kind == ItemKind::Pair;
            for (const EditPart* part : { isPair ? &item.up : &item.main, isPair ? &item.down : &item.main })
            {
                if (!part->image.empty())
                {
                    names.push_back(part->image);
                }
            }
        }
    };
    collect(fixed);
    for (const EditPage& page : pages)
    {
        collect(page.items);
    }
    return names;
}

std::string LayoutDocument::toJson() const
{
    std::wstring text = L"{\n  \"version\": 1,\n  \"cell\": " + std::to_wstring(cell) + L",\n  \"columns\": " + std::to_wstring(columns)
        + L",\n  \"rows\": " + std::to_wstring(rows) + L",\n  \"fixedRow\": " + toText(hasFixedRow) + L",\n  \"autoPage\": " + toText(isAutoPage)
        + L",\n  \"modifierLatch\": " + toText(isLatchEnabled)
        + L",\n  \"dimMinutes\": " + std::to_wstring(dimMinutes) + L",\n  \"offMinutes\": " + std::to_wstring(offMinutes)
        + L",\n  \"sleepMinutes\": " + std::to_wstring(sleepMinutes)
        + L",\n  \"vibration\": " + std::to_wstring(vibration) + L",\n  \"sound\": " + std::to_wstring(sound) + L",\n  \"fixed\": [" + writeItems(fixed, L"    ") + L"\n  ],\n  \"pages\": [";
    bool isFirst = true;
    for (const EditPage& page : pages)
    {
        text += (isFirst ? L"\n" : L",\n") + std::wstring(L"    {\n      \"name\": ") + quote(page.name) + L",\n      \"app\": " + quote(page.app)
            + L",\n      \"buttons\": [" + writeItems(page.items, L"        ") + L"\n      ]\n    }";
        isFirst = false;
    }
    return winrt::to_string(text + L"\n  ]\n}\n");
}

std::vector<EditItem*> LayoutDocument::visibleItems(int page)
{
    std::vector<EditItem*> items;
    if (hasFixedRow)
    {
        for (EditItem& item : fixed)
        {
            items.push_back(&item);
        }
    }
    for (EditItem& item : pages[page].items)
    {
        if (!hasFixedRow || item.y > 0)
        {
            items.push_back(&item);
        }
    }
    return items;
}

int LayoutDocument::hiddenCount(int page) const
{
    const auto& items = pages[page].items;
    return hasFixedRow ? static_cast<int>(std::count_if(items.begin(), items.end(), [](const EditItem& item) { return item.y == 0; })) : 0;
}

EditItem* LayoutDocument::find(int page, int id)
{
    for (EditItem* item : visibleItems(page))
    {
        if (item->id == id)
        {
            return item;
        }
    }
    return nullptr;
}

EditItem* LayoutDocument::itemAt(int page, int x, int y)
{
    for (EditItem* item : visibleItems(page))
    {
        if (x >= item->x && x < item->x + item->w && y >= item->y && y < item->y + item->h)
        {
            return item;
        }
    }
    return nullptr;
}

bool LayoutDocument::canPlace(int page, int id, int x, int y, int w, int h)
{
    // 固定列は1段だけなので、下の段にまたがるものは置けない
    if (x < 0 || y < 0 || x + w > columns || y + h > rows || (hasFixedRow && y == 0 && h > 1))
    {
        return false;
    }
    const auto items = visibleItems(page);
    return std::none_of(items.begin(), items.end(), [=](const EditItem* item)
    {
        return item->id != id && x < item->x + item->w && x + w > item->x && y < item->y + item->h && y + h > item->y;
    });
}

int LayoutDocument::add(int page, int x, int y)
{
    if (!canPlace(page, 0, x, y, 1, 1))
    {
        return 0;
    }
    EditItem item;
    item.id = nextId();
    item.x = x;
    item.y = y;
    item.main.label = L"新規";
    item.main.action = { L"A", LongPress::Repeat, L"" };
    (hasFixedRow && y == 0 ? fixed : pages[page].items).push_back(item);
    return item.id;
}

int LayoutDocument::paste(int page, const EditItem& source)
{
    EditItem item = source;
    item.id = nextId();
    const auto put = [&](int x, int y)
    {
        if (!canPlace(page, 0, x, y, item.w, item.h))
        {
            return false;
        }
        item.x = x;
        item.y = y;
        (hasFixedRow && y == 0 ? fixed : pages[page].items).push_back(item);
        return true;
    };
    if (put(source.x, source.y))
    {
        return item.id;
    }
    for (int y = hasFixedRow ? 1 : 0; y < rows; ++y)
    {
        for (int x = 0; x < columns; ++x)
        {
            if (put(x, y))
            {
                return item.id;
            }
        }
    }
    return 0;
}

bool LayoutDocument::move(int page, int id, int x, int y)
{
    EditItem* const item = find(page, id);
    if (item == nullptr)
    {
        return false;
    }
    EditItem* const other = itemAt(page, x, y);
    if (other != nullptr && other != item && other->x == x && other->y == y && other->w == item->w && other->h == item->h)
    {
        // 同じ大きさのボタンの上に落としたら入れ替える
        const int otherId = other->id;
        const int oldX = item->x;
        const int oldY = item->y;
        place(page, id, x, y);
        place(page, otherId, oldX, oldY);
        return true;
    }
    if (!canPlace(page, id, x, y, item->w, item->h))
    {
        return false;
    }
    place(page, id, x, y);
    return true;
}

bool LayoutDocument::resize(int page, int id, int w, int h)
{
    EditItem* const item = find(page, id);
    if (item == nullptr)
    {
        return false;
    }
    // 端では画面内に収まる位置へ寄せる
    const int x = std::max(0, std::min(item->x, columns - w));
    const int y = std::max(0, std::min(item->y, rows - h));
    if (!canPlace(page, id, x, y, w, h))
    {
        return false;
    }
    item->w = w;
    item->h = h;
    place(page, id, x, y);
    return true;
}

bool LayoutDocument::setKind(int page, int id, ItemKind kind)
{
    EditItem* item = find(page, id);
    if (item == nullptr || item->kind == kind)
    {
        return false;
    }
    if (kind == ItemKind::Pair)
    {
        const bool isVertical = resize(page, id, 1, 2);
        if (!isVertical && !resize(page, id, 2, 1))
        {
            return false;
        }
        item = find(page, id);
        item->isVertical = isVertical;
        if (item->up.label.empty() && item->down.label.empty())
        {
            item->up.label = L"UP";
            item->up.action = { L"Up", LongPress::Repeat, L"" };
            item->down.label = L"DOWN";
            item->down.action = { L"Down", LongPress::Repeat, L"" };
        }
    }
    else
    {
        if (item->kind == ItemKind::Pair)
        {
            resize(page, id, 1, 1);
            item = find(page, id);
        }
        if (item->main.label.empty())
        {
            item->main.label = L"新規";
        }
        const std::wstring& text = item->main.action.keys;
        if (kind == ItemKind::Key && text.empty())
        {
            item->main.action = { L"A", LongPress::Repeat, L"" };
        }
        else if (kind == ItemKind::Modifier && text != L"Shift" && text != L"Ctrl" && text != L"Alt" && text != L"Win")
        {
            item->main.action.keys = L"Shift";
        }
        if (kind == ItemKind::Launch || kind == ItemKind::Page)
        {
            item->target = kind == ItemKind::Page ? pages[0].name : L"";
            item->process.clear();
        }
        if (kind == ItemKind::Script)
        {
            item->target.clear();
            item->process.clear();
        }
        if (kind == ItemKind::Url)
        {
            // アプリとして登録済みのURLは引き継ぐ
            if (item->kind != ItemKind::Launch || !(item->target.starts_with(L"https://") || item->target.starts_with(L"http://")))
            {
                item->target.clear();
            }
            item->process.clear();
        }
        if (kind == ItemKind::ScreenOff && item->main.label == L"新規")
        {
            item->main.label = L"画面を 消す";
        }
        if (kind == ItemKind::Keyboard && item->main.label == L"新規")
        {
            item->main.label = L"キーボード";
        }
        if (kind == ItemKind::Sleep && item->main.label == L"新規")
        {
            item->main.label = L"スリープ";
        }
        if (isClick(kind))
        {
            // 左・右・中を選び直したときは、自動で付けた名前も合わせる
            constexpr const wchar_t* LABELS[] = { L"左 クリック", L"右 クリック", L"中 クリック" };
            if (item->main.label == L"新規" || std::find(std::begin(LABELS), std::end(LABELS), item->main.label) != std::end(LABELS))
            {
                item->main.label = LABELS[static_cast<int>(kind) - static_cast<int>(ItemKind::LeftClick)];
            }
        }
        item->main.isLabelShown = canShowIcon(kind) && item->main.image.empty();
    }
    item->kind = kind;
    return true;
}

void LayoutDocument::remove(int page, int id)
{
    const auto isTarget = [id](const EditItem& item) { return item.id == id; };
    std::erase_if(fixed, isTarget);
    std::erase_if(pages[page].items, isTarget);
}

void LayoutDocument::renamePage(int page, const std::wstring& name)
{
    // ページ移動のボタンが行き先を見失わないよう、一緒に変える
    const std::wstring old = pages[page].name;
    const auto update = [&](std::vector<EditItem>& items)
    {
        for (EditItem& item : items)
        {
            if (item.kind == ItemKind::Page && item.target == old)
            {
                item.target = name;
            }
        }
    };
    update(fixed);
    for (EditPage& item : pages)
    {
        update(item.items);
    }
    pages[page].name = name;
}

void LayoutDocument::place(int page, int id, int x, int y)
{
    EditItem* const item = find(page, id);
    item->x = x;
    item->y = y;
    if (!hasFixedRow)
    {
        return;
    }
    // 固定列とページの間で移したときは、所属も変える
    std::vector<EditItem>& from = y == 0 ? pages[page].items : fixed;
    std::vector<EditItem>& to = y == 0 ? fixed : pages[page].items;
    const auto found = std::find_if(from.begin(), from.end(), [id](const EditItem& value) { return value.id == id; });
    if (found != from.end())
    {
        EditItem moved = std::move(*found);
        from.erase(found);
        to.push_back(std::move(moved));
    }
}

int LayoutDocument::nextId() const
{
    int id = 0;
    const auto check = [&id](const std::vector<EditItem>& items)
    {
        for (const EditItem& item : items)
        {
            id = std::max(id, item.id);
        }
    };
    check(fixed);
    for (const EditPage& page : pages)
    {
        check(page.items);
    }
    return id + 1;
}
