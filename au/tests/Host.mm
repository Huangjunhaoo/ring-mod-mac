// clang++ -std=c++20 -arch arm64 -mmacosx-version-min=12.0 -O2 -fobjc-arc au/tests/Host.mm -framework Cocoa -framework AudioToolbox -o build-au/host
// build-au/host [absolute/path/to/Ring Mod.component] [--list] [--mono-stereo] [--levels] [--align] [--legacy]
// Path uses process-local registration. Omit it to check the system registrar.
// No preset writes, editor, audio device or transport application required.
#import <Cocoa/Cocoa.h>
#import <AudioUnit/AUCocoaUIView.h>
#import <AudioToolbox/AudioToolbox.h>
#import <CommonCrypto/CommonDigest.h>
#include "../../src/Voice.h"
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <cmath>
#include <array>
#include <map>
#include <string>
#include <vector>
namespace {
using Samples=std::vector<float>;
void need(OSStatus status,const char* stage){
    if(status){std::fprintf(stderr,"FAIL %s (OSStatus %d)\n",stage,int(status));std::exit(1);}
}
void check(bool ok,const char* stage){
    if(!ok){std::fprintf(stderr,"FAIL %s\n",stage);std::exit(2);}
}
AudioComponent component(const char* path){
    AudioComponentDescription desc{'aumf','RmG1','ChCk',0,0};
    AudioComponent c=nullptr;
    if(path){
        NSBundle* bundle=[NSBundle bundleWithPath:@(path)];
        check(bundle&&[bundle load],"load specified component");
        NSDictionary* spec=[bundle.infoDictionary[@"AudioComponents"] firstObject];
        check([spec[@"type"] isEqual:@"aumf"]&&[spec[@"subtype"] isEqual:@"RmG1"]&&
            [spec[@"manufacturer"] isEqual:@"ChCk"],"component description");
        CFBundleRef cf=CFBundleGetBundleWithIdentifier((__bridge CFStringRef)bundle.bundleIdentifier);
        check(cf&&spec[@"factoryFunction"],"component factory name");
        auto f=(AudioComponentFactoryFunction)CFBundleGetFunctionPointerForName(cf,(__bridge CFStringRef)spec[@"factoryFunction"]);
        check(f,"component factory function");
        c=AudioComponentRegister(&desc,(__bridge CFStringRef)spec[@"name"],[spec[@"version"] unsignedIntValue],f);
    }else c=AudioComponentFindNext(nullptr,&desc);
    check(c,"locate aumf RmG1 ChCk");
    UInt32 version=0;need(AudioComponentGetVersion(c,&version),"component version");
    std::printf("aumf RmG1 ChCk v%u.%u.%u, %s\n",version>>16,(version>>8)&255,version&255,path?path:"system registration");
    check(version>=0x10e&&version<=0x110,"expected 0.1.14 to 0.1.16");
    return c;
}
struct Source {
    unsigned pos=0;
    double fs=48000,bpm=120;
    unsigned mask=3;
    int beatsCalled=0;
    const Samples* samples=nullptr;
    unsigned origin=0;
    float sample(int i) const{
        if(samples)return samples->at(size_t(i)-origin);
        const double t=i/fs;
        return float(.11*std::sin(6.283185307179586*719*t)+.035*std::sin(6.283185307179586*1573*t));
    }
    static OSStatus pull(void* ctx,AudioUnitRenderActionFlags*,const AudioTimeStamp*,UInt32,UInt32 n,AudioBufferList* list){
        auto& src=*static_cast<Source*>(ctx);
        for(UInt32 j=0;j<list->mNumberBuffers;j++){
            auto& b=list->mBuffers[j];auto* p=static_cast<float*>(b.mData);
            if(!p||b.mNumberChannels!=1||b.mDataByteSize<4*n)return kAudio_ParamError;
            for(UInt32 i=0;i<n;i++)p[i]=(src.mask&(1u<<j))?src.sample(int(i+src.pos)):0.f;
            b.mDataByteSize=n*4;
        }
        return noErr;
    }
    static OSStatus beat(void* ctx,Float64* ppq,Float64* bpm){
        auto& src=*static_cast<Source*>(ctx);++src.beatsCalled;
        if(ppq)*ppq=src.pos/src.fs*src.bpm/60.;
        if(bpm)*bpm=src.bpm;
        return noErr;
    }
    static OSStatus transport(void* ctx,Boolean* playing,Boolean* changed,Float64* position,Boolean* looping,Float64* start,Float64* end){
        auto& src=*static_cast<Source*>(ctx);
        if(playing)*playing=true;if(changed)*changed=false;if(position)*position=src.pos;
        if(looping)*looping=false;if(start)*start=0;if(end)*end=0;
        return noErr;
    }
};
struct Parameter {AudioUnitParameterID id;float min,max;};
struct Host {
    AudioUnit au=nullptr;
    Source input;
    UInt32 channels;
    std::map<std::string,Parameter> params;
    Host(AudioComponent c,int fs=48000,int in=1,int out=1):channels(out){
        input.fs=fs;
        need(AudioComponentInstanceNew(c,&au),"instantiate");
        UInt32 maxSlice=2048;
        need(AudioUnitSetProperty(au,kAudioUnitProperty_MaximumFramesPerSlice,0,0,&maxSlice,sizeof(maxSlice)),"max slice");
        for(auto scope:{kAudioUnitScope_Input,kAudioUnitScope_Output}){
            UInt32 n=scope==kAudioUnitScope_Input?UInt32(in):channels;
            AudioStreamBasicDescription fmt{double(fs),kAudioFormatLinearPCM,kAudioFormatFlagIsFloat|kAudioFormatFlagIsNonInterleaved|kAudioFormatFlagsNativeEndian|kAudioFormatFlagIsPacked,4,1,4,n,32,0};
            need(AudioUnitSetProperty(au,kAudioUnitProperty_StreamFormat,scope,0,&fmt,sizeof(fmt)),"stream format");
        }
        AURenderCallbackStruct callback{Source::pull,&input};
        need(AudioUnitSetProperty(au,kAudioUnitProperty_SetRenderCallback,kAudioUnitScope_Input,0,&callback,sizeof(callback)),"render callback");
        HostCallbackInfo host{};host.hostUserData=&input;host.beatAndTempoProc=Source::beat;host.transportStateProc=Source::transport;
        need(AudioUnitSetProperty(au,kAudioUnitProperty_HostCallbacks,0,0,&host,sizeof(host)),"clock callbacks");
        UInt32 bytes=0;
        need(AudioUnitGetPropertyInfo(au,kAudioUnitProperty_ParameterList,0,0,&bytes,nullptr),"parameter list");
        std::vector<AudioUnitParameterID> ids(bytes/sizeof(AudioUnitParameterID));
        need(AudioUnitGetProperty(au,kAudioUnitProperty_ParameterList,0,0,ids.data(),&bytes),"parameter IDs");
        for(auto id:ids){
            AudioUnitParameterInfo info{};bytes=sizeof(info);
            need(AudioUnitGetProperty(au,kAudioUnitProperty_ParameterInfo,0,id,&info,&bytes),"parameter metadata");
            NSString* name=info.cfNameString?(__bridge NSString*)info.cfNameString:@(info.name);
            check(params.emplace(name.UTF8String,Parameter{id,info.minValue,info.maxValue}).second,"unique parameter names");
            if(info.cfNameString&&(info.flags&kAudioUnitParameterFlag_CFNameRelease))CFRelease(info.cfNameString);
        }
        need(AudioUnitInitialize(au),"initialize");
    }
    Host(const Host&)=delete;
    ~Host(){need(AudioUnitUninitialize(au),"uninitialize");need(AudioComponentInstanceDispose(au),"dispose");}
    Parameter param(const std::string& name) const{
        auto it=params.find(name);
        if(it==params.end()){std::fprintf(stderr,"missing parameter '%s'\n",name.c_str());std::exit(3);}
        return it->second;
    }
    float get(const std::string& name) const{
        auto p=param(name);float v=0;
        need(AudioUnitGetParameter(au,p.id,0,0,&v),"read parameter");
        check(std::isfinite(v)&&p.max>p.min&&v>=p.min-1.e-5&&v<=p.max+1.e-5,"legal parameter value");
        return (v-p.min)/(p.max-p.min);
    }
    void set(const std::string& name,float value){
        auto p=param(name);need(AudioUnitSetParameter(au,p.id,0,0,p.min+value*(p.max-p.min),0),"write parameter");
    }
    void bypass(UInt32 enabled){
        need(AudioUnitSetProperty(au,kAudioUnitProperty_BypassEffect,0,0,&enabled,sizeof(enabled)),"host bypass");
        UInt32 actual=0,bytes=sizeof(actual);
        need(AudioUnitGetProperty(au,kAudioUnitProperty_BypassEffect,0,0,&actual,&bytes),"read host bypass");
        check(actual==enabled,"host bypass readback");
    }
    void cc(int number,int value){need(MusicDeviceMIDIEvent(au,0xb0,number,value,0),"MIDI CC");}
    std::array<Samples,2> render(unsigned frames,unsigned mask=3){
        input.mask=mask;
        std::array<Samples,2> out{Samples(frames,0.f),Samples(frames,0.f)};
        static constexpr unsigned sizes[]={32,79,128,256,1024,64,2048,512,13};
        unsigned index=0;
        for(unsigned pos=0;pos<frames;){
            const unsigned n=std::min(frames-pos,sizes[index++%std::size(sizes)]);
            struct Stereo {UInt32 count; AudioBuffer buffers[2];};
            Stereo b{channels,{{1,n*4,out[0].data()+pos},{1,n*4,out[1].data()+pos}}};
            AudioTimeStamp ts{};ts.mSampleTime=input.pos;ts.mFlags=kAudioTimeStampSampleTimeValid;
            AudioUnitRenderActionFlags flags=0;
            need(AudioUnitRender(au,&flags,&ts,0,n,reinterpret_cast<AudioBufferList*>(&b)),"render");
            for(unsigned ch=0;ch<channels;ch++){
                auto* data=static_cast<float*>(b.buffers[ch].mData);
                check(data&&b.buffers[ch].mDataByteSize==4*n,"output buffer");
                for(unsigned i=0;i<n;i++){
                    check(std::isfinite(data[i])&&std::abs(data[i])<1.01f,"bounded finite output");
                    out[ch][pos+i]=data[i];
                }
            }
            pos+=n;input.pos+=n;
        }
        return out;
    }
};
double rms(const Samples& x,const Samples* other=nullptr,size_t start=0){
    double energy=0;
    for(size_t i=start;i<x.size();++i){
        double d=x[i]-(other?(*other)[i]:0.);
        energy+=d*d;
    }
    return std::sqrt(energy/(x.size()-start));
}
double residual(const Samples& x,const Samples& y,size_t start=0){return rms(x,&y,start);}
rm::Params lowTide(){
    rm::Params p;
    p.hiHz=110;p.side=1;p.mix=.78f;p.lpf=4600;p.touch=.16f;p.level=3.6f;
    p.altToggle=true;p.altSide=0;p.altOct=-1.25f;p.mode=p.lastMode=1;p.down=true;
    p.seconds=3;p.beats=8;p.width=2.55f;p.altInMs=800;p.altOutMs=1200;
    p.touchMemory=.45f;p.altReverse=true;
    return p;
}
void formats(AudioComponent c,int fs,bool dual){
    int frames=fs/3;
    Host mono(c,fs),stereo(c,fs,2,2),right(c,fs,2,2),silent(c,fs,2,2);
    double sec=0;UInt32 size=sizeof(sec);
    need(AudioUnitGetProperty(mono.au,kAudioUnitProperty_Latency,0,0,&sec,&size),"latency");
    auto m=mono.render(frames)[0];auto both=stereo.render(frames), r=right.render(frames,2), z=silent.render(frames,0);
    check(rms(m)>.005&&rms(both[0])>.005&&rms(r[1])>.005,"active channels");
    check(rms(z[0])<1e-8&&rms(z[1])<1e-8&&rms(r[0])<1e-8,"silence and right-only isolation");
    check(residual(both[0],both[1])<1e-7&&residual(both[0],m)<1e-7,"equal input channels match mono");
    if(dual){
        Host up(c,fs,1,2);auto copy=up.render(frames);
        check(residual(copy[0],copy[1])<1e-7&&residual(copy[0],m)<1e-7,"mono to stereo duplication");
    }
    rm::Voice voice;voice.prepare(fs);
    Samples x(frames),y(frames);for(int i=0;i<frames;i++)x[i]=mono.input.sample(i);
    voice.process(x.data(),y.data(),frames,lowTide(),{});
    double diff=residual(y,m);
    std::printf("%d Hz 1->1 2->2%s, silence/right-only OK, latency %.2f samples, RMS %.6f, Low Tide RMS difference %.9g\n",
                fs,dual?" 1->2":"",sec*fs,rms(m),diff);
    check(diff<1e-5,"PC002 vs shared standalone Voice");
}
void factoryPCs(AudioComponent c){
    NSArray* titles=@[@"Afterglow",@"Brass Bloom",@"Low Tide",@"Nickel Pulse",@"Wire Spring",@"Still Water"];
    for(int pc=0;pc<6;++pc){
        NSString* file=[NSString stringWithFormat:@"Examples/%@.rmpreset",titles[pc]];
        NSData* data=[NSData dataWithContentsOfFile:file];check(data!=nil,"example for PC validation");
        NSDictionary* dict=[NSJSONSerialization JSONObjectWithData:data options:0 error:nil];
        rm::Params p;
        #define READ(x) p.x=[dict[@#x] doubleValue]
        READ(loHz);READ(hiHz);READ(hi);READ(side);READ(mix);READ(lpf);READ(touch);READ(level);
        READ(altSide);READ(altOct);READ(altToggle);READ(altInMs);READ(altOutMs);READ(altReverse);
        READ(touchMemory);READ(mode);READ(lastMode);READ(down);READ(seconds);READ(sync);
        READ(beats);READ(width);READ(touchRate);
        #undef READ
        p.wave=[dict[@"square"] boolValue]?1:0;
        Host h(c,48000);
        need(MusicDeviceMIDIEvent(h.au,0xc0,pc,0,0),"MIDI PC");
        rm::Voice v;v.prepare(48000);
        rm::Play play;
        double maxDiff=0;
        for(int k=0;k<3;++k){
            if(k>0)h.cc(64,k==1?127:0);
            play.alt=k==1||(k==2&&p.altToggle);
            int offset=h.input.pos;
            auto y=h.render(16000)[0];Samples ref(y.size());
            for(int i=0;i<int(y.size());++i)ref[i]=h.input.sample(offset+i);
            v.process(ref.data(),ref.data(),int(ref.size()),p,play);
            maxDiff=std::max(maxDiff,residual(y,ref));
        }
        std::printf("PC %03d %s + ALT press/release: max segment RMS difference %.9g\n",pc,[titles[pc] UTF8String],maxDiff);
        check(maxDiff<1.e-6,"factory PC and ALT vs standalone core");
    }
}
void cocoa(AudioComponent c){
    [NSApplication sharedApplication];
    Host h(c);
    UInt32 n=0;
    need(AudioUnitGetPropertyInfo(h.au,kAudioUnitProperty_CocoaUI,0,0,&n,nullptr),"CocoaUI size");
    check(n>=sizeof(AudioUnitCocoaViewInfo),"Cocoa view class");
    std::vector<unsigned char> bytes(n);
    auto viewInfo=reinterpret_cast<AudioUnitCocoaViewInfo*>(bytes.data());
    need(AudioUnitGetProperty(h.au,kAudioUnitProperty_CocoaUI,0,0,viewInfo,&n),"CocoaUI");
    NSBundle* bundle=[NSBundle bundleWithURL:(__bridge NSURL*)viewInfo->mCocoaAUViewBundleLocation];
    Class cls=[bundle classNamed:(__bridge NSString*)viewInfo->mCocoaAUViewClass[0]];
    CFRelease(viewInfo->mCocoaAUViewBundleLocation);CFRelease(viewInfo->mCocoaAUViewClass[0]);
    check(cls!=Nil,"Cocoa AU class");
    h.set("Mix",.37f);
    for(int i=0;i<3;++i)@autoreleasepool{
        id<AUCocoaUIBase> factory=[[cls alloc]init];
        NSView* view=[factory uiViewForAudioUnit:h.au withSize:NSMakeSize(570,486)];
        check(view&&view.frame.size.width>=508&&view.frame.size.height>=432,"Cocoa editor creation");
        check(std::abs(h.get("Mix")-.37)<.0001,"Cocoa reopening preserves state");
        h.render(2048);
        std::printf("PASS Cocoa editor #%i %.0fx%.0f, state intact\n",i+1,view.frame.size.width,view.frame.size.height);
    }
}
void state(AudioComponent c){
    Host a(c),b(c);
    float original=b.get("Mix");
    a.set("Mix",.23f);a.set("Curve",.69f);a.set("Sym",.31f);a.set("Fold",.43f);
    a.set("Wave",2.f/3.f);a.set("Side",.5f);a.set("Sync",1.f);a.set("GLISS",0);
    check(std::abs(a.get("Mix")-.23)<.001&&b.get("Mix")==original,"independent parameter mutation");
    std::map<std::string,float> values;
    for(auto& kv:a.params)values[kv.first]=a.get(kv.first);
    CFPropertyListRef stored=nullptr;UInt32 bytes=sizeof(stored);
    need(AudioUnitGetProperty(a.au,kAudioUnitProperty_ClassInfo,0,0,&stored,&bytes),"save ClassInfo");
    check(stored,"valid ClassInfo");
    a.set("Mix",.95f);
    need(AudioUnitSetProperty(b.au,kAudioUnitProperty_ClassInfo,0,0,&stored,sizeof(stored)),"restore ClassInfo in another instance");
    check(std::abs(a.get("Mix")-.95f)<.001,"state restore isolation");
    for(auto& kv:values){
        float v=b.get(kv.first);
        if(std::abs(kv.second-v)>.0001f){std::fprintf(stderr,"ClassInfo mismatch %s %.9g vs %.9g\n",kv.first.c_str(),kv.second,v);std::exit(4);}
    }
    need(AudioUnitSetProperty(a.au,kAudioUnitProperty_ClassInfo,0,0,&stored,sizeof(stored)),"restore ClassInfo in source instance");
    CFRelease(stored);
    check(residual(a.render(12000)[0],b.render(12000)[0])<1e-6,"deterministic restore audio");
    std::printf("PASS two instances independent, ClassInfo round-trip %zu parameters and audio\n",values.size());
}
void controls(AudioComponent c){
    Host a(c),b(c);
    for(auto* h:{&a,&b}){h->set("Side",.5f);h->set("Mix",1.f);h->set("GLISS",0);}
    check(residual(a.render(6000)[0],b.render(6000)[0])<1.e-7,"paired instances start equal");
    a.set("Mix",0);auto dry=a.render(15000)[0],wet=b.render(15000)[0];
    check(residual(dry,wet,4000)>.005,"automated mix changes audio");
    a.set("Mix",1);a.set("Wave",1.f/3);a.set("Curve",.22f);a.set("Sym",.25f);a.set("Fold",.7f);
    check(residual(a.render(12000)[0],b.render(12000)[0],4000)>.001,"wave automation changes audio");
    a.bypass(1);b.bypass(1);
    auto x=a.render(15000)[0],y=b.render(15000)[0];
    check(rms(x)>.01&&residual(x,y,4000)<1.e-6,"host bypass delivers dry audio across patches");
    a.bypass(0);
    check(residual(a.render(12000)[0],b.render(12000)[0],4000)>.005,"host bypass disengages");
    std::puts("PASS automation changes MIX and wave, host bypass, bypass return");
}
void tempo(AudioComponent c){
    Host a(c),b(c);
    for(auto* h:{&a,&b}){
        h->input.bpm=90.;
        h->set("GLISS",1.f/3);h->set("GLISS Beats",.33333333f);h->set("Sync",1);h->set("Mix",1.f);
    }
    check(residual(a.render(12000)[0],b.render(12000)[0])<1.e-6,"paired tempo start");
    a.input.bpm=165;
    auto changed=a.render(24000)[0],steady=b.render(24000)[0];
    double diff=residual(changed,steady,1200);
    check(a.input.beatsCalled>0&&diff>.001,"tempo affects SYNC GLISS");
    std::printf("PASS 90 to 165 BPM, %d host queries, RMS change %.6f\n",a.input.beatsCalled,diff);
}
void midi(AudioComponent c){
    for(int cc:{11,64,67}){
        Host a(c),b(c);
        for(auto* h:{&a,&b}){
            h->set("GLISS",1);h->set("Mix",1.f);
            h->render(512);
        }
        a.cc(cc,127);
        auto affected=a.render(58000)[0],control=b.render(58000)[0];
        double diff=residual(affected,control,39000);
        std::printf("MIDI CC%d closed editor RMS change %.7g\n",cc,diff);
        check(diff>.0005,"MIDI controller reaches audio");
        a.cc(cc,0);a.render(2048);
    }
    Host a(c);
    a.set("Mix",.123f);
    a.render(4096);float before=a.get("Mix");
    need(MusicDeviceMIDIEvent(a.au,0xc0,0,0,0),"PC 000");
    a.render(2048);
    [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.15]];
    a.render(2048);
    float after=a.get("Mix");
    check(std::abs(before-after)>.01,"PC 000 should replace MIX sentinel");
    std::printf("PASS MIDI PC 000 without editor, normalized mix %.6f to %.6f\n",before,after);
}
#include "Levels.h"
#include "Alignment.h"
}
int main(int argc,char** argv){
 @autoreleasepool{
    std::setvbuf(stdout,nullptr,_IONBF,0);
    const char* path=nullptr;bool dual=false,list=false,levels=false,align=false,legacy=false;
    for(int i=1;i<argc;i++){
        const std::string arg=argv[i];
        if(arg=="--list")list=true;
        else if(arg=="--levels")levels=true;
        else if(arg=="--align")align=true;
        else if(arg=="--legacy")legacy=true;
        else if(arg=="--mono-stereo")dual=true;
        else if(!path&&arg.starts_with("/"))path=argv[i];
        else return 64;
    }
    auto c=component(path);
    if(levels)return levelChecks(c);
    if(align)return alignmentChecks(c);
    if(legacy)return legacyCheck(c);
    {
        Host h(c);
        for(const auto& [name,p]:h.params)
            std::printf("Parameter %-24s [%g,%g] normalized %.7g\n",name.c_str(),p.min,p.max,h.get(name));
        if(list)return 0;
        for(auto* k:{"Mix","GLISS","Sync","Wave","Curve","Sym","Fold","ALT","Level","Side","Range","LPF","GLISS Beats","Frequency HI","Frequency LO"})h.param(k);
    }
    for(int fs:{44100,48000,96000})formats(c,fs,dual);
    factoryPCs(c);
    state(c);
    controls(c);
    tempo(c);
    midi(c);
    cocoa(c);
    std::puts("PASS native AUv2 host checks, no audio hardware");
    return 0;
 }
}
