#pragma once
#include "Stage.h"
#include <wincodec.h>
#pragma comment(lib,"windowscodecs.lib")
#pragma comment(lib,"ole32.lib")

namespace isekai::dawn {
// The keyline is part of the logo, not a bounding rectangle. Premultiplied
// letter colour filters correctly against both daylight and smoke.
inline PixelMap readImage(const fs::path& path,bool lettering=false) {
    ComPtr<IWICImagingFactory> wic;
    check(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&wic)),"WIC");
    ComPtr<IWICBitmapDecoder> decoder;
    check(wic->CreateDecoderFromFilename(path.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnLoad,&decoder),
        path.filename().string().c_str());
    ComPtr<IWICBitmapFrameDecode> frame;
    check(decoder->GetFrame(0,&frame),"Invalid texture");
    ComPtr<IWICFormatConverter> pixels;
    check(wic->CreateFormatConverter(&pixels),"WIC converter");
    check(pixels->Initialize(frame.Get(),lettering ? GUID_WICPixelFormat32bppPRGBA : GUID_WICPixelFormat32bppRGBA,
        WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom),"Unsupported texture");
    PixelMap out;
    check(pixels->GetSize(&out.w,&out.h),"Texture size");
    if(out.w==0||out.h==0||out.w>8192||out.h>8192)throw std::runtime_error("Texture outside authoring limits");
    out.rgba.resize(out.w*out.h);
    check(pixels->CopyPixels(nullptr,out.w*4,UINT(out.rgba.size()*4),reinterpret_cast<BYTE*>(out.rgba.data())),"Texture pixels");
    return out;
}
} // namespace isekai::dawn
