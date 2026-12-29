#pragma once
#include "Controls.h"
#include "AltSwitch.h"
#include "Voice.h"
#include "Bank.h"

namespace rm::ui {
class Panel final: public Component, public FileDragAndDropTarget, private Timer {
public:
    Params p, draft;
    Play live;
    Bank bank;
    // Invoked on the message thread only. The processor owns the persistent
    // state and the audio stream independently of this editor's lifetime.
    std::function<void()> onEdit, onPoll, onGestureEnd;
    bool audioActive=false;
    float pendingInput=0,pendingOutput=0;
    Meter pendingMeter;
    Image art,knob;
    TextEditor editor;
    bool gliss=false, settingAlt=false, previewToe=true;
    bool envOpen=false;
    struct EnvTitleButton final: Button {
        EnvTitleButton():Button("ENV"){
            setComponentID("envMemory");
            setTitle("ENV");
            setDescription(String::fromUTF8("选择拨弦控制的参数，调节 RELEASE"));
            setWantsKeyboardFocus(false);
            setMouseCursor(MouseCursor::PointingHandCursor);
        }
        void paintButton(Graphics& g,bool highlighted,bool pressed)override{
            bool open=getToggleState(),hot=open||highlighted||pressed;
            ui::text(g,"ENV",{0,0,160,57},54,hot?teal:ink);
            float d=open?-1.f:1.f;
            g.setColour(hot?orange:teal);
            g.drawLine(141,29-5*d,151,29+5*d,4);
            g.drawLine(151,29+5*d,161,29-5*d,4);
        }
    } envButton;
    Destination freqButton{"FREQ","envFreq",&Params::touchFreq},sideButton{"SIDE","envSide",&Params::touchSide},
                lpfButton{"LPF","envLPF",&Params::touchLPF},rateButton{"GLISS RATE","dynamicRate",&Params::touchRate};
    std::array<Destination*,4> destinations{&freqButton,&sideButton,&lpfButton,&rateButton};
    WaveButton sine{"SINE",0},triangle{"TRIANGLE",2},square{"SQUARE",1},saw{"SAW",3};
    std::array<WaveButton*,4> waves{&sine,&triangle,&square,&saw};
    WaveDisclosure waveArrow;
    bool waveOpen=false;
    static constexpr int waveX=912,waveWidth=55;
    static constexpr float shapeX=605, shapeTravel=363;
    inline static const Box wavePanel{342,94,836,568},waveReset{1000,112,143,50};
    Params shownWave;
    Path waveTrace;
    AltSwitch alt;
    int drag=-1, editing=-1, hover=-1, infoFrames=0, calibrating=0, clipFrames=0, inputHotFrames=0;
    float altSide=0, altCut=0, initial=0, input=0, output=0, measured=0, bpm=120, external=0;
    float dragStart=0, wheelPosition=0;
    int wheelField=-1;
    String originalEntry;
    bool highlightDrop=false;
    Meter meter;
    String info;
    // Match 0.1.6's visible 522/1100 scale after the native title bar.
    static constexpr int W=1200,H=1024,defaultWidth=570,minimumWidth=508;
    static constexpr int pedalsY=812,statusY=948;
    static constexpr float knobScale=.84f;
    static constexpr float cx[]={216,600,984,216,600,984},cy[]={322,322,322,652,652,652};
    static Box knobTitle(int i){return {cx[i]-171,cy[i]-171,342,57};}
    static Rectangle<int> knobArea(int i){return {int(cx[i])-174,int(cy[i])-172,348,325};}
    inline static const Box statusBounds{410,statusY,380,76};
    inline static const Box calBounds{801,962,90,48}, alignBounds{906,962,134,48};
    bool overAlign=false;
    static constexpr const char* modes[]={"OFF","AUTO","PLUCK","ALT"};
    static constexpr const char* names[]={"FREQ","SIDE","MIX","LPF","ENV","LEVEL"};
    static constexpr const char* advice[]={
        "拖动调频 · Shift 微调 · 点击读数可输入 Hz 或音名",
        "左为差频，右为和频 · 双击回到 RING",
        "干湿比例 · 50% 等量混合 · 双击恢复 32%",
        "只过滤湿声 · 点击读数输入 Hz",
        "向左减小，向右增大 · 点 ENV 选择参数",
        "混合后的输出电平 · 双击回到 0 dB"};
    Panel(File root,Image skin):bank(root,p),art(skin){
        setSize(W,H);setWantsKeyboardFocus(true);setOpaque(true);
        if(art.isValid()){
            knob=Image(Image::ARGB,196,196,true);
            Graphics g(knob); Path mask;
            mask.addEllipse(1,1,194,194);
            g.reduceClipRegion(mask); g.drawImageAt(art,-670,-585);
        }
        addAndMakeVisible(bank);bank.setBounds(0,80,W,76);
        addAndMakeVisible(envButton);
        envButton.setBounds(envTitle.toNearestInt());
        envButton.onClick=[this]{
            if(gliss||settingAlt)return;
            if(isShowing())grabKeyboardFocus();
            press(envTitle.getCentreX(),envTitle.getCentreY());
        };
        envButton.onStateChange=[this]{repaint(statusBounds.toNearestInt());};
        for(size_t i=0;i<destinations.size();++i){
            auto* dest=destinations[i];
            addChildComponent(dest);
            dest->setBounds(354+int(i%2)*251,171+int(i/2)*64,241,55);
            dest->onClick=[this,dest]{
                if(!envOpen || !dest->isEnabled())return;
                if(isShowing())grabKeyboardFocus();
                closeEditor(true);
                p.*(dest->field)=!(p.*(dest->field));
                changed();
            };
        }
        rateButton.setDescription(String::fromUTF8("控制滑音速度，SYNC 开启时暂停"));
        for(size_t i=0;i<waves.size();++i){
            auto* wave=waves[i];
            addAndMakeVisible(wave);
            wave->setBounds(waveX+int(i)*waveWidth,15,waveWidth,50);
            wave->onStateChange=[this]{repaint(statusBounds.toNearestInt());};
            wave->onClick=[this,wave]{
                if(!wave->isEnabled()||!wave->isVisible())return;
                if(isShowing())grabKeyboardFocus();
                press(float(wave->getBounds().getCentreX()),40);
            };
        }
        addAndMakeVisible(waveArrow);
        waveArrow.setBounds(waveX+4*waveWidth,15,46,50);
        waveArrow.onClick=[this]{
            if(!waveArrow.isVisible()||!waveArrow.isEnabled())return;
            if(isShowing())grabKeyboardFocus();
            press(float(waveArrow.getBounds().getCentreX()),40);
        };
        waveArrow.onStateChange=[this]{repaint(statusBounds.toNearestInt());};
        bank.onLoad=[this]{
            closeEditor(false); settingAlt=envOpen=waveOpen=false; drag=hover=wheelField=-1; bank.setEditingAlt(false);
            ++live.recall; update(); notice(String::fromUTF8("PC  ·  音色已载入"));
        };
        addChildComponent(editor); editor.setFont(face(34,true));
        editor.setColour(TextEditor::backgroundColourId,ivory);
        editor.setColour(TextEditor::textColourId,teal);
        editor.setColour(TextEditor::focusedOutlineColourId,orange);
        editor.setJustification(Justification::centred);
        editor.setInputRestrictions(18);
        editor.onReturnKey=[this]{closeEditor(true);};
        editor.onEscapeKey=[this]{closeEditor(false);};
        // A previous field's loss of focus may arrive after this editor was reused.
        editor.onFocusLost=[this]{if(!editor.hasKeyboardFocus(true))closeEditor(true);};
        update();startTimerHz(30);
    }
    ~Panel() override {stopTimer();}
    bool baseAlt() const {return alt.active()&&!live.bypass;}

