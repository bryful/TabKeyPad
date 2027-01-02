#include "ImagePicker.h"
#include "ImageLibrary.h"
#include "ImageLoader.h"
#include "resource.h"
#include <commctrl.h>
#include <commdlg.h>
#include <objidl.h>
#include <shlwapi.h>
#include <uxtheme.h>
#include <winrt/base.h>
#include <algorithm>
#include <memory>
#include <vector>

namespace Gdiplus
{
    // NOMINMAXの環境でgdiplus.hが必要とする
    using std::max;
    using std::min;
}
#include <gdiplus.h>

namespace
{
    constexpr int THUMBNAIL_SIZE = 72;
    constexpr int THUMBNAIL_MARGIN = 4;

    struct Picker
    {
        std::filesystem::path folder;
        std::wstring selected;
        std::vector<std::wstring> names; // 一覧と同じ並び
    };

    // ボタンと同じ暗い背景に、画像全体を収めて描く。読めない画像はnullptr
    HBITMAP makeThumbnail(const std::filesystem::path& path, int size, int margin)
    {
        try
        {
            const std::string png = loadImage(path);
            winrt::com_ptr<IStream> stream;
            stream.attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(png.data()), static_cast<UINT>(png.size())));
            Gdiplus::Bitmap image(stream.get());
            if (image.GetLastStatus() != Gdiplus::Ok)
            {
                return nullptr;
            }
            Gdiplus::Bitmap canvas(size, size, PixelFormat32bppRGB);
            Gdiplus::Graphics graphics(&canvas);
            graphics.Clear(Gdiplus::Color(0xff2b2b2e));
            graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
            const float ratio = static_cast<float>(size - margin * 2) / std::max(image.GetWidth(), image.GetHeight());
            const float width = image.GetWidth() * ratio;
            const float height = image.GetHeight() * ratio;
            graphics.DrawImage(&image, Gdiplus::RectF((size - width) / 2, (size - height) / 2, width, height));
            HBITMAP bitmap = nullptr;
            return canvas.GetHBITMAP(Gdiplus::Color(0xff2b2b2e), &bitmap) == Gdiplus::Ok ? bitmap : nullptr;
        }
        catch (const winrt::hresult_error&)
        {
            return nullptr;
        }
    }

    void updateButton(HWND dialog)
    {
        EnableWindow(GetDlgItem(dialog, IDOK), ListView_GetSelectedCount(GetDlgItem(dialog, IDC_IMAGE_LIST)) > 0);
    }

    void fillList(HWND dialog, Picker& picker)
    {
        const HCURSOR cursor = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
        const HWND list = GetDlgItem(dialog, IDC_IMAGE_LIST);
        const int dpi = static_cast<int>(GetDpiForWindow(dialog));
        const int size = MulDiv(THUMBNAIL_SIZE, dpi, 96);
        ListView_DeleteAllItems(list);
        const HIMAGELIST images = ImageList_Create(size, size, ILC_COLOR32, 0, 16);
        // 前の画像の一覧は自動では消えない
        if (const HIMAGELIST old = ListView_SetImageList(list, images, LVSIL_NORMAL))
        {
            ImageList_Destroy(old);
        }
        ListView_SetIconSpacing(list, size + MulDiv(24, dpi, 96), size + MulDiv(36, dpi, 96));
        picker.names.clear();
        int selected = -1;
        for (const std::wstring& name : listImages(picker.folder))
        {
            const HBITMAP bitmap = makeThumbnail(picker.folder / name, size, MulDiv(THUMBNAIL_MARGIN, dpi, 96));
            if (bitmap == nullptr)
            {
                continue;
            }
            std::wstring text = std::filesystem::path(name).stem();
            LVITEMW item{};
            item.mask = LVIF_TEXT | LVIF_IMAGE;
            item.iItem = static_cast<int>(picker.names.size());
            item.iImage = ImageList_Add(images, bitmap, nullptr);
            item.pszText = text.data();
            ListView_InsertItem(list, &item);
            DeleteObject(bitmap);
            if (!picker.selected.empty() && (name == picker.selected || isSameFile(picker.folder / name, picker.folder / picker.selected)))
            {
                selected = item.iItem;
            }
            picker.names.push_back(name);
        }
        if (selected >= 0)
        {
            ListView_SetItemState(list, selected, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
            ListView_EnsureVisible(list, selected, FALSE);
        }
        updateButton(dialog);
        SetCursor(cursor);
    }

    void addFiles(HWND dialog, Picker& picker)
    {
        std::vector<wchar_t> buffer(32768);
        OPENFILENAMEW open{ sizeof(open) };
        open.hwndOwner = dialog;
        open.lpstrFilter = L"画像\0*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.webp;*.ico;*.tif;*.tiff\0";
        open.lpstrFile = buffer.data();
        open.nMaxFile = static_cast<DWORD>(buffer.size());
        open.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER | OFN_ALLOWMULTISELECT;
        if (!GetOpenFileNameW(&open))
        {
            if (CommDlgExtendedError() == FNERR_BUFFERTOOSMALL)
            {
                MessageBoxW(dialog, L"一度に選んだファイルが多すぎます。何回かに分けて追加してください。", L"画像を選ぶ", MB_ICONWARNING);
            }
            return;
        }
        // 1個ならフルパス、複数ならフォルダーの後にファイル名が並ぶ
        std::vector<std::filesystem::path> files;
        const std::filesystem::path first(buffer.data());
        for (const wchar_t* name = buffer.data() + first.native().size() + 1; *name != L'\0'; name += wcslen(name) + 1)
        {
            files.push_back(first / name);
        }
        if (files.empty())
        {
            files.push_back(first);
        }
        std::wstring failed;
        for (const auto& file : files)
        {
            try
            {
                picker.selected = addToLibrary(picker.folder, file);
            }
            catch (const winrt::hresult_error&)
            {
                failed += L"\n" + file.filename().wstring() + L"（画像として読み込めません）";
            }
            catch (const std::filesystem::filesystem_error&)
            {
                failed += L"\n" + file.filename().wstring() + L"（設定フォルダーへ複製できません）";
            }
        }
        fillList(dialog, picker);
        if (!failed.empty())
        {
            MessageBoxW(dialog, (L"次の画像は追加できませんでした。" + failed).c_str(), L"画像を選ぶ", MB_ICONWARNING);
        }
    }

    void accept(HWND dialog, Picker& picker)
    {
        const int index = ListView_GetNextItem(GetDlgItem(dialog, IDC_IMAGE_LIST), -1, LVNI_SELECTED);
        if (index >= 0)
        {
            picker.selected = picker.names[index];
            EndDialog(dialog, IDOK);
        }
    }

    INT_PTR CALLBACK pickerProc(HWND dialog, UINT message, WPARAM wParam, LPARAM lParam)
    {
        Picker* const picker = reinterpret_cast<Picker*>(GetWindowLongPtrW(dialog, DWLP_USER));
        switch (message)
        {
        case WM_INITDIALOG:
            SetWindowLongPtrW(dialog, DWLP_USER, lParam);
            SetWindowTheme(GetDlgItem(dialog, IDC_IMAGE_LIST), L"Explorer", nullptr); // 選択中の画像に色を重ねない
            SetFocus(GetDlgItem(dialog, IDC_IMAGE_LIST));
            fillList(dialog, *reinterpret_cast<Picker*>(lParam));
            return FALSE;
        case WM_COMMAND:
            switch (LOWORD(wParam))
            {
            case IDC_ADD_IMAGE:
                addFiles(dialog, *picker);
                return TRUE;
            case IDOK:
                accept(dialog, *picker);
                return TRUE;
            case IDCANCEL:
                EndDialog(dialog, IDCANCEL);
                return TRUE;
            }
            break;
        case WM_NOTIFY:
            if (const auto& header = *reinterpret_cast<const NMHDR*>(lParam); header.idFrom == IDC_IMAGE_LIST && picker != nullptr)
            {
                if (header.code == LVN_ITEMCHANGED)
                {
                    updateButton(dialog);
                }
                else if (header.code == NM_DBLCLK)
                {
                    accept(dialog, *picker);
                }
            }
            break;
        }
        return FALSE;
    }
}

std::wstring pickImage(HINSTANCE instance, HWND owner, const std::filesystem::path& folder, const std::wstring& current)
{
    Picker picker{ folder, current, {} };
    const INT_PTR result = DialogBoxParamW(instance, MAKEINTRESOURCEW(IDD_IMAGE_PICKER), owner, pickerProc, reinterpret_cast<LPARAM>(&picker));
    return result == IDOK ? picker.selected : std::wstring();
}
