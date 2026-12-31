#pragma once
#include "Layout.h"
#include <filesystem>
#include <string>

struct ScriptTarget
{
    std::wstring path; // .ps1、.bat、.cmdのいずれか
    std::wstring arguments;
    ScriptWindow window = ScriptWindow::Hidden;
};

bool isScriptFile(const std::filesystem::path& path);

// 実行する。画面を出さない場合は終了まで待つ。失敗した場合は理由を返し、成功した場合は空
std::wstring runScript(const ScriptTarget& script);