    // Host parameter readback is one-way. Do not echo automation, project
    // restoration or MIDI recall back into the host as an editor gesture.
    void syncHost(const Params& next,const Play& state,bool recall){
        const bool active=state.alt&&!state.bypass;
        if(!recall && p==next && state.bypass==live.bypass && active==baseAlt()
           && state.reference==live.reference && state.pedal==live.pedal
           && state.bpm==bpm && state.recall==live.recall && state.alignDry==live.alignDry)return;
        if(recall){
            closeEditor(false);
            settingAlt=envOpen=waveOpen=gliss=false;
            drag=hover=wheelField=-1;
            infoFrames=calibrating=0;
            bank.setEditingAlt(false);
        }else if(settingAlt&&state.bypass){
            closeEditor(false);
            settingAlt=false;drag=hover=wheelField=-1;
            bank.setEditingAlt(false);
        }else if(settingAlt&&p!=next){
            // Keep only this editor's pending toe adjustments. Host automation
            // on base knobs and on untouched ALT controls continues to follow.
            auto merged=next;
            for(auto field:{&Params::altSide,&Params::altOct,&Params::altInMs,&Params::altOutMs})
                if(draft.*field!=p.*field)merged.*field=draft.*field;
            if(draft.altReverse!=p.altReverse)merged.altReverse=draft.altReverse;
            draft=merged;
            altSide=jlimit(-1.f,1.f,next.side+draft.altSide);
            altCut=jlimit(160.f,16000.f,next.lpf*std::exp2(draft.altOct));
        }
        if((editing==0&&p.hi!=next.hi)||(editing==6&&p.sync!=next.sync)
           ||(editing==8&&!next.sync))closeEditor(false);
        p=next;
        live=state;
        bpm=state.bpm;
        live.bpm=external>0?external:bpm;
        // The host supplies an absolute ALT state. Use the spare MIDI source
        // to mirror that state without fabricating local mouse or space presses.
        if(alt.toggleMode()!=p.altToggle||active!=alt.active()){
            alt.input(AltSwitch::Midi,false);
            alt.cancel();alt.setToggle(p.altToggle);
            if(active){
                alt.input(AltSwitch::Midi,true);
                if(p.altToggle)alt.input(AltSwitch::Midi,false);
            }
        }
        live.alt=settingAlt?previewToe:baseAlt();
        bank.changed();refreshControls();repaint();
    }

