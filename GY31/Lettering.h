#pragma once
#include "Stage.h"
#ifdef ISEKAI_GY31_ARENA
#include "Trial.h"
#endif
#pragma comment(lib,"gdi32.lib")

namespace isekai::dawn {
// System fonts for small prompts only. No font redistribution.
class Lettering {
    static constexpr int width=2048, height=1536;
    HDC dc=CreateCompatibleDC(nullptr);
    HBITMAP bitmap{};
    HGDIOBJ old{};
    void *bits{};
    void line(const wchar_t* words,const wchar_t* face,int y,int size,int space,int maxWidth,int weight=FW_NORMAL,int offset=0){
        int count=int(wcslen(words));
        auto font=CreateFontW(-size,0,0,0,weight,FALSE,FALSE,FALSE,
            DEFAULT_CHARSET,OUT_TT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,
            DEFAULT_PITCH,face);
        if(!font)return;
        auto prev=SelectObject(dc,font);
        std::vector<int> advances(count);
        int span=0;
        for(int i=0;i<count;i++){
            SIZE bounds{};
            GetTextExtentPoint32W(dc,words+i,1,&bounds);
            advances[i]=bounds.cx+(i<count-1?space:0);
            span+=advances[i];
        }
        if(span>maxWidth){
            SelectObject(dc,prev);
            DeleteObject(font);
            if(size>24)line(words,face,y,size*maxWidth/span-1,space,maxWidth,weight,offset);
            return;
        }
        ExtTextOutW(dc,(width-span)/2+offset,y,0,nullptr,words,UINT(count),advances.data());
        SelectObject(dc,prev);
        DeleteObject(font);
    }
public:
    Lettering(){
        BITMAPINFO b{};
        b.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        b.bmiHeader.biWidth=width;
        b.bmiHeader.biHeight=-height;
        b.bmiHeader.biPlanes=1;
        b.bmiHeader.biBitCount=32;
        b.bmiHeader.biCompression=BI_RGB;
        bitmap=CreateDIBSection(dc,&b,DIB_RGB_COLORS,&bits,nullptr,0);
        if(!bitmap||!dc||!bits){
            DeleteObject(bitmap);DeleteDC(dc);
            throw std::runtime_error("Title lettering surface");
        }
        old=SelectObject(dc,bitmap);
        memset(bits,0,width*height*sizeof(uint32_t));
        SetBkMode(dc,TRANSPARENT);
        SetTextColor(dc,RGB(255,255,255));
        SetTextAlign(dc,TA_BASELINE|TA_LEFT|TA_NOUPDATECP);
    }
    ~Lettering(){
        SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);
    }
    Lettering(const Lettering&)=delete;
    PixelMap plate(){
        line(L"PRESS ANY BUTTON",L"Segoe UI",1426,80,15,1270,FW_SEMIBOLD);
        line(L"1 – 4    CAMERA        0    AUTO        ESC    BACK",L"Segoe UI",102,48,9,1940,FW_SEMIBOLD);
        line(L"M   MUSIC  ON",L"Segoe UI",336,61,10,940,FW_SEMIBOLD);
        line(L"M   MUSIC  OFF",L"Segoe UI",490,61,10,940,FW_SEMIBOLD);
        line(L"NO AUDIO DEVICE",L"Segoe UI",646,61,10,940,FW_SEMIBOLD);
#ifdef ISEKAI_GY31_ARENA
        line(L"戦場を選ぶ",L"Yu Mincho",776,78,13,770,FW_BOLD);
        line(L"前戦・勝利",L"Yu Mincho",214,78,13,770,FW_BOLD,-512);
        line(L"前戦・敗北",L"Yu Mincho",214,78,13,770,FW_BOLD,512);
        line(L"平原の決戦　  500 対 500",L"Yu Gothic",885,67,3,1370,FW_BOLD);
        line(L"霧堤城へ攻め込む　  攻撃側",L"Yu Gothic",985,67,3,1370,FW_BOLD);
        line(L"霧堤城を守り抜く　  防衛側",L"Yu Gothic",1085,67,3,1370,FW_BOLD);
        line(L"ニアと TNT の共闘　  3 対 3",L"Yu Gothic",1185,67,3,1370,FW_BOLD);
        line(L"↑ ↓  選択　  Enter  出撃　  Esc  戻る",L"Yu Gothic",1262,46,2,1700,FW_SEMIBOLD);
        line(L"戦闘中　  F5  再戦　  F10  戦場選択",L"Yu Gothic",1324,46,2,1700,FW_SEMIBOLD);
#endif
        GdiFlush();
        PixelMap p{width,height,{}};
        const auto* pixels=static_cast<const uint32_t*>(bits);
        p.rgba.assign(pixels,pixels+width*height);
        return p;
    }
};
} // namespace isekai::dawn
