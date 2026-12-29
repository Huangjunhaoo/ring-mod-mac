#pragma once
#include "Style.h"
#include "Params.h"

namespace rm::ui {
struct Destination final : Button {
    bool Params::* field;
    Destination(const char* title,const char* id,bool Params::* flag):Button(title),field(flag){
        setComponentID(id);
        setWantsKeyboardFocus(false);
        setMouseCursor(MouseCursor::PointingHandCursor);
    }
    void paintButton(Graphics& g,bool over,bool down) override {
        const bool on=getToggleState(), enabled=isEnabled();
        const auto box=getLocalBounds().toFloat().reduced(1.5f);
        const float alpha=enabled?1.f:.46f;
        g.setColour((on?sun:dark).withAlpha(alpha));
        g.fillRoundedRectangle(box,9);
        const auto edge=on?sun:ivory.withAlpha(.54f);
        g.setColour(enabled&&(over||down)?light:edge.withMultipliedAlpha(alpha));
        g.drawRoundedRectangle(box,9,2.5f);
        ui::text(g,getButtonText(),box.reduced(6,0),33,enabled?(on?dark:light):ivory.withAlpha(.68f));
    }
};
struct WaveButton final : Button {
    const int shape;
    WaveButton(const char* label,int index):Button(label),shape(index){
        setComponentID("wave"+String(index));
        setWantsKeyboardFocus(false);
        setMouseCursor(MouseCursor::PointingHandCursor);
    }
    void paintButton(Graphics& g,bool over,bool down) override {
        const bool active=getToggleState();
        ui::button(g,getLocalBounds().toFloat().reduced(1.f),"",active);
        Path path;
        const float x=getWidth()*.5f-20;
        if(shape==0){
            path.startNewSubPath(x,25);
            for(int i=1;i<=40;++i)path.lineTo(x+i,25-11*std::sin(i*MathConstants<float>::twoPi/40));
        }else if(shape==1){
            path.startNewSubPath(x,36);path.lineTo(x,14);path.lineTo(x+20,14);
            path.lineTo(x+20,36);path.lineTo(x+40,36);path.lineTo(x+40,14);
        }else if(shape==2){
            path.startNewSubPath(x,25);path.lineTo(x+10,13);path.lineTo(x+30,37);path.lineTo(x+40,25);
        }else{
            path.startNewSubPath(x,25);path.lineTo(x+20,13);path.lineTo(x+20,37);path.lineTo(x+40,25);
        }
        g.setColour((over||down)&&isEnabled()?(active?sun:orange):(active?light:ink));
        g.strokePath(path,PathStrokeType(4.3f,PathStrokeType::curved,PathStrokeType::rounded));
    }
};
struct WaveDisclosure final : Button {
    WaveDisclosure():Button("WAVE"){
        setComponentID("waveEditor");
        setDescription(String::fromUTF8("展开或收起波形设置"));
        setWantsKeyboardFocus(false);
        setMouseCursor(MouseCursor::PointingHandCursor);
    }
    void paintButton(Graphics& g,bool over,bool down)override{
        const bool active=getToggleState();
        ui::button(g,getLocalBounds().toFloat().reduced(1.f),"",active);
        const float d=active?-1.f:1.f;
        g.setColour((over||down)&&isEnabled()?orange:active?light:ink);
        Path path;
        path.startNewSubPath(13,25-5*d);path.lineTo(23,25+5*d);path.lineTo(33,25-5*d);
        g.strokePath(path,PathStrokeType(4,PathStrokeType::curved,PathStrokeType::rounded));
    }
};
} // rm::ui
