#pragma once
#include "Layout.h"
#include <winrt/Windows.Data.Json.h>

// 全画面のキーボード(日本語配列)をlayoutへ登録し、タブレットに送る表示内容を返す
winrt::Windows::Data::Json::JsonObject makeFullKeyboard(Layout& layout);