    void setAudioStatus(bool active,float hostBpm,float inputPeak,float outputPeak,const Meter& m){
        const float nextBpm=std::isfinite(hostBpm)&&hostBpm>0?hostBpm:0;
        if(active!=audioActive||nextBpm!=external){
            if(nextBpm>0&&editing==8)closeEditor(false);
            audioActive=active;external=nextBpm;
            live.bpm=external>0?external:bpm;
            repaint();
        }
        pendingInput=std::max(pendingInput,inputPeak);
        pendingOutput=std::max(pendingOutput,outputPeak);
        pendingMeter=m;
    }
    void notice(String s){info=s;infoFrames=90;repaint();}
    bool isInterestedInFileDrag(const StringArray& files) override {
        return !settingAlt && files.size()==1 && files[0].endsWithIgnoreCase(".rmpreset");
    }
    void fileDragEnter(const StringArray&,int,int)override{highlightDrop=true;repaint();}
    void fileDragExit(const StringArray&)override{highlightDrop=false;repaint();}
    void filesDropped(const StringArray& files,int,int)override{
        highlightDrop=false;
        if(!isInterestedInFileDrag(files))return;
        if(bank.auditionFile(File(files[0]))){
            popup(false);
            notice(String::fromUTF8("试听中  ·  按 SAVE 才写入所选 PC"));
        }
        else notice(String::fromUTF8("预设无效，原音色已保留"));
    }
    void refreshControls(){
        bank.setVisible(!gliss&&!waveOpen);
        envButton.setVisible(!gliss&&!settingAlt&&!waveOpen);
        waveArrow.setVisible(!gliss);
        waveArrow.setEnabled(!settingAlt);
        waveArrow.setToggleState(waveOpen,dontSendNotification);
        envButton.setToggleState(envOpen,dontSendNotification);
        for(auto* dest:destinations){
            dest->setVisible(envOpen&&envButton.isVisible());
            dest->setToggleState(p.*(dest->field),dontSendNotification);
        }
        rateButton.setEnabled(!p.sync);
        for(auto* wave:waves){
            wave->setVisible(!gliss);
            wave->setEnabled(!settingAlt);
            wave->setToggleState(p.wave==wave->shape,dontSendNotification);
        }
    }
    void update(){
        refreshControls();
        // One path for LOAD, file audition and local panel edits.
        // A mode change releases the old gesture before publishing the new sound.
        alt.setToggle(p.altToggle);
        live.alt=(settingAlt?previewToe:alt.active())&&!live.bypass;
        live.bpm=external>0?external:bpm;
        if(onEdit)onEdit();
        repaint();
    }
    void changed(){
        if(settingAlt) {
            // Keep the exact relative offsets if the clamped targets were left alone.
            draft.altSide=(altSide==jlimit(-1.f,1.f,p.side+p.altSide))?p.altSide:altSide-p.side;
            draft.altOct=(altCut==jlimit(160.f,16000.f,p.lpf*std::exp2(p.altOct)))?p.altOct:std::log2(altCut/p.lpf);
        }
        bank.changed();update();
    }
    void altInput(AltSwitch::Source source,bool pressed){
        const bool previous=alt.active();
        alt.input(source,pressed,!live.bypass&&!settingAlt);
        if(previous!=alt.active())update();
    }
    void releaseMouse(){altInput(AltSwitch::Mouse,false);}
    void releaseSpace(){altInput(AltSwitch::Space,false);}
    void clearMomentary(){releaseMouse();releaseSpace();}
    void selectAltMode(bool toggle){
        if(settingAlt||toggle==p.altToggle)return;
        p.altToggle=toggle;
        changed();
        notice(String::fromUTF8(toggle?"TOGGLE  ·  按一次开启，再按一次返回":"MOM  ·  按住开启，松开返回"));
    }
    void bypass(bool on){
        live.bypass=on;
        if(on){alt.cancel();if(settingAlt) finishAlt(false);}
        update();
    }
    void finishAlt(bool commit){
        if(!settingAlt) return;
        closeEditor(commit);
        if(commit)p=draft;
        drag=hover=-1;
        settingAlt=false;bank.setEditingAlt(false);changed();
    }
    void showWave(bool open){
        if(waveOpen==open)return;
        if(open)showEnv(false);
        closeEditor(true);
        waveOpen=open;drag=hover=wheelField=-1;infoFrames=0;
        refreshControls();repaint();
    }
    void showEnv(bool open){
        if(envOpen==open)return;
        if(open)showWave(false);
        if(editing==11)closeEditor(true);
        envOpen=open;wheelField=-1;
        drag=hover=-1;infoFrames=0;
        refreshControls();
        repaint();
    }
    void startAlt(){
        showWave(false);showEnv(false);
        if(live.bypass){notice(String::fromUTF8("先关闭 BYPASS 再试听终点"));return;}
        draft=p; previewToe=true; drag=hover=-1; infoFrames=0;
        altSide=jlimit(-1.f,1.f,p.side+p.altSide);
        altCut=jlimit(160.f,16000.f,p.lpf*std::exp2(p.altOct));
        settingAlt=true;bank.setEditingAlt(true);update();
    }
    void popup(bool on){
        if(on){showWave(false);showEnv(false);}
        gliss=on;refreshControls();drag=-1;hover=-1;repaint();
    }
    float value(int i) const {
        switch(i){
            case 0:return p.hi?p.hiHz:p.loHz;
            case 1:return (settingAlt?altSide:p.side)*100;
            case 2:return p.mix*100;
            case 3:return settingAlt?altCut:p.lpf;
            case 4:return p.touch*100;
            case 5:return p.level;
            case 6:return p.sync?p.beats:p.seconds;
            case 7:return p.width;
            case 9:return settingAlt?draft.altInMs:p.altInMs;
            case 10:return settingAlt?draft.altOutMs:p.altOutMs;
            case 11:return p.touchMemory*100;
            case 12:return p.waveCurve*100;
            case 13:return p.waveSym*100;
            case 14:return p.waveFold*100;
            default:return bpm;
        }
    }
    float norm(int i,float v) const {
        switch(i){
            case 0:return p.hi?std::log(v/18)/std::log(2400.f/18):std::log(v/.5f)/std::log(90.f);
            case 1:case 4:return .5f+v*.005f;
            case 2:return .01f*v;
            case 3:return std::log(v/160)/std::log(100.f);
            case 5:return (v+30)/36.f;
            case 6:return p.sync?(4-std::log2(v))/6:std::log(50/v)/std::log(500.f);
            case 9:case 10:return std::log(std::max(5.f,v)/5.f)/std::log(800.f);
            case 11:case 14:return .01f*v;
            case 12:return .5f+.005f*v;
            case 13:return (v-10)/80;
            default:return .5f*(v-1);
        }
    }
    void setNorm(int i,float v,bool snap=true) {
        v=jlimit(0.f,1.f,v);
        if(snap && (i==1||i==4||i==2)&&std::abs(v-.5f)<.012f)v=.5f;
        switch(i) {
            case 0: if(p.hi)p.hiHz=18*std::pow(2400.f/18,v);else p.loHz=.5f*std::pow(90.f,v);break;
            case 1: (settingAlt?altSide:p.side)=v*2-1;break;
            case 2: p.mix=v;break;
            case 3: (settingAlt?altCut:p.lpf)=160*std::pow(100.f,v);break;
            case 4: p.touch=v*2-1;break;
            case 5:p.level=(snap&&std::abs(36*v-30)<.32f)?0:36*v-30;break;
            case 6:if(p.sync)p.beats=std::exp2(4-std::round(6*v));else p.seconds=50/std::pow(500.f,v);break;
            case 7:p.width=1+2*v;break;
            case 9:case 10:case 11:case 12:case 13:case 14:{
                if(i<=10&&!settingAlt)return;
                if(i==11&&(!envOpen||settingAlt))return;
                if(i>=12&&!waveOpen)return;
                float* const fields[]={&draft.altInMs,&draft.altOutMs,&p.touchMemory,
                                       &p.waveCurve,&p.waveSym,&p.waveFold};
                float& field=*fields[i-9];
                const float next=i<=10?std::round(5.f*std::pow(800.f,v)):
                    std::round(i==12?200*v-100:i==13?10+80*v:100*v)/100.f;
                if(field==next)return;
                field=next;break;
            }
            default:return;
        }
        changed();
    }
    static String number(float v,int n=2){
        auto s=String(v,n);return s.containsChar('.')?s.trimCharactersAtEnd("0").trimCharactersAtEnd("."):s;
    }
    String caption(int i) const {
        float v=value(i);
        switch(i){
            case 0:return String(v,v<10?2:1)+" Hz";
            case 1:return std::abs(v)<.5?"RING":(v<0?"DOWN ":"UP ")+String(roundToInt(std::abs(v)));
            case 2:return String(roundToInt(v))+"%";
            case 3:return v>=1000?String(v/1000,2)+" kHz":String(roundToInt(v))+" Hz";
            case 4:return (v>=.5f?"+":"")+String(roundToInt(v));
            case 5:return (v>=.05f?"+":"")+String(v,1)+" dB";
            case 6:return p.sync?number(v)+" beat"+(v==1?String():"s"):String(v,v<1?2:1)+" s/oct";
            case 9:case 10:return String(roundToInt(v))+" ms";
            case 12:return (v>0?"+":"")+String(roundToInt(v));
            case 11:case 13:case 14:return String(roundToInt(v))+"%";
            default:return String::fromUTF8("±")+number(v)+" oct";
        }
    }
    Box readout(int i) const {
        if(i<6)return {cx[i]-171,cy[i]+96,342,50};
        if(i==8)return {800,433,178,46};
        if(i==11)return {696,305,148,59};
        if(i>=12)return {995,363.f+(i-12)*99,154,66};
        if(i>=9)return {994,575.f+81*(i-9),160,62};
        return {726.f,i==6?492.f:599.f,230,64};
    }
    void enter(int i){
        closeEditor(true);editing=i;wheelField=-1;
        editor.setBounds(readout(i).toNearestInt());
        originalEntry=number(value(i),4);
        editor.setText(originalEntry,false);
        editor.setVisible(true);editor.toFront(true);
        if(isShowing())editor.grabKeyboardFocus();
        editor.selectAll();
    }
    void closeEditor(bool commit){
        if(editing<0)return;
        int i=editing;editing=-1;
        auto s=editor.getText().trim().toUpperCase().replaceCharacter(0x2212,'-');
        editor.setVisible(false);
        if(!commit||s.isEmpty()||s==originalEntry)return;
        float v=0;
        if(i==0 && p.hi && s[0]>='A' && s[0]<='G') {
            int offset[]={9,11,0,2,4,5,7}; int k=offset[s[0]-'A'];
            int start=1;
            if(s[1]=='#'){k++;start++;}else if(s[1]=='B'){k--;start++;}
            auto octave=s.substring(start);
            auto digits=octave.substring(octave.startsWithChar('-')?1:0);
            if(digits.isEmpty()||!digits.containsOnly("0123456789"))return;
            v=440*std::exp2((k-9)/12.f+octave.getFloatValue()-4);
        } else {
            // Parse a complete number and its optional unit. JUCE's getFloatValue
            // alone would silently turn a malformed paste into zero or a prefix.
            int end=(s.startsWithChar('-')||s.startsWithChar('+'))?1:0;
            auto digits=[&]{
                const int start=end;
                while(s[end]>='0'&&s[end]<='9')++end;
                return end-start;
            };
            int count=digits();
            if(s[end]=='.'){++end;count+=digits();}
            if(!count)return;
            if(s[end]=='E'){
                ++end;
                if(s[end]=='-'||s[end]=='+')++end;
                if(!digits())return;
            }
            v=s.substring(0,end).getFloatValue();
            const auto unit=s.substring(end).trim();
            if(unit.isNotEmpty()){
                if(i==0||i==3){
                    if(unit=="K"||unit=="KHZ")v*=1000;
                    else if(unit!="HZ")return;
                }else if(i==9||i==10){
                    if(unit=="S")v*=1000;
                    else if(unit!="MS")return;
                }else if(i==5){if(unit!="DB")return;}
                else if(i==6){
                    if(p.sync?(unit!="BEAT"&&unit!="BEATS"):(unit!="S"&&unit!="S/OCT"))return;
                }else if(i==7){if(unit!="OCT")return;}
                else if(i==8){if(unit!="BPM")return;}
                else if(unit!="%")return;
            }
        }
        if(!std::isfinite(v))return;
        if(i==8){bpm=jlimit(20.f,320.f,v);update();return;}
        if(i==0||i==3||i==6)v=std::max(.001f,v);
        setNorm(i,norm(i,v),false);
    }
    void drawKnob(Graphics& g,int i){
        const float x=cx[i],y=cy[i],v=norm(i,value(i)),angle=(v-.5f)*4.712389f;
        const bool disabled=settingAlt && i!=1 && i!=3;
        Graphics::ScopedSaveState state(g);
        if(disabled)g.beginTransparencyLayer(.37f);
        if(i!=4&&!(i==1&&envOpen))text(g,names[i],knobTitle(i),54,settingAlt?orange:ink);
        drawDial(g,i,x,y,v,angle);
        if(editing!=i&&!(envOpen&&i==1))text(g,caption(i),readout(i),42,settingAlt?orange:teal,true);
        if(disabled)g.endTransparencyLayer();
    }
    void drawDial(Graphics& g,int i,float x,float y,float v,float angle){
        // Only the dial, scale marks and modulation arc shrink. Keep the drag target unchanged.
        Graphics::ScopedSaveState state(g);
        g.addTransform(AffineTransform::scale(knobScale,knobScale,x,y));
        for(int t=0;t<=16;t++){
            auto a=(t/16.f-.5f)*4.712389f;
            float c=std::cos(a),s=std::sin(a),r=(t%4==0?124:119);
            g.setColour(ink); g.drawLine(x+110*s,y-110*c,x+r*s,y-r*c,t%4==0?4:3);
        }
        if(i==1||i==4){
            text(g,String::fromUTF8("−"),{x-132,y+63,42,50},43);
            text(g,"+",{x+90,y+63,42,50},43);
        }
        if(hover==i||drag==i){
            g.setColour(orange);g.drawEllipse(x-105,y-105,210,210,3);
        }
        if((i==1||i==3||(i==0&&p.touchFreq&&meter.freq>0))&&audioActive&&!live.bypass){
            float end=i==0?norm(i,meter.freq):i==1?norm(i,meter.side*100):norm(i,meter.lpf);
            if(std::abs(v-end)>.002f) {
                Path arc; float a=(jlimit(0.f,1.f,end)-.5f)*4.712389f;
                arc.addCentredArc(x,y,104,104,0,std::min(a,angle),std::max(a,angle),true);
                g.setColour(orange);g.strokePath(arc,PathStrokeType(7));
            }
        }
        for(int s=0;s<12;++s){
            g.setColour(ink.withAlpha(.039f));g.fillEllipse(x-95-s,y-88-s,190+2*s,190+2*s);
        }
        if(knob.isValid()){
            g.setOpacity(1.f);
            g.setImageResamplingQuality(Graphics::highResamplingQuality);
            g.drawImageTransformed(knob,AffineTransform::translation(-98,-98).rotated(angle).translated(x,y));
        } else {
            g.setColour(ink);g.fillEllipse(x-97,y-97,194,194);g.setColour(ivory);
            g.drawLine(x+36*sin(angle),y-36*cos(angle),x+89*sin(angle),y-89*cos(angle),12);
        }
    }
    void top(Graphics& g){
        if(art.isValid())g.drawImage(art,6,19,386,42,21,8,576,62);
        else text(g,"R I N G   M O D",{0,0,404,78},42);
        g.setColour(ink);g.fillRect(18,77,W-36,4);
        button(g,{418,15,122,50},"GLISS",p.mode!=0,34);
        button(g,{540,15,117,50},"",false,34);
        const float labelOffset=canReverse()?-3.f:0.f;
        if(p.mode){
            const float arrowX=568+3*labelOffset;
            const bool follow=canReverse()&&(settingAlt?draft:p).altReverse&&!live.bypass;
            float dir=audioActive?meter.direction:(p.down?-1.f:1.f)*(live.alt?-1.f:1-2*live.pedal);
            if(follow&&std::abs(dir)<.045f) {
                g.setColour(orange);g.drawLine(arrowX-11,40,arrowX+11,40,4);
            }else arrow(g,arrowX,40,11,follow?dir<0:p.down,follow&&((dir<0)!=p.down)?orange:teal);
        }
        text(g,modes[p.mode],{p.mode?578.f+labelOffset:540.f,14,p.mode?74.f:117.f,51},p.mode==2?25.f:31.f,teal);
        if(p.mode&&meter.glide>.001f&&!live.bypass){g.setColour(orange);g.fillRect(544,60,107,5);}
        button(g,{656,15,52,50},"");
        g.setColour(ink);g.drawLine(671,35,682,46,4);g.drawLine(682,46,693,35,4);
        button(g,{728,15,85,50},"LO",!p.hi);
        button(g,{813,15,85,50},"HI",p.hi);
        // Keep the selected waveform visible underneath the dimmed modal backdrop.
        if(gliss){
            Graphics::ScopedSaveState save(g);
            g.setOrigin(waveArrow.getPosition());
            waveArrow.paintButton(g,false,false);
        }
        if(gliss)for(auto* wave:waves){
            Graphics::ScopedSaveState save(g);
            g.setOrigin(wave->getPosition());
            wave->paintButton(g,false,false);
        }
    }
    void levelBar(Graphics& g,float x,float v){
        float a=jlimit(0.f,1.f,1+Decibels::gainToDecibels(v)/54.f);
        for(int i=0;i<22;i++){
            g.setColour(a*22>i?(i>=21?orange:(i>=18?sun:Colour(0xff94cec0))):Colour(0xff34504c));
            g.fillRoundedRectangle(x+6*i,977,4.5f,17,1);
        }
    }
    inline static const Box altModeBounds{580,846,260,56};
    static constexpr float altSplit=689;
    void drawAltMode(Graphics& g){
        Graphics::ScopedSaveState state(g);
        if(settingAlt) g.beginTransparencyLayer(.38f);
        g.setColour(dark);g.fillRoundedRectangle(altModeBounds,9);
        g.setColour(ivory.withAlpha(.78f));g.drawRoundedRectangle(altModeBounds,9,2);
        auto mom=altModeBounds.withRight(altSplit);
        auto toggle=altModeBounds.withLeft(altSplit);
        bool t=alt.toggleMode();
        g.setColour(ivory);g.fillRoundedRectangle((t?toggle:mom).reduced(4),5);
        text(g,"MOM",mom,28,t?ivory:dark);
        text(g,"TOGGLE",toggle,28,t?dark:ivory);
        if(settingAlt) g.endTransparencyLayer();
    }
    void bottom(Graphics& g){
        g.setColour(teal);g.fillRect(0,pedalsY,W,statusY-pedalsY);
        button(g,{24,840,185,68},"BYPASS",live.bypass,36,true);
        g.setColour(ink);g.fillEllipse(234,852,42,42);
        g.setColour(live.bypass?Colour(0xff53534b):sun);g.fillEllipse(239,857,32,32);
        if(!live.bypass){g.setColour(light);g.fillEllipse(247,864,16,16);}
        for(int i=0;i<2;i++){
            Path a;
            for(int j=0;j<=508;j+=2){
                float y=874+std::sin((j-80)*.02474f+(meter.pedal*2.f))*(i?1:-1)*(27+meter.strength*9);
                if(j==0)a.startNewSubPath(306,y);else a.lineTo(306+j*(244.f/508),y);
            }
            g.setColour(i?orange:light);g.strokePath(a,PathStrokeType(4));
        }
        drawAltMode(g);
        text(g,settingAlt?"DONE":"SET ALT",{856,840,175,68},33,settingAlt?sun:ivory);
        button(g,{1048,840,128,68},"ALT",live.alt,38,true);
        if(live.alt){g.setColour(sun);g.drawRoundedRectangle(1048,840,128,68,7,3);}
        float position=audioActive?meter.pedal:(live.alt?1:live.pedal);
        if(position>.001f){g.setColour(sun);g.fillRoundedRectangle(1048,920,128*position,5,2);}
        g.setColour(Colour(0xff0d2828));g.fillRect(0,statusY,W,H-statusY);
        text(g,"IN",{14,statusY,49,76},25,inputHotFrames?sun:light,true);levelBar(g,66,input);
        text(g,"OUT",{205,statusY,64,76},25,clipFrames?sun:light,true);levelBar(g,274,output);
        String status=audioActive?String::fromUTF8("RING MOD  ·  0.1.16"):String::fromUTF8("等待宿主音频");
        if(hover>=0&&hover<6)status=String::fromUTF8(advice[hover]);
        if(settingAlt) {
            status=String::fromUTF8("点浅色空白或 DONE 确认  ·  Esc 取消");
            if(hover==9||hover==10)status=String::fromUTF8("全程 5–4000 ms  ·  拖动或点读数输入  ·  双击复位");
        }
        if(envOpen||(envButton.isVisible()&&envButton.isMouseOver()))status=envHint();
        for(auto* wave:waves)if(wave->isVisible()&&wave->isMouseOver()&&wave->isEnabled())status=wave->getButtonText();
        if(waveArrow.isVisible()&&waveArrow.isMouseOver())status=String::fromUTF8("点箭头调节波形");
        if(waveOpen){
            int i=editing>=12?editing:drag>=12?drag:hover;
            if(std::abs(p.side)>.995f)status=String::fromUTF8("把 SIDE 调回 RING 听波形变化");
            else if(i==12)status=String::fromUTF8("改变波峰的弯曲程度");
            else if(i==13)status=String::fromUTF8("改变对称性 · 方波可调脉宽");
            else if(i==14)status=String::fromUTF8("折回波峰，增加泛音");
            else status=String::fromUTF8("双击滑轨复位 · 点数字输入");
        }
        if(overAlign)status=String::fromUTF8(live.alignDry?"已对齐并联干声":"并联干声时打开 ALIGN");
        if(infoFrames>0)status=info;
        if(calibrating)status=String::fromUTF8("请用平常最重的力度弹一下  ·  ")+String(1+calibrating/30);
        if(clipFrames&&audioActive)status=String::fromUTF8(live.bypass?
            "OUT  ·  软限幅，请降低输入":"OUT  ·  软限幅，请降低 LEVEL");
        if(inputHotFrames&&audioActive)status=String::fromUTF8("IN  ·  请降低输入增益");
        text(g,status,statusBounds,25,(clipFrames||inputHotFrames)?sun:ivory);
        button(g,calBounds,"CAL",calibrating!=0,26);
        if(live.alignDry){
            g.setColour(sun);g.fillRoundedRectangle(alignBounds,7);
            text(g,"ALIGN",alignBounds,26,ink);
        }else button(g,alignBounds,"ALIGN",false,26);
        const String tempo=number(live.bpm,1)+" BPM";
        text(g,tempo,{1048,962,145,48},25,external>0?sun:ivory,true);
    }
    bool hasRelease()const{return p.touchLPF||p.touchFreq||p.touchSide;}
    String envHint()const{
        if(envOpen&&(hover==11||drag==11||editing==11))
            return String::fromUTF8(hasRelease()?"数值越大，恢复越慢":"RELEASE 只影响 FREQ、SIDE 和 LPF");
        if(p.touch==0)return String::fromUTF8("ENV 居中 · 转动旋钮调节力度");
        StringArray targets;
        for(auto* dest:destinations){
            if(!(p.*(dest->field)))continue;
            if(dest==&rateButton&&(!p.mode||p.sync))continue;
            targets.add(dest->getButtonText());
        }
        if(targets.isEmpty()&&p.touchRate)
            return String::fromUTF8(p.sync?"SYNC 已开 · 滑音保持匀速":"请先开启 GLISS");
        if(targets.isEmpty())return String::fromUTF8("点选 ENV 要控制的参数");
        return String::fromUTF8("ENV → ")+targets.joinIntoString(" + ")+(p.sync?String::fromUTF8("  ·  SYNC"):String{});
    }
    static constexpr float rail=619.f, travel=343.f;
    inline static const Box altPanel{408,486,760,262};
    inline static const Box envTitle=knobTitle(4).withX(cx[4]-80).withWidth(175);
    inline static const Box envPanel{332,156,536,299};
    inline static const Box glissPanel{89,91,1022,600};
    static constexpr float memoryRail=362, memoryTravel=476, memoryY=401;
    static float sliderPosition(int i,float x){
        if(i>=12)return (x-shapeX)/shapeTravel;
        return i==11?(x-memoryRail)/memoryTravel:(x-rail)/travel;
    }
    inline static const Box auditionRange{430,506,222,51},reverseAlt{878,506,268,51},reverseGliss{673,120,292,55};
    bool canReverse() const {return p.mode==1||p.mode==2;}
    void drawReverse(Graphics& g,Box b,bool enabled){
        bool ok=canReverse();
        if(!ok)g.beginTransparencyLayer(.52f);
        button(g,b,"",ok&&enabled);
        Colour c=ok&&enabled?ivory:teal;
        arrow(g,b.getX()+28,b.getCentreY(),10,false,c);
        arrow(g,b.getX()+48,b.getCentreY(),10,true,c);
        text(g,"ALT REVERSE",b.withTrimmedLeft(63).withTrimmedRight(10),30,c);
        if(!ok)g.endTransparencyLayer();
    }
    void changeReverse(){
        if(!canReverse()){notice(String::fromUTF8("ALT REVERSE 只在 GLISS 的 AUTO 和 PLUCK 中可用"));return;}
        auto& patch=settingAlt?draft:p;
        patch.altReverse=!patch.altReverse;
        changed();
    }
    void drawAltPanel(Graphics& g) {
        const Box& b=altPanel;
        g.setColour(teal.withAlpha(.10f));g.fillRoundedRectangle(b,19);
        g.setColour(teal);g.drawRoundedRectangle(b,19,3);
        auto left=auditionRange.withWidth(114);
        button(g,left,"BASE",!previewToe,30);
        button(g,auditionRange.withLeft(left.getRight()),"ALT",previewToe,30);
        text(g,canReverse()?String("GLISS / ")+modes[p.mode]:String("AUTO / PLUCK"),
             {654,505,209,52},27,canReverse()?teal:teal.withAlpha(.67f),true,Justification::centredRight);
        drawReverse(g,reverseAlt,draft.altReverse);
        g.setColour(teal.withAlpha(.53f));g.fillRect(430,571,716,2);
        for(int i=9;i<=10;++i){
            auto r=readout(i);
            const float y=r.getCentreY(),x=rail+travel*norm(i,value(i));
            bool hot=hover==i||drag==i;
            text(g,i==9?"ALT IN":"ALT OUT",{430,y-31,166,62},35,ink,false,Justification::centredLeft);
            g.setColour(teal.withAlpha(.25f));g.fillRoundedRectangle(rail,y-4,travel,8,4);
            g.setColour(teal);g.fillRoundedRectangle(rail,y-4,x-rail,8,4);
            g.setColour(hot?orange:teal);g.fillEllipse(x-18,y-18,36,36);
            g.setColour(light);g.fillEllipse(x-6,y-6,12,12);
            if(editing!=i)text(g,caption(i),r,34,hot?orange:teal,true);
        }
    }
    void drawEnv(Graphics& g){
        const auto& b=envPanel;
        g.setColour(ink.withAlpha(.24f));g.fillRoundedRectangle(b.translated(0,7),18);
        g.setColour(teal);g.fillRoundedRectangle(b,18);
        Path pointer;pointer.addTriangle(cx[4]-20,b.getBottom()-1,cx[4]+20,b.getBottom()-1,cx[4],envTitle.getY()-1);
        g.fillPath(pointer);
        text(g,"RELEASE",{362,305,295,59},36,light,false,Justification::centredLeft);
        if(editing!=11)text(g,caption(11),readout(11),36,sun,true);
        if(hasRelease()&&audioActive&&!live.bypass&&meter.memory>.002f&&p.touch!=0){
            g.setColour(orange);g.fillRoundedRectangle(362,361,174*meter.memory,5,2);
        }
        const auto x=memoryRail+memoryTravel*p.touchMemory;
        g.setColour(ivory.withAlpha(.32f));g.fillRoundedRectangle(memoryRail,memoryY-4,memoryTravel,8,4);
        g.setColour(sun);g.fillRoundedRectangle(memoryRail,memoryY-4,x-memoryRail,8,4);
        g.setColour(hover==11||drag==11?sun:light);g.fillEllipse(x-18,memoryY-18,36,36);
        g.setColour(dark);g.fillEllipse(x-6,memoryY-6,12,12);
    }
    void drawWave(Graphics& g){
        g.setColour(ink.withAlpha(.37f));g.fillRect(0,80,W,pedalsY-80);
        g.setColour(ink.withAlpha(.38f));g.fillRoundedRectangle(wavePanel.translated(0,9),20);
        g.setColour(teal);g.fillRoundedRectangle(wavePanel,20);
        Path tip;tip.addTriangle(1136,96,1170,96,1155,70);g.fillPath(tip);
        for(auto* wave:waves)if(wave->shape==p.wave)
            text(g,wave->getButtonText(),{379,103,472,67},41,light,false,Justification::centredLeft);
        g.setColour(ivory.withAlpha(.55f));g.drawRoundedRectangle(waveReset,9,2);
        text(g,"RESET",waveReset,28,light);

        const Box scope{378,179,765,153};
        g.setColour(Colour(0xff092726));g.fillRoundedRectangle(scope,10);
        g.setColour(light.withAlpha(.12f));
        for(int j=1;j<8;++j){
            auto x=scope.getX()+scope.getWidth()*j/8;
            g.drawLine(x,scope.getY(),x,scope.getBottom(),1.6f);
        }
        g.drawLine(scope.getX(),scope.getCentreY(),scope.getRight(),scope.getCentreY(),2);
        if(waveTrace.isEmpty()||!WaveShape::matches(shownWave,p)||shownWave.hi!=p.hi||
           shownWave.hiHz!=p.hiHz||shownWave.loHz!=p.loHz){
            shownWave=p;waveTrace.clear();
            std::array<float,385> data;
            Voice::preview(p,data.data(),int(data.size()));
            float peak=1.f;
            for(auto y:data)peak=std::max(peak,std::abs(y));
            for(size_t j=0;j<data.size();++j){
                float x=scope.getX()+9+(scope.getWidth()-18)*j/(data.size()-1);
                float y=scope.getCentreY()-data[j]*60/peak;
                if(j==0)waveTrace.startNewSubPath(x,y);else waveTrace.lineTo(x,y);
            }
        }
        g.setColour(sun);g.strokePath(waveTrace,PathStrokeType(4.8f,PathStrokeType::curved,PathStrokeType::rounded));
        static constexpr const char* labels[]={"CURVE","SYM","FOLD"};
        for(int i=12;i<=14;++i){
            auto r=readout(i);
            const auto y=r.getCentreY(),x=shapeX+shapeTravel*norm(i,value(i));
            const auto origin=shapeX+(i==14?0.f:shapeTravel*.5f);
            text(g,labels[i-12],{380,y-33,201,66},36,light,false,Justification::centredLeft);
            g.setColour(ivory.withAlpha(.28f));g.fillRoundedRectangle(shapeX,y-4,shapeTravel,8,4);
            if(i!=14)g.fillRect(origin-1.5f,y-15,3.f,30.f);
            g.setColour(sun);g.fillRoundedRectangle(std::min(origin,x),y-4,std::abs(origin-x),8,4);
            g.setColour(hover==i||drag==i?sun:light);g.fillEllipse(x-18,y-18,36,36);
            g.setColour(dark);g.fillEllipse(x-6,y-6,12,12);
            if(editing!=i)text(g,caption(i),r,35,sun,true);
        }
    }
    void drawGliss(Graphics& g){
        g.setColour(ink.withAlpha(.49f));g.fillAll();
        g.setColour(ink.withAlpha(.5f));g.fillRoundedRectangle(glissPanel.translated(0,12),22);
        g.setColour(ivory);g.fillRoundedRectangle(glissPanel,22);
        text(g,"G L I S S",{133,111,292,70},56,ink,false,Justification::centredLeft);
        for(int i=0;i<3;i++){
            auto c=i==1?orange:teal;
            ColourGradient grad(c.withAlpha(0.f),386,0,c.withAlpha(0.f),625,0,false);
            grad.addColour(.38,c);grad.addColour(.62,c);g.setGradientFill(grad);
            g.drawLine(386,139+(p.down?-17:17)+i*10,625,139+(p.down?17:-17)+i*10,4);
        }
        drawReverse(g,reverseGliss,p.altReverse);
        text(g,String::fromUTF8("×"),{1009,104,79,80},60);
        text(g,"TRIGGER",{129,186,150,40},28,teal,false,Justification::centredLeft);
        g.setColour(teal);g.fillRect(274,205,801,3);
        for(int i=0;i<4;i++)button(g,{125+i*237.5f,233,237.5f,78},modes[i],p.mode==i,43);
        text(g,"DIRECTION",{129,349,340,78},39,ink,false,Justification::centredLeft);
        for(int i=0;i<2;i++){
            float x=467+304*i;bool active=(int(p.down)==i);
            button(g,{x,350,304,72},"",active);
            arrow(g,x+75,386,17,i,active?light:ink);
            text(g,i?"DOWN":"UP",{x+102,350,161,72},39,active?light:ink);
        }
        if(p.sync&&editing!=8)text(g,(external>0?"HOST  ":"")+number(live.bpm,1)+" BPM",
                      {742,433,311,46},27,teal,true,Justification::centredRight);
        for(int i=6;i<=7;i++){
            float y=i==6?524:631;
            text(g,i==6?"RATE":"WIDTH",{129,y-38,210,76},40,ink,false,Justification::centredLeft);
            g.setColour(ink);g.fillRoundedRectangle(347,y-3,346,6,3);
            g.setColour(teal);g.fillEllipse(347+346*norm(i,value(i))-19,y-19,38,38);
            if(editing!=i) text(g,caption(i),readout(i),33,teal,true);
        }
        button(g,{959,493,117,62},"SYNC",p.sync,30);
    }
    void paint(Graphics& g) override {
        g.fillAll(paper);
        if(art.isValid()){
            for(int y=0;y<pedalsY;y+=150)for(int x=0;x<W;x+=146)g.drawImage(art,x,y,146,150,446,260,146,150);
        }
        top(g);
        for(int i=0;i<(settingAlt?4:6);i++) if(g.clipRegionIntersects(knobArea(i)))drawKnob(g,i);
        if(settingAlt)drawAltPanel(g);
        if(envOpen)drawEnv(g);
        bottom(g);
        if(waveOpen)drawWave(g);
        if(gliss)drawGliss(g);
        if(highlightDrop){g.setColour(orange);g.drawRect(getLocalBounds(),9);}
    }
    void mode(int next){p.mode=next;if(next!=0)p.lastMode=next;changed();}
    void popupClick(float x,float y){
        if(reverseGliss.contains(x,y)){changeReverse();return;}
        if(!glissPanel.contains(x,y)||(y<190&&x>1002)){popup(false);return;}
        if(y>230&&y<314&&x>125&&x<1075){mode(int((x-125)/237.5f));return;}
        if(y>343&&y<428&&x>467&&x<1075){p.down=x>771;changed();return;}
        if(p.sync&&external<=0&&y>428&&y<485&&x>762){enter(8);return;}
        if(x>958 && x<1080 && y>488 && y<561){p.sync=!p.sync;changed();return;}
        for(int i=6;i<=7;i++){
            if(readout(i).contains(x,y)){enter(i);return;}
            if(std::abs(y-(i==6?524:631))<39&&x>322&&x<720){
                drag=i; setNorm(i,(x-347)/346);return;
            }
        }
    }
    int which(float x,float y)const{
        if(waveOpen){
            for(int i=12;i<=14;++i)
                if(readout(i).contains(x,y)||(x>shapeX-24&&x<shapeX+shapeTravel+24&&std::abs(y-readout(i).getCentreY())<38))return i;
            return -1;
        }
        if(!settingAlt&&envTitle.contains(x,y))return -1;
        if(envOpen&&envPanel.contains(x,y)){
            return readout(11).contains(x,y)||
                (x>memoryRail-23&&x<memoryRail+memoryTravel+23&&std::abs(y-memoryY)<35)?11:-1;
        }
        if(envOpen&&readout(1).contains(x,y))return -1;
        if(settingAlt)for(int i=9;i<=10;i++)
            if(x>rail-23&&x<readout(i).getRight()+6&&std::abs(y-readout(i).getCentreY())<35)return i;
        for(int i=0;i<6;i++)
            if((!settingAlt||i==1||i==3)&&Box(cx[i]-173,cy[i]-158,346,310).contains(x,y))return i;
        return -1;
    }
    void press(float x,float y,bool twice=false,bool right=false){
        closeEditor(true);drag=wheelField=-1;
        if(gliss){popupClick(x,y);return;}
        if(!settingAlt&&y<79&&x>=waveX&&x<waveArrow.getRight()){
            if(x>=waveArrow.getX())showWave(!waveOpen);
            else {
                showEnv(false);
                p.wave=waves[int(x-waveX)/waveWidth]->shape;
                changed();
            }
            return;
        }
        if(waveOpen){
            if(waveReset.contains(x,y)){
                p.waveCurve=p.waveFold=0;p.waveSym=.5f;changed();return;
            }
            // The unshaded performance buttons stay live during sound design.
            if(!wavePanel.contains(x,y)&&!(y>=pedalsY&&y<statusY&&(x<227||x>1038))){
                showWave(false);
                if(y<pedalsY)return;
            }
        }
        if(envButton.isVisible()&&envTitle.contains(x,y)){
            showEnv(!envOpen);return;
        }
        if(envOpen&&!envPanel.contains(x,y)&&which(x,y)!=4){
            showEnv(false);
            if(y>=156&&y<pedalsY)return;
        }
        if(y>=statusY+2){
            if(alignBounds.expanded(6,11).contains(x,y)){
                if(!right){
                    live.alignDry=!live.alignDry;
                    update();
                    notice(String::fromUTF8(live.alignDry?"已对齐并联干声":"已恢复原干声相位"));
                }
            }else if(calBounds.expanded(6,11).contains(x,y)){
                if(right){calibrating=0;live.reference=.25f;notice(String::fromUTF8("已恢复默认拨弦灵敏度"));update();}
                else if(!audioActive)notice(String::fromUTF8("请先在宿主开启音频"));
                else {measured=0;calibrating=90;}
            }
            return;
        }
        if(y>=pedalsY){
            if(x<227)bypass(!live.bypass);
            else if(altModeBounds.expanded(6,9).contains(x,y))selectAltMode(x>=altSplit);
            else if(x>1038)altInput(AltSwitch::Mouse,true);
            else if(x>856){if(settingAlt) finishAlt(true);else startAlt();}
            return;
        }
        if(y<79&&!settingAlt){
            if(x>=418&&x<540)mode(p.mode==0?p.lastMode:0);
            else if(x>=540&&x<656&&p.mode){p.down=!p.down;changed();}
            else if(x>=540&&x<709)popup(true);
            else if(x>=728&&x<=900){p.hi=x>=813;changed();}
            return;
        }
        if(settingAlt){
            if(auditionRange.contains(x,y)){previewToe=x>=auditionRange.getX()+114;update();return;}
            if(reverseAlt.contains(x,y)){changeReverse();return;}
        }
        int i=which(x,y);
        if(i<0){
            if(settingAlt&&!altPanel.contains(x,y))finishAlt(true);
            return;
        }
        if(readout(i).contains(x,y)){enter(i);return;}
        if(i>=9){
            if(twice)setNorm(i,norm(i,i==9?140.f:i==10?200.f:i==13?50.f:0.f));
            else {drag=i;setNorm(i,sliderPosition(i,x));}
            return;
        }
        if(twice){
            if(settingAlt){
                if(i==1)altSide=p.side;else altCut=p.lpf;
            }else{
                switch(i){
                    case 0:if(p.hi)p.hiHz=55;else p.loHz=4;break;
                    case 1:p.side=0;break;
                    case 2:p.mix=.32f;break;
                    case 3:p.lpf=1600;break;
                    case 4:p.touch=0;break;
                    case 5:p.level=0;break;
                }
            }
            changed();return;
        }
        drag=i;initial=norm(i,value(i));dragStart=x-y;
    }
    void mouseDown(const MouseEvent& e) override {
        grabKeyboardFocus();press(e.position.x,e.position.y,e.getNumberOfClicks()==2,e.mods.isPopupMenu());
    }
    void mouseDrag(const MouseEvent& e) override {
        if(drag<0)return;
        if(drag>=9)setNorm(drag,sliderPosition(drag,e.position.x));
        else if(drag>5)setNorm(drag,(e.position.x-347)/346);
        else {
            float delta=e.position.x-e.position.y;
            initial=jlimit(0.f,1.f,initial+(delta-dragStart)/(e.mods.isShiftDown()?3400.f:330.f));
            dragStart=delta;
            setNorm(drag,initial,!e.mods.isShiftDown());
        }
    }
    void mouseUp(const MouseEvent&) override {
        drag=-1;releaseMouse();
        if(onGestureEnd)onGestureEnd();
        repaint();
    }
    void mouseMove(const MouseEvent& e) override {
        int i=gliss?-1:which(e.x,e.y);
        if(wheelField!=i)wheelField=-1;
        if(hover!=i){hover=i;repaint();}
        const bool atAlign=!gliss&&alignBounds.expanded(6,11).contains(e.position);
        if(atAlign!=overAlign){overAlign=atAlign;repaint(statusBounds.toNearestInt());}
        const bool footer=(e.y>=pedalsY&&e.y<statusY)||atAlign||calBounds.expanded(6,11).contains(e.position);
        bool active=waveOpen?(hover>=12||waveReset.contains(e.position)||footer):
                    (hover>=0||gliss||e.y<79||footer||
                     (settingAlt&&(auditionRange.contains(e.position)||reverseAlt.contains(e.position))));
        setMouseCursor(active?MouseCursor::PointingHandCursor:MouseCursor::NormalCursor);
    }
    void mouseExit(const MouseEvent&) override {wheelField=-1;if(hover>=0||overAlign){hover=-1;overAlign=false;repaint();}}
    void mouseWheelMove(const MouseEvent& e,const MouseWheelDetails& w)override{
        if(gliss||editing>=0||w.isInertial)return;
        int i=which(e.position.x,e.position.y);
        if(i<0||w.deltaY==0){wheelField=-1;return;}
        const float delta=w.deltaY*(e.mods.isShiftDown()?.018f:.17f);
        if(i<9){wheelField=-1;setNorm(i,norm(i,value(i))+delta,false);return;}
        // A trackpad sends many deltas smaller than one displayed unit.
        if(wheelField!=i)wheelPosition=norm(i,value(i));
        wheelField=i;
        wheelPosition=jlimit(0.f,1.f,wheelPosition+delta);
        setNorm(i,wheelPosition,false);
    }
    bool keyPressed(const KeyPress& key) override{
        if(bank.editingName()||editing>=0)return false;
        if(key==KeyPress::escapeKey){
            if(gliss)popup(false);
            else if(waveOpen)showWave(false);
            else if(envOpen)showEnv(false);
            else if(settingAlt)finishAlt(false);
            return true;
        }
        if(key.getModifiers().isAnyModifierKeyDown())return false;
        if(!gliss&&!waveOpen&&!settingAlt&&drag<0&&(key==KeyPress::leftKey||key==KeyPress::rightKey))
            return bank.stepPreset(key==KeyPress::leftKey?-1:1);
        if(key==KeyPress::spaceKey){
            altInput(AltSwitch::Space,true);
            return true;
        }
        return false;
    }
    bool keyStateChanged(bool)override{
        if(alt.isDown(AltSwitch::Space)&&!KeyPress::isKeyCurrentlyDown(KeyPress::spaceKey)){releaseSpace();return true;}
        return false;
    }
    void timerCallback()override{
        if(onPoll)onPoll();
        if(alt.isDown(AltSwitch::Space)&&(!KeyPress::isKeyCurrentlyDown(KeyPress::spaceKey)||!hasKeyboardFocus(false)))
            releaseSpace();
        if(alt.isDown(AltSwitch::Mouse)&&!ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown())
            releaseMouse();
        const float a=pendingInput,b=pendingOutput;
        pendingInput=pendingOutput=0;
        bool refresh=infoFrames>0||clipFrames>0||inputHotFrames>0||calibrating>0||input>1.e-4f||output>1.e-4f
                     ||a>1.e-4f||b>1.e-4f;
        input=std::max(a,input*.82f);output=std::max(b,output*.82f);
        infoFrames=std::max(0,infoFrames-1);
        inputHotFrames=a>=.999f?25:std::max(0,inputHotFrames-1);
        clipFrames=b>.94f?25:std::max(0,clipFrames-1);
        if(calibrating>0&&!audioActive){
            calibrating=0;
            notice(String::fromUTF8("校准中断  ·  保留上次灵敏度"));
        }else if(calibrating>0){
            measured=std::max(a,measured);
            if(!--calibrating){
                if(measured>.004f&&measured<.999f){live.reference=measured;notice(String::fromUTF8("拨弦力度已校准  ·  ")+String(Decibels::gainToDecibels(measured),1)+" dBFS");update();}
                else notice(String::fromUTF8("未校准  ·  检查输入是否过低或过载"));
            }
        }
        if(audioActive){
            const auto& m=pendingMeter;
            if(!gliss){
                if(p.touchFreq&&std::abs(m.freq-meter.freq)>.0001f)repaint(knobArea(0));
                if(std::abs(m.lpf-meter.lpf)>.02f)repaint(knobArea(3));
                if(std::abs(m.side-meter.side)>.0001f)repaint(knobArea(1));
                if(std::abs(m.glide-meter.glide)>.0001f||m.direction!=meter.direction)repaint(414,0,300,79);
                if(envOpen&&m.memory!=meter.memory)repaint(355,356,190,16);
            }
            // Idle DAW tracks may keep processing silence with an editor open.
            // Don't redraw the whole lower strip for identical meter snapshots.
            refresh=refresh||m.strength!=meter.strength||m.pedal!=meter.pedal;
            meter=m;
        }else if(meter.glide!=0||meter.pedal!=0||meter.strength!=0){meter={};repaint();}
        if(refresh&&!gliss)repaint(0,pedalsY,W,H-pedalsY);
    }
};
}
