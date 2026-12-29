#pragma once
#include "Params.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <cmath>
#include <string_view>
namespace rm::au {
struct Sound {Params p; Play q;};
enum class U {Hz,pct,dB,sec,ms,oct,beats,bpm,flag,choice};
struct Spec {
    const char *id,*title;
    float low,high;
    U unit;
    float (*read)(const Sound&);
    void (*write)(Sound&,float);
    const char* options="";
    bool discrete() const {return unit==U::flag||unit==U::choice||unit==U::beats;}
    bool logarithmic() const {return unit==U::Hz||unit==U::sec||unit==U::ms||unit==U::beats;}
    int steps()const{return unit==U::beats?7:int(high-low)+1;}
    float toNormal(float x) const {
        x=std::clamp(x,low,high);
        if(unit==U::pct&&low==.1f&&x==.5f)return .5f;
        return logarithmic()?std::log(x/low)/std::log(high/low):(x-low)/(high-low);
    }
    float fromNormal(float n) const {
        n=std::clamp(n,0.f,1.f);
        if(unit==U::beats)return std::exp2(std::round(n*6)-2);
        if(unit==U::dB&&n==toNormal(0.f))return 0.f;
        if(unit==U::pct&&low==.1f&&n==.5f)return .5f;
        if(n==0)return low;
        if(n==1)return high;
        const auto v=logarithmic()?low*std::pow(high/low,n):low+(high-low)*n;
        return std::clamp(discrete()?std::round(v):v,low,high);
    }
};
// Preserve physical values exactly through preset loads and project saves.
#define FIELD(field,name,l,h,u,...) {#field,name,l,h,U::u,[](const Sound& a){return float(a.field);},[](Sound& a,float v){a.field=static_cast<decltype(a.field)>(v);} __VA_OPT__(,) __VA_ARGS__}
inline constexpr Spec specs[]={
    FIELD(p.hi,"Range",0,1,choice,"LO|HI"),
    FIELD(p.loHz,"Frequency LO",.5,45,Hz),
    FIELD(p.hiHz,"Frequency HI",18,2400,Hz),
    FIELD(p.wave,"Wave",0,3,choice,"Sine|Square|Triangle|Saw"),
    FIELD(p.waveCurve,"Curve",-1,1,pct),
    FIELD(p.waveSym,"Sym",.1,.9,pct),
    FIELD(p.waveFold,"Fold",0,1,pct),
    FIELD(p.side,"Side",-1,1,pct),
    FIELD(p.mix,"Mix",0,1,pct),
    FIELD(p.lpf,"LPF",160,16000,Hz),
    FIELD(p.touch,"ENV",-1,1,pct),
    FIELD(p.level,"Level",-30,6,dB),
    FIELD(p.touchFreq,"ENV Frequency",0,1,flag),
    FIELD(p.touchSide,"ENV Side",0,1,flag),
    FIELD(p.touchLPF,"ENV LPF",0,1,flag),
    FIELD(p.touchRate,"ENV GLISS Rate",0,1,flag),
    FIELD(p.touchMemory,"Release",0,1,pct),
    FIELD(p.mode,"GLISS",0,3,choice,"Off|Auto|Pluck|ALT"),
    FIELD(p.down,"Direction",0,1,choice,"Up|Down"),
    FIELD(p.seconds,"GLISS Rate",.1,50,sec),
    FIELD(p.sync,"Sync",0,1,flag),
    FIELD(p.beats,"GLISS Beats",.25,16,beats),
    FIELD(p.width,"GLISS Width",1,3,oct),
    FIELD(p.altToggle,"ALT Mode",0,1,choice,"MOM|Toggle"),
    FIELD(p.altSide,"ALT Side",-2,2,pct),
    FIELD(p.altOct,"ALT LPF",-6.644f,6.644f,oct),
    FIELD(p.altInMs,"ALT In",5,4000,ms),
    FIELD(p.altOutMs,"ALT Out",5,4000,ms),
    FIELD(p.altReverse,"ALT Reverse",0,1,flag),
    FIELD(q.reference,"ENV Reference",.001,1,pct),
    FIELD(q.bpm,"Fallback Tempo",20,320,bpm),
    FIELD(q.pedal,"Expression",0,1,pct),
    FIELD(q.alt,"ALT",0,1,flag),
    FIELD(q.bypass,"Bypass",0,1,flag),
    FIELD(q.alignDry,"Align Dry",0,1,flag)
};
#undef FIELD
inline constexpr size_t count=std::size(specs);
inline constexpr size_t alignIndex=count-1,bypassIndex=count-2,altIndex=count-3,pedalIndex=count-4;
static_assert(std::string_view(specs[alignIndex].id)=="q.alignDry"&&
              std::string_view(specs[bypassIndex].id)=="q.bypass"&&
              std::string_view(specs[altIndex].id)=="q.alt"&&
              std::string_view(specs[pedalIndex].id)=="q.pedal");
class Parameter final: public juce::AudioProcessorParameterWithID {
    std::atomic<float> value;
    const float defaultPhysical,factory;
public:
    const Spec& spec;
    std::function<void(float)> onHostChange;
    Parameter(const Spec& s,const Sound& initial):
        AudioProcessorParameterWithID(juce::ParameterID(s.id,&s==&specs[alignIndex]?2:1),s.title),
        value(s.read(initial)),defaultPhysical(s.read(initial)),factory(s.toNormal(defaultPhysical)),spec(s){}
    float physical() const{return value.load(std::memory_order_relaxed);}
    void store(float x){value.store(x,std::memory_order_relaxed);}
    float getValue() const override{return spec.toNormal(physical());}
    void setValue(float n) override{
        if(!std::isfinite(n))return;
        // A host reset must recover the original physical float exactly:
        // exp(log(x)) can otherwise move LPF by a unit in the last place.
        const float x=n==factory?defaultPhysical:spec.fromNormal(n);
        if(x!=physical()){
            store(x);
            if(onHostChange)onHostChange(x);
        }
    }
    float getDefaultValue() const override{return factory;}
    int getNumSteps() const override{return isDiscrete()?spec.steps():juce::AudioProcessor::getDefaultNumParameterSteps();}
    bool isDiscrete() const override{return spec.discrete();}
    bool isBoolean() const override{return spec.unit==U::flag;}
    juce::String getText(float n,int len) const override{
        using namespace juce;
        const float v=spec.fromNormal(n);
        auto number=[](float x,int places){return String(x,places).trimCharactersAtEnd("0").trimCharactersAtEnd(".");};
        String text;
        switch(spec.unit){
            case U::choice:text=StringArray::fromTokens(spec.options,"|","")[int(v)];break;
            case U::flag:text=v>0?"On":"Off";break;
            case U::Hz:text=number(v,2)+" Hz";break;
            case U::pct:text=number(v*100,1)+"%";break;
            case U::dB:text=number(v,1)+" dB";break;
            case U::sec:text=number(v,2)+" s/oct";break;
            case U::ms:text=number(v,1)+" ms";break;
            case U::oct:text=number(v,2)+" oct";break;
            case U::beats:text=number(v,2)+" beats";break;
            case U::bpm:text=number(v,2)+" BPM";break;
        }
        return len>0?text.substring(0,len):text;
    }
    float getValueForText(const juce::String& text)const override{
        auto s=text.trim().toLowerCase().replaceCharacter(0x2212,'-');
        if(spec.unit==U::choice||spec.unit==U::flag){
            const auto menu=juce::StringArray::fromTokens(isBoolean()?"Off|On":spec.options,"|","");
            const int index=menu.indexOf(s,true);
            if(index>=0)return spec.toNormal(float(index));
        }
        if(!s.containsAnyOf("0123456789"))return getValue();
        float v=s.getFloatValue();
        if(spec.unit==U::Hz&&s.containsChar('k'))v*=1000;
        if(spec.unit==U::pct)v*=.01f;
        if(spec.unit==U::ms&&s.endsWith("s")&&!s.endsWith("ms"))v*=1000;
        return std::isfinite(v)?spec.toNormal(v):getValue();
    }
};
}
