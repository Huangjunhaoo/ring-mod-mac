#include "Processor.h"
#include "Panel.h"
#include "Factory.h"
namespace rm::au {
using namespace juce;
class Editor final: public AudioProcessorEditor {
    Processor& source;
    ui::Panel panel;
    Sound last;
    std::array<bool,count> touched{};
    unsigned previousBlocks=0;
    int idleFrames=30;
    bool auditioning=false;
    void finish(){
        for(size_t i=0;i<count;++i)if(touched[i]){
            source.controls[i]->endChangeGesture();touched[i]=false;
        }
    }
    void poll(){
        const auto next=source.snapshot();
        const bool recalled=next.q.recall!=last.q.recall;
        if(recalled){
            finish();
            panel.bank.restoreSlotInfo(source.metadata());
        }
        panel.syncHost(next.p,next.q,recalled);
        last=next;
        if(auditioning&&!panel.settingAlt){source.preview.publish({});auditioning=false;}
        const auto ticks=source.blocks.load();
        idleFrames=ticks==previousBlocks?std::min(30,idleFrames+1):0;
        previousBlocks=ticks;
        panel.setAudioStatus(idleFrames<12,source.hostBpm.load(),
                             source.inputPeak.exchange(0),source.outputPeak.exchange(0),source.meters.read());
    }
    void publish(){
        Sound now{panel.p,panel.live};
        now.q.bpm=panel.bpm;
        now.q.alt=panel.baseAlt();
        const bool loaded=now.q.recall!=last.q.recall;
        const auto latest=source.snapshot();
        if(!loaded&&latest.q.recall!=last.q.recall){poll();return;}
        const bool resetAlt=loaded&&latest.p.altToggle!=now.p.altToggle;
        if(resetAlt)now.q.alt=false;
        if(loaded)finish();
        if(!WaveShape::matches(last.p,now.p)){
            source.prepared.publish({now.p,WaveShape::build(now.p)});
        }
        if(panel.settingAlt||auditioning){
            source.preview.publish({panel.settingAlt,panel.previewToe,now.q.recall,panel.draft});
            auditioning=panel.settingAlt;
        }
        for(size_t i=0;i<count;i++){
            const auto& spec=specs[i];
            // Presets own p.* only. The host or MIDI may have changed q.*
            // since our last poll. Only an ALT mode change releases ALT.
            if(loaded&&spec.id[0]=='q'&&!(i==altIndex&&resetAlt))continue;
            const float x=spec.read(now);
            if(!loaded&&spec.read(last)==x)continue;
            auto* param=source.controls[i];
            if(param->physical()==x)continue;
            if(!touched[i]){param->beginChangeGesture();touched[i]=true;}
            param->store(x);
            param->sendValueChangedMessageToListeners(param->getValue());
        }
        if(loaded||now.p.lastMode!=last.p.lastMode)source.rememberMode(now.p.lastMode);
        if(loaded){
            source.recallFromUI(panel.bank.slotInfo());
            now=source.snapshot();
            panel.syncHost(now.p,now.q,false);
            source.updateHostDisplay(AudioProcessor::ChangeDetails{}.withNonParameterStateChanged(true));
        }
        last=now;
        if(panel.drag<0)finish();
    }
public:
    Editor(Processor& p):AudioProcessorEditor(&p),source(p),
        panel(p.library,ImageCache::getFromFile(p.resources.getChildFile("panel-v3.png"))){
        // A first-time machine seeds only an absent folder. Existing empty
        // slots and all Standalone device/session files remain under user control.
        seedNewLibrary(p.library,p.resources.getChildFile("Examples"));
        source.refreshCache();
        addAndMakeVisible(panel);
        last=source.snapshot();
        panel.syncHost(last.p,last.q,true);
        panel.bank.restoreSlotInfo(source.metadata());
        // Ignore peak holds and block activity from before this view opened.
        previousBlocks=source.blocks.load();
        source.inputPeak.exchange(0);
        source.outputPeak.exchange(0);
        panel.onEdit=[this]{publish();};
        panel.onPoll=[this]{poll();};
        panel.onGestureEnd=[this]{finish();};
        panel.bank.onMetaChange=[this]{
            source.metadata(panel.bank.slotInfo());
            source.updateHostDisplay(AudioProcessor::ChangeDetails{}.withNonParameterStateChanged(true));
        };
        panel.bank.onDiskChange=[this](int pc){source.refreshCache(pc);};
        setResizable(true,false);
        setResizeLimits(ui::Panel::minimumWidth,433,1440,1229);
        getConstrainer()->setFixedAspectRatio(double(ui::Panel::W)/ui::Panel::H);
        setSize(ui::Panel::defaultWidth,486);
    }
    ~Editor()override{
        panel.clearMomentary();
        finish();source.preview.publish({});
        if(panel.bank.editingName()&&source.snapshot().q.recall==last.q.recall)
            source.metadata(panel.bank.slotInfo());
        panel.onPoll=nullptr;panel.onEdit=nullptr;panel.onGestureEnd=nullptr;
        panel.bank.onMetaChange=nullptr;panel.bank.onDiskChange=nullptr;
    }
    void paint(Graphics& g)override{g.fillAll(ui::dark);}
    void resized()override{
        const float scale=std::min(getWidth()/float(panel.W),getHeight()/float(panel.H));
        if(scale>0)panel.setTransform(AffineTransform::scale(scale).translated(
            .5f*(getWidth()-panel.W*scale),.5f*(getHeight()-panel.H*scale)));
    }
};
AudioProcessorEditor* Processor::createEditor(){return new Editor(*this);}
}
