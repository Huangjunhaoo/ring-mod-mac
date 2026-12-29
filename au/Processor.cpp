#include "Processor.h"

namespace rm::au {
using namespace juce;
static_assert(std::atomic<float>::is_always_lock_free && std::atomic<int>::is_always_lock_free);
static File resourceDir(){
    return File::getSpecialLocation(File::currentExecutableFile).getParentDirectory().getSiblingFile("Resources");
}
Processor::Processor():Processor(File::getSpecialLocation(File::userApplicationDataDirectory)
    .getChildFile("Application Support/Chicken Chukka/Ring Mod 0.1.3"),resourceDir()){}

Processor::Processor(File root,File assets)
    :AudioProcessor(BusesProperties().withInput("Input",AudioChannelSet::stereo(),true)
                                      .withOutput("Output",AudioChannelSet::stereo(),true)),
     library(root),resources(assets) {
    refreshCache();
    Sound init;
    if(disk.valid[2]){
        init.p=disk.patches[2];slot={2,2,false,names[2]};
    }else slot={0,-1,true,"Init"};
    lastMode=init.p.lastMode;
    for(size_t i=0;i<count;i++){
        controls[i]=new Parameter(specs[i],init);
        addParameter(controls[i]);
        if(controls[i]->paramID=="p.mode")
            controls[i]->onHostChange=[this](float x){if(x>0)lastMode=int(x);};
        if(controls[i]->paramID=="p.altToggle")
            controls[i]->onHostChange=[this](float){controls[altIndex]->store(0);};
    }
    controls[bypassIndex]->onHostChange=[this](float x){if(x>0)controls[altIndex]->store(0);};
    setLatencySamples(Voice::latency());
}
void Processor::refreshCache(int index){
    // No file access from the render or MIDI paths, even without an editor.
    static const char* factory[]={"Afterglow","Brass Bloom","Low Tide","Nickel Pulse","Wire Spring","Still Water"};
    const bool fresh=!library.exists()&&!library.isSymbolicLink();
    std::lock_guard lock(metaLock);
    for(int i=0;i<128;++i){
        if(index>=0&&i!=index)continue;
        names[i].clear();
        disk.valid[i]=fresh
            ? i<6&&readPreset(resources.getChildFile("Examples").getChildFile(String(factory[i])+".rmpreset"),disk.patches[i],names[i])
            : readSlot(library,i,disk.patches[i],names[i]);
    }
    cache.publish(disk);
}
SlotInfo Processor::metadata(){
    std::lock_guard lock(metaLock);
    int pc=midiPC.load();
    if(pc>=0)return {pc,pc,false,names[pc]};
    return slot;
}
void Processor::metadata(SlotInfo s){
    std::lock_guard lock(metaLock);
    slot=std::move(s);midiPC=-1;
}
void Processor::recallFromUI(const SlotInfo& info){
    metadata(info);
    ++generation;
}
Sound Processor::snapshot()const{
    Sound s;
    s.q.recall=generation.load();
    for(auto* control:controls)control->spec.write(s,control->physical());
    s.p.lastMode=s.p.mode?s.p.mode:lastMode.load();
    return s;
}
void Processor::store(const Sound& s){
    for(auto* control:controls)control->store(control->spec.read(s));
    lastMode=s.p.lastMode;
}
void Processor::getStateInformation(MemoryBlock& out){
    const auto state=snapshot();
    const auto info=metadata();
    ValueTree tree("RingModAU");
    tree.setProperty("schema",1,nullptr);
    tree.setProperty("pc",info.selected,nullptr);
    tree.setProperty("active",info.active,nullptr);
    tree.setProperty("audition",info.audition,nullptr);
    tree.setProperty("name",info.name,nullptr);
    tree.setProperty("lastMode",state.p.lastMode,nullptr);
    for(const auto& spec:specs)
        tree.setProperty(spec.id,double(spec.read(state)),nullptr);
    MemoryOutputStream output(out,false);
    tree.writeToStream(output);
}
void Processor::setStateInformation(const void* data,int size){
    if(!data||size<=0||size>65536)return;
    const auto tree=ValueTree::readFromData(data,size_t(size));
    if(!tree.hasType("RingModAU")||int(tree["schema"])!=1||!tree["name"].isString()
       ||!tree["pc"].isInt()||!tree["active"].isInt()||!tree["audition"].isBool())return;
    SlotInfo info{int(tree["pc"]),int(tree["active"]),bool(tree["audition"]),tree["name"].toString()};
    if(info.selected<0||info.selected>=128||info.active< -1||info.active>=128||info.name.length()>64)return;
    Sound next;next.p.lastMode=int(tree["lastMode"]);
    if(next.p.lastMode<1||next.p.lastMode>3)return;
    for(const auto& spec:specs){
        // Older schema-1 projects predate Align Dry. Preserve their phase.
        if(&spec==&specs[alignIndex]&&!tree.hasProperty(spec.id))continue;
        auto v=tree[spec.id];
        if(!v.isDouble()&&!v.isInt())return;
        const float x=float(v);
        if(!std::isfinite(x)||x<spec.low||x>spec.high||
           (spec.discrete()&&spec.fromNormal(spec.toNormal(x))!=x))return;
        spec.write(next,x);
    }
    // A mouse or foot held while saving a project cannot be released on reopen.
    if(!next.p.altToggle||next.q.bypass)next.q.alt=false;
    store(next);
    metadata(info);
    ++generation;
}
bool Processor::isBusesLayoutSupported(const BusesLayout& buses)const{
    const auto in=buses.getMainInputChannelSet(),out=buses.getMainOutputChannelSet();
    return (in==AudioChannelSet::mono()&&(out==in||out==AudioChannelSet::stereo()))
        ||(in==AudioChannelSet::stereo()&&out==in);
}
void Processor::prepareToPlay(double sr,int){
    rate=sr;reset();
}
void Processor::reset(){
    for(auto& v:voices)v.prepare(rate);
    // A transport reset can discard the matching CC64 release. Do not
    // clear latched presets or an ALT value set by automation alone.
    if(ccDown&&!snapshot().p.altToggle)controls[altIndex]->store(0);
    inputPeak=0;outputPeak=0;hostBpm=0;ccDown=false;
}
void Processor::releaseResources(){inputPeak=0;outputPeak=0;hostBpm=0;}
void Processor::setFromPC(int pc){
    const auto& copy=cache.read();
    if(!isPositiveAndBelow(pc,128)||!copy.valid[pc])return;
    auto s=snapshot();
    if(s.p.altToggle!=copy.patches[pc].altToggle)s.q.alt=false;
    s.p=copy.patches[pc];
    store(s);
    midiPC=pc;
    ++generation;
}
void Processor::midi(const uint8* d,int n){
    if(n<2)return;
    const int type=d[0]&0xf0;
    if(type==0xc0){setFromPC(d[1]);return;}
    if(type!=0xb0||n<3)return;
    const bool down=d[2]>=64;
    auto* alt=controls[altIndex];
    switch(d[1]){
        case 11:controls[pedalIndex]->store((d[2]&127)/127.f);break;
        case 64:{
            const auto state=snapshot();
            if(!state.q.bypass&&down&&!ccDown)alt->store(state.p.altToggle?!state.q.alt:true);
            if(!down&&!state.p.altToggle)alt->store(0);
            ccDown=down;break;
        }
        case 67:controls[bypassIndex]->store(down);if(down)alt->store(0);break;
        case 120:case 121:case 123:ccDown=false;alt->store(0);controls[pedalIndex]->store(0);break;
        default:break;
    }
}
static void peak(std::atomic<float>& dst,float x){
    if(x>dst.load(std::memory_order_relaxed))dst.store(x,std::memory_order_relaxed);
}
void Processor::render(AudioBuffer<float>& audio,int first,int n,float bpm,bool bypassed){
    if(n<=0)return;
    auto [p,q]=snapshot();
    if(bpm>0)q.bpm=bpm;
    q.bypass=q.bypass||bypassed;
    const auto& audition=preview.read();
    if(audition.enabled&&audition.recall==q.recall&&!q.bypass){
        p.altSide=audition.draft.altSide;p.altOct=audition.draft.altOct;
        p.altInMs=audition.draft.altInMs;p.altOutMs=audition.draft.altOutMs;
        p.altReverse=audition.draft.altReverse;q.alt=audition.toe;
    }
    if(!WaveShape::matches(p,shapeKey)){
        const auto& ready=prepared.read();
        // Direct host automation may arrive without any editor. Build once per
        // change in fixed storage, sharing the coefficients across channels.
        shape=WaveShape::matches(p,ready.p)?ready.shape:WaveShape::build(p);
        shapeKey=p;
    }
    const int channels=std::min({2,getTotalNumInputChannels(),audio.getNumChannels()});
    float a=0,b=0;Meter strongest;
    for(int ch=0;ch<channels;ch++){
        float* samples=audio.getWritePointer(ch,first);
        for(int i=0;i<n;i++){
            float x=samples[i];
            samples[i]=std::isfinite(x)?std::clamp(x,-4.f,4.f):0.f;
            a=std::max(a,std::abs(samples[i]));
        }
        voices[ch].process(samples,samples,n,p,q,&shape);
        auto m=voices[ch].meter();
        if(!ch||m.strength>strongest.strength)strongest=m;
        for(int i=0;i<n;i++){
            float x=samples[i];if(!std::isfinite(x))x=0;
            if(std::abs(x)>.94f)x=std::copysign(.94f+.0599f*std::tanh((std::abs(x)-.94f)/.0599f),x);
            b=std::max(b,std::abs(x));
            samples[i]=x;
        }
    }
    if(channels==1&&audio.getNumChannels()>1)audio.copyFrom(1,first,audio,0,first,n);
    peak(inputPeak,a);peak(outputPeak,b);meters.publish(strongest);
}
void Processor::process(AudioBuffer<float>& audio,MidiBuffer& events,bool bypassed){
    ScopedNoDenormals noDenormals;
    float bpm=0;
    if(auto* playhead=getPlayHead())
        if(auto pos=playhead->getPosition())
            if(auto tempo=pos->getBpm();tempo&&std::isfinite(*tempo)&&*tempo>0)bpm=std::clamp(float(*tempo),20.f,320.f);
    hostBpm=bpm;
    const int frames=audio.getNumSamples();
    int cursor=0;
    for(const auto event:events){
        if(event.numBytes<2||((event.data[0]&0xf0)!=0xb0&&(event.data[0]&0xf0)!=0xc0))continue;
        const int at=std::clamp(event.samplePosition,cursor,frames);
        render(audio,cursor,at-cursor,bpm,bypassed);
        midi(event.data,event.numBytes);cursor=at;
    }
    render(audio,cursor,frames-cursor,bpm,bypassed);
    events.clear();++blocks;
}
}
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter(){return new rm::au::Processor;}
