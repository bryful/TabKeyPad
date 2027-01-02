#include "ImageLoader.h"
#include "Layout.h"
#include <windows.h>
#include <shlobj_core.h>
#include <shobjidl_core.h>
#include <wincodec.h>
#include <wincrypt.h>
#include <winrt/base.h>
#include <algorithm>
#include <memory>
#include <vector>

namespace
{
    constexpr UINT MAX_IMAGE_SIZE = 384; // 2マス分を実機の画素数で表示できる大きさ
    constexpr int ICON_SIZE = 256;

    std::string encodePng(IWICImagingFactory* factory, IWICBitmapSource* source)
    {
        winrt::com_ptr<IStream> stream;
        winrt::check_hresult(CreateStreamOnHGlobal(nullptr, TRUE, stream.put()));
        winrt::com_ptr<IWICBitmapEncoder> encoder;
        winrt::check_hresult(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put()));
        winrt::check_hresult(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache));
        winrt::com_ptr<IWICBitmapFrameEncode> frame;
        winrt::check_hresult(encoder->CreateNewFrame(frame.put(), nullptr));
        winrt::check_hresult(frame->Initialize(nullptr));
        winrt::check_hresult(frame->WriteSource(source, nullptr));
        winrt::check_hresult(frame->Commit());
        winrt::check_hresult(encoder->Commit());

        STATSTG status{};
        winrt::check_hresult(stream->Stat(&status, STATFLAG_NONAME));
        HGLOBAL memory = nullptr;
        winrt::check_hresult(GetHGlobalFromStream(stream.get(), &memory));
        const DWORD size = status.cbSize.LowPart;
        const char* const data = static_cast<const char*>(GlobalLock(memory));
        winrt::check_pointer(data);
        std::string png(data, size);
        GlobalUnlock(memory);
        return png;
    }

    winrt::com_ptr<IWICBitmapSource> convert(IWICImagingFactory* factory, IWICBitmapSource* source)
    {
        winrt::com_ptr<IWICFormatConverter> converter;
        winrt::check_hresult(factory->CreateFormatConverter(converter.put()));
        winrt::check_hresult(converter->Initialize(source, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom));
        return converter;
    }

    // 1画素4バイト(BGRA)の画像
    struct Pixels
    {
        UINT width = 0;
        UINT height = 0;
        std::vector<BYTE> data;
    };

    // タブレット表示用の大きさに縮めて読み込む
    Pixels readPixels(IWICImagingFactory* factory, const std::filesystem::path& path)
    {
        winrt::com_ptr<IWICBitmapDecoder> decoder;
        winrt::check_hresult(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, decoder.put()));
        winrt::com_ptr<IWICBitmapFrameDecode> frame;
        winrt::check_hresult(decoder->GetFrame(0, frame.put()));
        UINT width = 0;
        UINT height = 0;
        winrt::check_hresult(frame->GetSize(&width, &height));
        winrt::com_ptr<IWICBitmapSource> source = frame;
        if (const UINT longest = std::max(width, height); longest > MAX_IMAGE_SIZE)
        {
            const auto scale = [longest](UINT value) { return std::max(1u, static_cast<UINT>(static_cast<UINT64>(value) * MAX_IMAGE_SIZE / longest)); };
            width = scale(width);
            height = scale(height);
            winrt::com_ptr<IWICBitmapScaler> scaler;
            winrt::check_hresult(factory->CreateBitmapScaler(scaler.put()));
            winrt::check_hresult(scaler->Initialize(frame.get(), width, height, WICBitmapInterpolationModeFant));
            source = scaler;
        }
        Pixels pixels{ width, height, std::vector<BYTE>(static_cast<size_t>(width) * height * 4) };
        winrt::check_hresult(convert(factory, source.get())->CopyPixels(nullptr, width * 4, static_cast<UINT>(pixels.data.size()), pixels.data.data()));
        return pixels;
    }

    bool isCutout(const Pixels& pixels)
    {
        // 角を丸めただけの写真などは含めない
        constexpr size_t MINIMUM_PERCENT = 10;
        size_t count = 0;
        for (size_t i = 3; i < pixels.data.size(); i += 4)
        {
            count += pixels.data[i] < 128 ? 1 : 0;
        }
        return count * 100 >= static_cast<size_t>(pixels.width) * pixels.height * MINIMUM_PERCENT;
    }

    Pixels makeSquare(Pixels pixels)
    {
        if (pixels.width == pixels.height)
        {
            return pixels;
        }
        const UINT size = std::max(pixels.width, pixels.height);
        Pixels result{ size, size, std::vector<BYTE>(static_cast<size_t>(size) * size * 4) };
        const size_t left = (size - pixels.width) / 2;
        const size_t top = (size - pixels.height) / 2;
        const size_t rowSize = static_cast<size_t>(pixels.width) * 4;
        for (size_t y = 0; y < pixels.height; ++y)
        {
            std::copy_n(pixels.data.begin() + y * rowSize, rowSize, result.data.begin() + ((top + y) * size + left) * 4);
        }
        return result;
    }
}

