#pragma once
#include <filesystem>
#include <string>
#include <vector>

// ボタンに付ける画像のライブラリ。設定フォルダーのimagesをそのまま使う

bool isImageFile(const std::filesystem::path& path);

// 登録済みの画像のファイル名を名前順に返す。内容が同じものは1つだけにする
std::vector<std::wstring> listImages(const std::filesystem::path& folder);

// 内容が同じファイルか。読めない場合はfalse
bool isSameFile(const std::filesystem::path& a, const std::filesystem::path& b);

// 画像を登録し、ライブラリでのファイル名を返す。内容が同じ画像があれば、複製せずその名前を返す。
// 画像として読めない場合はwinrt::hresult_error、複製できない場合はstd::filesystem::filesystem_errorを投げる
std::wstring addToLibrary(const std::filesystem::path& folder, const std::filesystem::path& path);
