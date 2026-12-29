#include "Processor.h"
#include "Panel.h"
#include <cstdio>
#include <stdexcept>
using namespace juce;
using namespace rm::au;
static void require(bool pass,const char* msg){
    if(!pass)throw std::runtime_error(msg);
}
static Parameter* param(Processor& p,const String& n){
    for(auto* x:p.controls)if(x->name==n)return x;
    throw std::runtime_error("parameter missing");
}
static void image(Component& e,const File& f){
    auto im=e.createComponentSnapshot(e.getLocalBounds());
    FileOutputStream stream(f);stream.setPosition(0);stream.truncate();
    require(PNGImageFormat{}.writeImageToStream(im,stream),"panel image");
}
static rm::ui::Panel& panel(AudioProcessorEditor& editor){
    auto* p=dynamic_cast<rm::ui::Panel*>(editor.getChildComponent(0));
    require(p&&p->art.isValid()&&p->knob.isValid(),"editor and artwork");
    return *p;
}
static void recallAndMeters(const File& root,const File& assets){
    Processor source(root,assets);
    source.prepareToPlay(48000,256);
    AudioBuffer<float> audio(2,256);MidiBuffer events;
    audio.clear();audio.setSample(0,0,1.f);
    source.processBlock(audio,events);
    require(source.inputPeak.load()==1.f&&source.outputPeak.load()>0,"closed editor accumulated peaks");
    std::unique_ptr<AudioProcessorEditor> editor(source.createEditor());
    auto& p=panel(*editor);
    p.timerCallback();
    require(!p.audioActive&&p.input==0&&p.output==0&&p.clipFrames==0,"ignore peaks and activity before opening");
    audio.clear();audio.setSample(0,0,.3f);
    source.processBlock(audio,events);p.timerCallback();
    require(p.audioActive&&p.input==.3f&&p.output>0,"fresh meter activity after opening");

    // No timer callbacks between host/MIDI updates and the panel actions below.
    param(source,"Bypass")->setValueNotifyingHost(1);
    param(source,"Expression")->setValueNotifyingHost(.3f);
    param(source,"ENV Reference")->setValueNotifyingHost(.42f);
    param(source,"Fallback Tempo")->setValueNotifyingHost(.6f);
    const auto live=source.snapshot().q;
    p.bank.programChange(0);
    const auto loaded=source.snapshot();
    require(source.metadata().active==0&&loaded.q.bypass&&loaded.q.pedal==live.pedal&&
            loaded.q.reference==live.reference&&loaded.q.bpm==live.bpm,"LOAD preserves live host values");
    require(p.live.bypass&&p.live.pedal==live.pedal&&p.live.reference==live.reference&&p.bpm==live.bpm,
            "LOAD immediately reflects host values");
    param(source,"Bypass")->setValueNotifyingHost(0);
    events.addEvent(MidiMessage::controllerEvent(1,64,127),0);
    events.addEvent(MidiMessage::controllerEvent(1,11,96),32);
    audio.clear();source.processBlock(audio,events);
    require(p.bank.stepPreset(1)&&source.metadata().active==1,"next MOM patch");
    const auto next=source.snapshot();
    require(!next.q.bypass&&next.q.alt&&p.baseAlt()&&next.q.pedal==96/127.f&&p.live.pedal==next.q.pedal,
            "next preserves MIDI hold and pedal between polls");
    p.bank.programChange(2);
    require(!source.snapshot().q.alt&&!p.baseAlt(),"MOM to Toggle releases ALT");
    param(source,"ALT")->setValueNotifyingHost(1);
    require(p.bank.auditionFile(assets.getChildFile("Examples/Nickel Pulse.rmpreset"))&&
            source.snapshot().q.alt&&p.baseAlt(),"file audition keeps same-mode Toggle");
    p.bank.programChange(0);
    require(!source.snapshot().q.alt&&!p.baseAlt(),"Toggle to MOM releases ALT");
    std::puts("PASS fresh meters, live host and MIDI values between polls, ALT hold and mode changes");
}
static void verifyPeakMeters(const File& root,const File& assets){
    Processor source(root,assets);
    source.prepareToPlay(48000,512);
    AudioBuffer<float> audio(2,512);MidiBuffer events;
    auto editor=std::unique_ptr<AudioProcessorEditor>(source.createEditor());
    auto& p=panel(*editor);
    param(source,"Mix")->setValueNotifyingHost(0);
    param(source,"Level")->setValueNotifyingHost(0); // -30 dB
    audio.clear();audio.setSample(0,0,1);
    source.processBlock(audio,events);p.timerCallback();
    require(p.inputHotFrames>0&&!p.clipFrames,"IN high while OUT is quiet");
    source.reset();
    param(source,"Level")->setValueNotifyingHost(1); // +6 dB
    for(int j=0;j<28;j++){
        audio.clear();
        for(int i=0;i<512;i++)audio.setSample(1,i,.8f*std::sin(2.*std::numbers::pi*(512*j+i)/48.));
        source.processBlock(audio,events);
        require(source.outputPeak.load()==audio.getMagnitude(0,512)&&source.outputPeak.load()<1,
                "OUT reports actual protected samples");
        p.timerCallback();
    }
    require(!p.inputHotFrames&&p.clipFrames>0,"OUT limited, IN below threshold");
    std::puts("PASS separate IN and OUT warnings, OUT follows the post-protection signal");
}
static void run(){
    auto cwd=File::getCurrentWorkingDirectory(),evidence=cwd.getChildFile("au/evidence/align016");
    auto assets=cwd.getChildFile("build-au/RingMod_artefacts/Release/AU/Ring Mod.component/Contents/Resources");
    auto root=cwd.getChildFile("build-au").getNonexistentChildFile("separate-library","",false);
    struct Cleanup{File path;~Cleanup(){path.deleteRecursively();}} cleanup{root};
    Processor source(root,assets);
    auto initial=source.snapshot();
    require(!root.exists()&&initial.p.mix==.78f&&source.metadata().name=="Low Tide","fresh scan is read only");
    for(auto* control:source.controls){
        const float original=control->physical();
        const auto factory=control->getDefaultValue();
        control->setValue(factory>.5f?0.f:1.f);
        control->setValue(factory);
        require(control->getValue()==factory&&control->physical()==original,"exact host default round trip");
    }
    std::puts("PASS all host defaults restore exact physical and normalized values");
    source.prepareToPlay(48000,128);
    AudioBuffer<float> audio(2,128);MidiBuffer events;audio.clear();
    MemoryBlock state;
    rm::Params sound;
    {
        std::unique_ptr<AudioProcessorEditor> editor(source.createEditor());
        auto& p=panel(*editor);
        require(p.p==initial.p&&p.bank.slotInfo().selected==2,"initial panel snapshot");
        require(root.getChildFile("Presets").getNumberOfChildFiles(File::findFiles)==6,"fresh library seed");
        source.processBlock(audio,events);p.timerCallback();
        image(*editor,evidence.getChildFile("Main.png"));
        require(!p.live.alignDry,"new instances start with original phase");
        p.press(p.alignBounds.getCentreX(),p.alignBounds.getCentreY());
        require(p.live.alignDry&&source.snapshot().q.alignDry&&p.p==initial.p&&p.calibrating==0,
                "ALIGN changes only dry routing");
        image(*editor,evidence.getChildFile("Align.png"));
        p.press(p.calBounds.getCentreX(),p.calBounds.getCentreY(),false,true);
        require(p.live.alignDry&&source.snapshot().q.alignDry,"CAL is independent");
        param(source,"Align Dry")->setValueNotifyingHost(0);
        p.timerCallback();require(!p.live.alignDry,"host alignment readback");
        param(source,"Align Dry")->setValueNotifyingHost(1);
        for(int i=0;i<6;++i){
            p.bank.programChange(i);
            require(source.metadata().active==i&&p.p==source.snapshot().p,"editor loads preset");
            require(p.live.alignDry&&source.snapshot().q.alignDry,"ALIGN survives PC between polls");
            rm::Params saved{};String title;
            require(rm::readSlot(root,i,saved,title)&&saved==p.p,"exact PC recall");
        }
        p.bank.programChange(4);p.infoFrames=0;
        p.showWave(true);
        p.press(650,495);p.drag=-1;p.onGestureEnd();
        require(p.waveOpen&&!p.envOpen&&p.p.waveSym==.2f,"SYM");
        p.setNorm(12,.71f);p.setNorm(13,.325f);p.setNorm(14,.29f);
        require(p.p==source.snapshot().p&&param(source,"Fold")->physical()==.29f,"UI to processor");
        image(*editor,evidence.getChildFile("Wave.png"));
        p.showWave(false);
        param(source,"Mix")->setValueNotifyingHost(.65f);
        p.timerCallback();require(p.p.mix==.65f,"automation readback");
        p.showEnv(true);p.freqButton.onClick();p.sideButton.onClick();p.setNorm(11,.6f);
        image(*editor,evidence.getChildFile("Env.png"));
        p.showEnv(false);
        auto* bar=p.bank.getChildComponent(0);
        auto* name=dynamic_cast<Label*>(bar->findChildWithID("presetName"));
        auto* save=dynamic_cast<Button*>(bar->findChildWithID("savePreset"));
        require(name&&save,"preset row");
        name->setText("Host Test",sendNotificationSync);save->onClick();
        require(!root.getChildFile("Presets/PC 004.rmpreset").loadFileAsString().containsIgnoreCase("align"),
                "AU routing is not a preset field");
        require(source.metadata().name=="Host Test","editor rename and save");
        sound=p.p;
        p.startAlt();p.setNorm(9,.57f);require(p.settingAlt&&source.snapshot().p==sound,"preview isolated");
        source.getStateInformation(state);
        p.finishAlt(false);
        p.setNorm(2,.21f);save->onClick();
        require(p.p!=sound,"disk preset changed after DAW save");
        source.setStateInformation(state.getData(),int(state.getSize()));p.timerCallback();
        require(p.p==sound&&!p.settingAlt&&p.bank.slotInfo().name=="Host Test","host restore beats disk");
        p.setAudioStatus(true,144,0,0,{});
        p.p.sync=true;p.changed();p.popup(true);
        p.popupClick(850,451);require(p.editing<0,"host locks manual BPM");
        p.popup(false);p.p=sound;p.changed();
        require(!root.getChildFile("Performance.json").exists()&&!root.getChildFile("Session.json").exists(),"no standalone settings");
        editor->setSize(900,768);require(p.getBoundsInParent().getWidth()>=899,"scaled panel");
        std::puts("PASS factory seed, shared 6 PCs, host-to-panel and panel-to-host edits, SYM, ENV, tempo, ALT preview, project restore");
    }
    recallAndMeters(root,assets);
    verifyPeakMeters(root,assets);
    Processor copy(root,assets);
    copy.setStateInformation(state.getData(),int(state.getSize()));
    require(copy.snapshot().p==sound&&copy.snapshot().q.alignDry,"closed editor new instance restore");
    for(int j=0;j<4;j++){
        std::unique_ptr<AudioProcessorEditor> e(copy.createEditor());
        auto& p=panel(*e);
        require(p.p==sound&&p.bank.slotInfo().name=="Host Test"&&p.live.alignDry,"reopen");
        p.startAlt();p.setNorm(9,.22f);
    }
    require(copy.snapshot().p==sound,"no ALT draft leakage");
    std::puts("PASS ALIGN button, CAL independence, UI/host sync, PC recall, preset isolation and reopening");
    require(!root.getChildFile("Performance.json").exists()&&!root.getChildFile("Session.json").exists()&&
            !root.getChildFile("devices.xml").exists(),"no standalone preferences written on close");
    events.addEvent(MidiMessage::programChange(1,4),64);source.processBlock(audio,events);
    require(source.snapshot().p.mix==.21f&&copy.snapshot().p.mix==sound.mix,"per instance isolation and refreshed MIDI preset cache");
    const auto target=root.getChildFile("Presets/PC 004.rmpreset");
    require(target.moveFileTo(root.getChildFile("moved.rmpreset")),"isolate missing slot");
    {
        Processor missing(root,assets);
        missing.setStateInformation(state.getData(),int(state.getSize()));
        std::unique_ptr<AudioProcessorEditor> e(missing.createEditor());
        require(panel(*e).p==sound&&!target.exists(),"missing PC file never replaces session");
        param(missing,"ALT")->setValueNotifyingHost(1);
        param(missing,"Bypass")->setValueNotifyingHost(1);
        param(missing,"Bypass")->setValueNotifyingHost(0);
        require(!missing.snapshot().q.alt,"host bypass clears ALT");
        param(missing,"GLISS")->setValueNotifyingHost(1);
        param(missing,"GLISS")->setValueNotifyingHost(0);
        require(missing.snapshot().p.lastMode==3,"GLISS remembers automated mode");
        param(missing,"Sym")->setValueNotifyingHost(.5f);
        require(missing.snapshot().p.waveSym==.5f,"exact neutral SYM");
    }
    std::puts("PASS editor close and reopen, missing/changed preset independence, no session writes, refreshed MIDI PC cache");
}
int main(){
    ScopedJuceInitialiser_GUI gui;
    try{run();return 0;}catch(const std::exception& e){std::fprintf(stderr,"FAIL %s\n",e.what());return 2;}
}
