#pragma once
#include "Trial.h"
#include <algorithm>
#include <cwchar>
#include <Windows.h>
#pragma comment(lib,"gdi32.lib")

namespace isekai::trial {
// Paint the actual client before the first DXGI present. No splash HWND,
// captured picture, arbitrary wait, or overlay on top of the first game frame.
inline void cover(HWND window, bool match) {
    RECT box{};
    if (!GetClientRect(window,&box)||box.right<=0||box.bottom<=0)return;
    auto dc=GetDC(window);
    if(!dc)return;
    const int w=box.right,h=box.bottom;
    const int u=(std::max)(1,(std::min)(h/200,w/330));
    const int x=w/2,y=h/2;
    auto b=CreateSolidBrush(RGB(13,22,39));
    FillRect(dc,&box,b);
    DeleteObject(b);
    auto gold=RGB(235,192,113);
    auto line=CreateSolidBrush(gold);
    for(int d:{-1,1}){
        RECT accent{x+d*26*u-19*u,y,x+d*26*u+19*u,y+1};
        FillRect(dc,&accent,line);
    }
    POINT gem[]{{x,y-2*u},{x+u,y},{x,y+2*u},{x-u,y}};
    auto old=SelectObject(dc,line);
    auto pen=SelectObject(dc,GetStockObject(NULL_PEN));
    Polygon(dc,gem,4);
    SelectObject(dc,pen);
    SelectObject(dc,old);
    DeleteObject(line);
    SetBkMode(dc,TRANSPARENT);
    SetTextAlign(dc,TA_CENTER|TA_BASELINE);
    auto label=[&](LPCWSTR message,int dy,int size,COLORREF color,LPCWSTR face){
        auto font=CreateFontW(-size*u,0,0,0,FW_SEMIBOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
                              OUT_TT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,0,face);
        auto previous=SelectObject(dc,font);
        SetTextColor(dc,color);
        TextOutW(dc,x,y+dy*u,message,int(wcslen(message)));
        SelectObject(dc,previous);
        DeleteObject(font);
    };
    static constexpr LPCWSTR names[]{L"平原の決戦",L"霧堤城・攻撃側",L"霧堤城・防衛側",L"ニアと TNT の共闘"};
    static_assert(sizeof(names)/sizeof(*names)==count);
    label(match?names[int(choice)]:selecting?
          (result==victory?L"勝利":result==defeat?L"敗北":L"戦場選択"):
          L"異世界を旅したかっただけなのに、気づけば千人の兵を率いていた",
          -8,7,RGB(255,247,219),L"Yu Mincho");
    label(match?L"戦場を準備しています…":selecting?L"戦場選択に戻ります…":L"読み込み中…",
          12,4,gold,L"Yu Gothic");
    if(match) label(L"F5　再戦　　 F10　戦場選択",25,4,RGB(199,212,229),L"Yu Gothic");
    ReleaseDC(window,dc);
}
}
