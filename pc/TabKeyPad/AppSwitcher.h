#pragma once
#include <windows.h>
#include <filesystem>
#include <string>
#include <vector>

// アプリの起動先。targetは実行ファイル名、フルパス、フォルダー、URLのいずれか
struct AppTarget
{
    std::wstring target;
    std::wstring process; // 起動用と実際のウィンドウで実行ファイル名が違う場合に指定する
};

// ウィンドウを表示しているアプリ
struct RunningApp
{
    std::wstring name;       // 表示用の名前
    std::wstring executable; // 実行ファイル名
    std::wstring target;     // 起動先として登録する値
    std::wstring process;    // 必要な場合だけ入る
};

std::vector<RunningApp> listRunningApps();

// ショートカットなら参照先を返す。参照先が分からなければそのまま返す
std::filesystem::path resolveShortcut(const std::filesystem::path& path);

// "https://"は既定のブラウザを表す。場所が分からない場合は空
std::filesystem::path resolveApp(const std::wstring& target);

// ウィンドウを持つプロセスの実行ファイル。取得できない場合は空
std::filesystem::path windowProcess(HWND window, DWORD* processId = nullptr);

// 起動済みのウィンドウを前面に出す。見つからない場合はfalse
bool activateApp(const AppTarget& app);

// 起動する。失敗した場合は理由を返し、成功した場合は空
std::wstring launchApp(const AppTarget& app);

bool isSameName(const std::wstring& a, const std::wstring& b);

// 既定のブラウザを表す起動先
constexpr const wchar_t* BROWSER = L"https://";

// 前後の空白を除き、"https://"が省略されていれば補う。空なら空のまま返す
std::wstring normalizeUrl(const std::wstring& text);

// ";"で区切った実行ファイル名の一覧に含まれるか
bool isListed(const std::wstring& list, const std::wstring& name);
