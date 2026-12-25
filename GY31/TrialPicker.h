#pragma once
#include "Trial.h"
#include <Windows.h>
#include <algorithm>
#include <cmath>

namespace isekai::trial {
struct Picker {
    double preview=0;
    POINT lastPointer{};
    void anchorPointer(){ GetCursorPos(&lastPointer); }
    void select(int row) {
        const auto next=Match((row+count)%count);
        if(choice!=next)preview=0;
        choice=next;
    }
    bool hover(HWND window,LPARAM point,bool click) {
        POINT current{};
        if (!GetCursorPos(&current)) return false;
        if (!click && current.x==lastPointer.x && current.y==lastPointer.y) return false;
        lastPointer=current;
        RECT box{};
        if(!GetClientRect(window,&box)||!box.right||!box.bottom)return false;
        float x=short(LOWORD(point))/float(box.right);
        float y=short(HIWORD(point))/float(box.bottom);
        const float width=std::min(.424f,.685f*box.bottom/box.right);
        if(x<.055f||x>.055f+width)return false;
        for(int i=0;i<count;++i)if(fabsf(y-(.355f+.106f*i))<.045f){
            select(i);return true;
        }
        return false;
    }
    bool press(unsigned vk) {
        if(vk==VK_ESCAPE||vk==VK_RBUTTON){selecting=false;return false;}
        if(vk==VK_UP||vk==VK_LEFT)select(int(choice)-1);
        if(vk==VK_DOWN||vk==VK_RIGHT)select(int(choice)+1);
        if(vk>='1'&&vk<='4')select(int(vk-'1'));
        return vk==VK_RETURN||vk==VK_SPACE||vk==VK_LBUTTON;
    }
    // Each window is within the original director's cut, at original speed.
    float advance(double dt,float entrance,float showcase) {
        preview+=dt;
        switch(choice) {
        case Match::Trio: return entrance+float(fmod(preview,showcase));
        case Match::Attack: return 46.f+float(fmod(preview,21.0));
        case Match::Defend: return 69.f+float(fmod(preview,20.0));
        default: return 34.4f+float(fmod(preview,10.5));
        }
    }
};
}