std::string loadImage(const std::filesystem::path& path)
{
    const auto factory = winrt::create_instance<IWICImagingFactory>(CLSID_WICImagingFactory);
    Pixels pixels = readPixels(factory.get(), path);
    if (isCutout(pixels))
    {
        // アイコンは正方形の枠に描かれるため、縦横の比が変わらないよう透明な余白を足す
        pixels = makeSquare(std::move(pixels));
    }
    winrt::com_ptr<IWICBitmap> bitmap;
    winrt::check_hresult(factory->CreateBitmapFromMemory(pixels.width, pixels.height, GUID_WICPixelFormat32bppBGRA,
        pixels.width * 4, static_cast<UINT>(pixels.data.size()), pixels.data.data(), bitmap.put()));
    return encodePng(factory.get(), bitmap.get());
}

bool isCutoutImage(const std::filesystem::path& path)
{
    try
    {
        const auto factory = winrt::create_instance<IWICImagingFactory>(CLSID_WICImagingFactory);
        return isCutout(readPixels(factory.get(), path));
    }
    catch (const winrt::hresult_error&)
    {
        return false; // 読めないことは、loadImageを使う側で知らせる
    }
}

std::string loadBuiltInIcon(const std::wstring& source)
{
    if (!source.starts_with(BUILT_IN_ICON))
    {
        return {};
    }
    const std::wstring name = source.substr(std::size(BUILT_IN_ICON) - 1);
    const HRSRC resource = FindResourceW(nullptr, name.c_str(), RT_RCDATA);
    const HGLOBAL data = resource != nullptr ? LoadResource(nullptr, resource) : nullptr;
    return data != nullptr ? std::string(static_cast<const char*>(LockResource(data)), SizeofResource(nullptr, resource)) : std::string();
}

std::string loadIcon(const std::filesystem::path& path)
{
    winrt::com_ptr<IShellItemImageFactory> item;
    winrt::check_hresult(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(item.put())));
    HBITMAP bitmap = nullptr;
    winrt::check_hresult(item->GetImage({ ICON_SIZE, ICON_SIZE }, SIIGBF_ICONONLY, &bitmap));
    const std::unique_ptr<std::remove_pointer_t<HBITMAP>, decltype(&DeleteObject)> owner(bitmap, DeleteObject);
    const auto factory = winrt::create_instance<IWICImagingFactory>(CLSID_WICImagingFactory);
    winrt::com_ptr<IWICBitmap> source;
    winrt::check_hresult(factory->CreateBitmapFromHBITMAP(bitmap, nullptr, WICBitmapUsePremultipliedAlpha, source.put()));
    return encodePng(factory.get(), convert(factory.get(), source.get()).get());
}

std::string toBase64(const std::string& data)
{
    constexpr DWORD FORMAT = CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF;
    const BYTE* const bytes = reinterpret_cast<const BYTE*>(data.data());
    const DWORD size = static_cast<DWORD>(data.size());
    DWORD length = 0;
    CryptBinaryToStringA(bytes, size, FORMAT, nullptr, &length);
    std::string text(length, '\0');
    winrt::check_bool(CryptBinaryToStringA(bytes, size, FORMAT, text.data(), &length));
    text.resize(length);
    return text;
}
