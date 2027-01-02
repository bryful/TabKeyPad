#pragma once
#include "Layout.h"
#include <string>
#include <vector>

enum class ItemKind
{
    Key,
    Modifier,
    Launch,
    Page,
    Pair,
    ScreenOff,
    Url,
    Script,
    Keyboard,
    Sleep,
    LeftClick,
    RightClick,
    MiddleClick
};

constexpr bool isClick(ItemKind kind)
{
    return kind == ItemKind::LeftClick || kind == ItemKind::RightClick || kind == ItemKind::MiddleClick;
}

// 画像がないときに、アイコンを自動で出せる種類か
constexpr bool canShowIcon(ItemKind kind)
{
    return kind != ItemKind::Key && kind != ItemKind::Modifier && kind != ItemKind::Pair;
}

struct EditAction
{
    std::wstring keys;
    LongPress longPress = LongPress::None;
    std::wstring alternate;
};

struct EditPart
{
    std::wstring label;
    std::wstring color = L"#2b2b2e";
    std::wstring image;
    bool isLabelShown = false; // 画像と一緒に文字を出す
    EditAction action;
};

struct EditItem
{
    int id = 0; // 編集中だけ使う番号。元に戻しても変わらない
    int x = 0;
    int y = 0;
    int w = 1;
    int h = 1;
    ItemKind kind = ItemKind::Key;
    EditPart main;
    std::wstring target;
    std::wstring process;
    std::wstring arguments;
    ScriptWindow scriptWindow = ScriptWindow::Hidden;
    bool isIconShown = true; // アプリや機能のアイコンを自動で出す
    EditPart up;
    EditPart down;
    EditAction click;
    bool isVertical = false;
    bool isReversed = false;
};

std::wstring iconSource(const EditItem& item);

struct EditPage
{
    std::wstring name;
    std::wstring app;
    std::vector<EditItem> items;
};

// 編集画面が扱うレイアウト。配置の規則はここだけで判断する
struct LayoutDocument
{
    int cell = 96;
    int columns = 12;
    int rows = 7;
    bool hasFixedRow = true;
    bool isAutoPage = true;
    bool isLatchEnabled = true;
    int dimMinutes = DEFAULT_DIM_MINUTES;
    int offMinutes = DEFAULT_OFF_MINUTES;
    int sleepMinutes = DEFAULT_SLEEP_MINUTES;
    int vibration = DEFAULT_VIBRATION;
    int sound = DEFAULT_SOUND;
    std::vector<EditItem> fixed;
    std::vector<EditPage> pages;

    // 不正な場合はstd::runtime_errorを投げる
    static LayoutDocument load(const std::string& json);
    std::string toJson() const;

    // ボタンに付けた画像のファイル名。重複することがある
    std::vector<std::wstring> usedImages() const;

    std::vector<EditItem*> visibleItems(int page);
    int hiddenCount(int page) const;
    EditItem* find(int page, int id);
    EditItem* itemAt(int page, int x, int y);
    bool canPlace(int page, int id, int x, int y, int w, int h);

    // 以下は、置けない場合に何も変えずfalseまたは0を返す
    int add(int page, int x, int y);
    int paste(int page, const EditItem& item);
    bool move(int page, int id, int x, int y);
    bool resize(int page, int id, int w, int h);
    bool setKind(int page, int id, ItemKind kind);
    void remove(int page, int id);
    void renamePage(int page, const std::wstring& name);

private:
    void place(int page, int id, int x, int y);
    int nextId() const;
};
