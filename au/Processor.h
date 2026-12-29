#pragma once
#include "Parameters.h"
#include "Voice.h"
#include "Bank.h"
#include <mutex>
namespace rm::au {
// For a single writer and a single reader. Neither waits for the other.
template<typename T> struct Mailbox {
    T data[3]{};
    int writer=0,reader=1;
    std::atomic<int> middle{2};
    void publish(const T& x){
        data[writer]=x;
        writer=middle.exchange(writer|4,std::memory_order_acq_rel)&3;
    }
    const T& read(){
        if(middle.load(std::memory_order_acquire)&4)
            reader=middle.exchange(reader,std::memory_order_acq_rel)&3;
        return data[reader];
    }
};
struct Preview {bool enabled=false,toe=false;int recall=0;Params draft;};
struct Carrier {Params p;WaveShape shape;};
struct PatchCache {std::array<Params,128> patches{};std::array<bool,128> valid{};};
class Processor final: public juce::AudioProcessor {
    Voice voices[2];
    WaveShape shape;
    Params shapeKey;
    std::atomic<int> lastMode{3},generation{0},midiPC{-1};
    bool ccDown=false;
    double rate=48000;
    std::mutex metaLock; // state and UI only, never in render
    SlotInfo slot;
    std::array<juce::String,128> names{};
    PatchCache disk;
    Mailbox<PatchCache> cache;
    void setFromPC(int);
    void midi(const juce::uint8*,int);
    void process(juce::AudioBuffer<float>&,juce::MidiBuffer&,bool);
    void render(juce::AudioBuffer<float>&,int,int,float,bool);
    void store(const Sound&);
public:
    const juce::File library,resources;
    std::array<Parameter*,count> controls{};
    std::atomic<float> inputPeak{0},outputPeak{0},hostBpm{0};
    std::atomic<unsigned> blocks{0};
    Mailbox<Meter> meters;
    Mailbox<Preview> preview;
    Mailbox<Carrier> prepared;
    Processor();
    Processor(juce::File root,juce::File assets);
    Sound snapshot()const;
    void refreshCache(int pc=-1);
    SlotInfo metadata();
    void metadata(SlotInfo);
    void recallFromUI(const SlotInfo&);
    void rememberMode(int mode){lastMode.store(mode);}
    const juce::String getName()const override{return "Ring Mod";}
    void prepareToPlay(double,int) override;
    void releaseResources()override;
    void reset()override;
    bool isBusesLayoutSupported(const BusesLayout&)const override;
    void processBlock(juce::AudioBuffer<float>& a,juce::MidiBuffer& m)override {process(a,m,false);}
    void processBlockBypassed(juce::AudioBuffer<float>& a,juce::MidiBuffer& m)override{process(a,m,true);}
    juce::AudioProcessorParameter* getBypassParameter()const override{return controls[bypassIndex];}
    bool acceptsMidi()const override{return true;}
    bool producesMidi()const override{return false;}
    bool isMidiEffect()const override{return false;}
    double getTailLengthSeconds()const override{return .25;}
    bool hasEditor()const override{return true;}
    juce::AudioProcessorEditor* createEditor()override;
    int getNumPrograms()override{return 1;}
    int getCurrentProgram()override{return 0;}
    void setCurrentProgram(int)override{}
    const juce::String getProgramName(int)override{return "Ring Mod";}
    void changeProgramName(int,const juce::String&)override{}
    void getStateInformation(juce::MemoryBlock&)override;
    void setStateInformation(const void*,int)override;
};
}
