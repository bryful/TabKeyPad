#pragma once
#include <windows.h>
#include <filesystem>
#include <string>
#include <vector>

// 登録済みの画像の一覧を出し、選ばれた画像のファイル名を返す。取り消した場合は空。
// currentは最初に選んでおく画像、usedはボタンで使っていて削除できない画像。GDI+を初期化してから呼ぶ
std::wstring pickImage(HINSTANCE instance, HWND owner, const std::filesystem::path& folder, const std::wstring& current, std::vector<std::wstring> used);
