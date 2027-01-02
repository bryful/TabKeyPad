#pragma once
#include <windows.h>
#include <string>
#include <string_view>
#include <vector>

// 1つのキー。名前で決まるキーはvk、文字で指定されたキーはchを使う
struct KeyStroke
{
    WORD vk = 0;
    wchar_t ch = 0;
};

// "Ctrl+Shift+Z" や "Ctrl++" を解析する。不正な場合はfalse
bool parseKeys(std::wstring_view text, std::vector<KeyStroke>& result);

// 現在のキーボード配列に合わせて、押す順に並べた仮想キーへ変換する
std::vector<WORD> resolveKeys(const std::vector<KeyStroke>& keys);

// Windowsへキー入力を送る。マウスボタンの仮想キーなら、今のカーソルの位置でクリックする。失敗した場合はfalse
bool sendKey(WORD vk, bool down);

std::wstring keyName(WORD vk);
