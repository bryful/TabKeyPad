#pragma once
#include "KeyNames.h"
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

enum class ButtonKind
{
    Key,
    Modifier,
    Launch,
    Page,
    Script,
    ScreenOff, // タブレットの画面を消す。処理はタブレット側だけで行う
    Keyboard,  // フルキーボードを開く。処理はタブレット側だけで行う
    Sleep      // タブレットをスリープさせる。タブレットから要求が届く
};

enum class LongPress
{
    None,
    Repeat,
    Alternate
};

// スクリプトを実行するときの黒い画面の出し方
enum class ScriptWindow
{
    Hidden,
    Show,
    Keep // 終わっても閉じない
};

constexpr const wchar_t* SCRIPT_WINDOW_NAMES[] = { L"hidden", L"show", L"keep" };

struct Binding
{
    std::vector<KeyStroke> keys;
    LongPress longPress = LongPress::None;
    std::vector<KeyStroke> alternate;
};

struct Button
{
    ButtonKind kind = ButtonKind::Key;
    Binding binding;
    std::wstring target;
    std::wstring process; // 起動済みか調べる実行ファイル名。空ならtargetから決める
    std::wstring arguments; // スクリプトへ渡す引数
    ScriptWindow scriptWindow = ScriptWindow::Hidden;
    int pairIndex = -1; // UP/DOWN組に属さない場合は-1
};

// 内蔵アイコンを表すsourceの先頭。後ろにボタンの種類が続く
inline constexpr wchar_t BUILT_IN_ICON[] = L"builtin:";

// ボタンに表示する画像。isIconならsourceはアプリの起動先か内蔵アイコン
struct ImageRequest
{
    std::wstring source;
    bool isIcon = false;
};

struct Layout
{
    std::unordered_map<std::string, Button> buttons;
    std::vector<Binding> pairClicks; // UP/DOWN組の同時押し
    std::vector<std::wstring> pageNames;
    std::vector<std::wstring> pageApps; // ページを自動で表示する実行ファイル名。複数は";"で区切り、ない場合は空
    std::vector<ImageRequest> images;   // 表示用JSONのimageは、この並びの番号
    bool isAutoPage = true;
    bool isLatchEnabled = true; // 修飾キーのタップを次の1打に効かせ、2回で固定する
    std::string viewMessage; // タブレットへ送る表示用のJSON(1行)
};

constexpr int DEFAULT_DIM_MINUTES = 5; // タブレットを暗くするまでの時間。0は暗くしない
constexpr int DEFAULT_OFF_MINUTES = 10; // タブレットを消灯するまでの時間。0は消灯しない
constexpr int DEFAULT_SLEEP_MINUTES = 180; // タブレットをスリープさせるまでの時間。0はスリープさせない
constexpr int DEFAULT_VIBRATION = 2; // ボタンを押したときの振動。0:なし 1:弱 2:標準 3:強
constexpr int DEFAULT_SOUND = 2; // ボタンを押したときのクリック音。0:なし 1:小 2:標準 3:大

// 画像がないボタンに出すアイコン。kindは設定のJSONで使う種類の名前
std::wstring iconSource(const std::wstring& kind, const std::wstring& target);

// 設定のJSONを読み込む。不正な場合はstd::runtime_errorを投げる。
// imageFolderは画像の描き方を決めるために使う。空なら画像ファイルを調べない
Layout parseLayout(const std::string& json, const std::filesystem::path& imageFolder = {});
