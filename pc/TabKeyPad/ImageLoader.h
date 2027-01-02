#pragma once
#include <filesystem>
#include <string>

// 画像ファイルをタブレット表示用の大きさに縮め、PNGのデータにする。失敗時はwinrt::hresult_errorを投げる
std::string loadImage(const std::filesystem::path& path);

// 背景が透明な画像か。アイコンと同じく、余白を取って文字と重ねずに描く。読めない画像はfalse
bool isCutoutImage(const std::filesystem::path& path);

// 実行ファイルやフォルダーのアイコンをPNGのデータにする。失敗時はwinrt::hresult_errorを投げる
std::string loadIcon(const std::filesystem::path& path);

// sourceが内蔵アイコン(BUILT_IN_ICONで始まる名前)なら、そのPNGのデータを返す。違う場合や読めない場合は空
std::string loadBuiltInIcon(const std::wstring& source);

std::string toBase64(const std::string& data);
