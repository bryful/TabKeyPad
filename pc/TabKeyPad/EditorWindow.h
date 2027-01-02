#pragma once
#include "LayoutDocument.h"
#include <windows.h>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace Gdiplus
{
    class Bitmap;
    class Graphics;
    class RectF;
}

// レイアウトの編集画面。保存を押すまで設定ファイルもタブレットも変えない
class EditorWindow
{
public:
    // saveは保存と反映を行い、失敗時はstd::exceptionかwinrt::hresult_errorを投げる
    EditorWindow(HINSTANCE instance, std::filesystem::path imageFolder, const std::string& json, std::string defaultJson,
        std::function<void(const std::string&)> save, std::function<void()> closed);
    ~EditorWindow();
    EditorWindow(const EditorWindow&) = delete;
    EditorWindow& operator=(const EditorWindow&) = delete;

    void show();
    bool translate(MSG& message);

    // 未保存の変更があれば確認する。閉じてよい場合はtrue
    bool confirmClose();

private:
    struct Row
    {
        HWND label = nullptr;
        HWND control = nullptr;
        HWND button = nullptr;
        bool isVisible = false;
        bool isButtonVisible = true;
    };

    struct Drag
    {
        int id = 0;
        POINT start{};
        POINT current{};
        bool isMoved = false;
    };

    static LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK canvasProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK recordHook(int code, WPARAM wParam, LPARAM lParam);
    LRESULT handleMessage(UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT handleCanvas(UINT message, WPARAM wParam, LPARAM lParam);

    void createControls();
    void createMenu();
    Row makeRow(const wchar_t* label, const wchar_t* type, DWORD style, int id, const wchar_t* text = L"", const wchar_t* button = nullptr, int buttonId = 0);
    void applyFont();
    void arrange();
    void showProperties();
    void setCombo(HWND combo, const std::vector<std::wstring>& items, int selected);
    void showMinutes(int id, std::span<const int> choices, int minutes, const wchar_t* never);
    void handleCommand(int id, int code);
    void handleEdit(int id);
    void handleCombo(int id);
    void setHint(const std::wstring& text);

    void beginChange();
    void endChange();
    void restore(std::vector<LayoutDocument>& from, std::vector<LayoutDocument>& to);
    void select(int id, int part = 0);
    void selectPage(int page);
    void save();

    void paint(HDC target);
    void drawKey(Gdiplus::Graphics& graphics, const EditPart& part, const Gdiplus::RectF& area, const EditItem& item);
    void drawText(Gdiplus::Graphics& graphics, const std::wstring& text, const Gdiplus::RectF& area, float size, unsigned color);
    Gdiplus::Bitmap* image(const std::wstring& source, bool isIcon);
    bool isCutout(const std::wstring& source);
    float unit() const;
    bool cellAt(POINT point, int& x, int& y) const;
    int partAt(const EditItem& item, POINT point) const;
    void finishDrag(POINT point);
    void dropFiles(HDROP drop);

    void addPage();
    void deletePage();
    void movePage(int direction);
    void chooseTarget(HWND button);
    void chooseApp(HWND button);
    void chooseColor();
    void chooseImage();
    void setImage(const std::filesystem::path& path);
    void useImage(const std::wstring& name);
    void setTarget(const std::filesystem::path& path);
    void startRecording(int editId, HWND button);
    void stopRecording();
    void finishRecording(const std::wstring& keys);

    EditItem* selected();
    EditPart* selectedPart();   // 同時押しの選択中はnullptr
    EditAction* selectedAction();
    int scale(int value) const;

    HINSTANCE instance_;
    std::filesystem::path imageFolder_;
    std::string defaultJson_;
    std::function<void(const std::string&)> save_;
    std::function<void()> closed_;
    LayoutDocument document_;
    std::string savedJson_;
    std::vector<LayoutDocument> undo_;
    std::vector<LayoutDocument> redo_;
    std::unique_ptr<EditItem> copied_;
    std::map<std::pair<std::wstring, bool>, std::unique_ptr<Gdiplus::Bitmap>> images_;
    std::map<std::wstring, bool> cutouts_; // 背景が透明な画像か。描画のたびに調べないよう覚えておく

    HWND window_ = nullptr;
    HWND canvas_ = nullptr;
    HWND hint_ = nullptr;
    HWND saveButton_ = nullptr;
    HFONT font_ = nullptr;
    ULONG_PTR gdiplus_ = 0;
    std::map<int, Row> rows_;
    std::vector<int> rowOrder_;
    std::vector<RECT> tabs_;
    int page_ = 0;
    int selected_ = 0;
    int part_ = 0; // 0: UP, 1: DOWN, 2: 同時押し
    Drag drag_;
    bool isUpdating_ = false;
    int editingId_ = 0; // 連続した文字入力を1回分の取り消しにまとめる

    HHOOK recordHook_ = nullptr;
    int recordEdit_ = 0;
    HWND recordButton_ = nullptr;
    std::vector<WORD> recordModifiers_;
    std::vector<DWORD> recordPressed_;
    bool isRecorded_ = false;
};
