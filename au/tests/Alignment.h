// Included by Host.mm after Levels.h. The external dry signal is delayed by
// the AU's reported latency, as it would be in a compensated parallel bus.
namespace alignment {
constexpr unsigned delay=47;
constexpr auto parameter="Align Dry";
Samples delayed(const Samples& x){
    Samples d(x.size());
    for(size_t j=delay;j<x.size();++j)d[j]=x[j-delay];
    return d;
}
void dry(Host& h,bool align){
    h.set(parameter,align?1.f:0.f);
    h.set("Mix",0);trimLevel(h,0);
}
void dryPaths(AudioComponent c,int fs){
    Samples x(12289);
    x[0]=.5f;
    unsigned seed=2467;
    for(size_t j=512;j<x.size();++j){
        seed=seed*1664525u+1013904223u;
        x[j]=(int(seed>>16)-32768)/131072.f;
    }
    const auto ref=delayed(x);
    Host a(c,fs),b(c,fs,1,2),r(c,fs,2,2);
    check(a.get(parameter)==0,"Align Dry defaults to original routing");
    for(auto* h:{&a,&b,&r}){
        h->input.samples=&x;
        dry(*h,true);
        double sec=0;UInt32 bytes=sizeof(sec);
        need(AudioUnitGetProperty(h->au,kAudioUnitProperty_Latency,0,0,&sec,&bytes),"latency");
        check(std::abs(sec*fs-delay)<1e-5,"no additional latency in aligned mode");
    }
    // Bypass must ignore live MIX and LEVEL, even across MIDI PC recalls.
    b.set("Mix",1);trimLevel(b,6);b.bypass(1);
    auto m=a.render(unsigned(x.size()))[0];
    auto s=r.render(unsigned(x.size()),2);
    check(m==ref&&s[1]==ref&&peakOf(s[0])==0,"aligned dry impulse, noise and stereo isolation");
    size_t off=0;
    for(int pc=0;pc<6;pc++){
        const unsigned frames=pc==5?unsigned(x.size()-off):619;
        need(MusicDeviceMIDIEvent(b.au,0xc0,pc,0,17),"PC while bypassed");
        auto y=b.render(frames);
        check(b.get(parameter)==1&&b.get("Bypass")==1,"PC retains dry routing and bypass");
        check(y[0]==y[1]&&std::equal(y[0].begin(),y[0].end(),ref.begin()+off),"bypassed PC preserves delay history");
        off+=frames;
    }
    need(AudioUnitReset(a.au,0,0),"reset aligned delay");
    a.input.samples=nullptr;
    check(peakOf(a.render(256,0)[0])==0&&a.get(parameter)==1,"reset clears history but retains routing");
    std::printf("PASS %d Hz impulse + noise, 1->1 / 1->2 / 2->2, latency 47, exact dry/bypass null across PCs\n",fs);
}
void tones(AudioComponent c){
    constexpr int fs=48000;
    Host old(c),now(c);
    old.bypass(1);now.bypass(1);now.set(parameter,1);
    for(int hz:{110,880}){
        Samples x(fs);
        for(int j=0;j<fs;j++)x[j]=.25*std::sin(2*std::numbers::pi*hz*j/fs);
        const auto ref=delayed(x);
        auto parallel=[&](Host& h){
            need(AudioUnitReset(h.au,0,0),"tone reset");
            h.input.samples=&x;h.input.origin=h.input.pos;
            auto y=h.render(fs)[0];h.input.samples=nullptr;
            for(int j=0;j<fs;j++)y[j]=.5f*(ref[j]+y[j]);
            return dB(rms(y,nullptr,fs/2)/rms(ref,nullptr,fs/2));
        };
        const double before=parallel(old),after=parallel(now);
        std::printf("%d Hz compensated 50:50 bypass, original %+.4f dB, aligned %+.4f dB\n",hz,before,after);
        check(before< -25&&std::abs(after)<1e-6,"original cancellation reproduced, aligned sum at unity");
    }
}
void presets(AudioComponent c){
    Host mixed(c),wet(c),wetAligned(c);
    mixed.set(parameter,1);wetAligned.set(parameter,1);
    auto x=plucks(48000,-18);x.resize(48000);
    const auto ref=delayed(x);
    for(int pc=0;pc<6;pc++){
        for(auto* h:{&mixed,&wet,&wetAligned}){
            need(MusicDeviceMIDIEvent(h->au,0xc0,pc,0,0),"recall PC");
            h->render(64,0);
            if(h!=&mixed)h->set("Mix",1);
            h->set("ALT",0);
            need(AudioUnitReset(h->au,0,0),"reset PC");
            h->input.samples=&x;h->input.origin=h->input.pos;
        }
        check(mixed.get(parameter)==1&&wet.get(parameter)==0&&wetAligned.get(parameter)==1,"independent PC routing");
        const double mix=mixed.get("Mix"),gain=std::pow(10.,(36.*mixed.get("Level")-30.)/20.);
        check(mix>0&&mix<1,"loaded factory blend");
        auto play=[&](Host& h){
            auto y=h.render(8192)[0];
            h.cc(64,127);
            auto tail=h.render(unsigned(x.size()-y.size()))[0];
            h.input.samples=nullptr;
            y.insert(y.end(),tail.begin(),tail.end());
            return y;
        };
        const auto actual=play(mixed),a=play(wet),b=play(wetAligned);
        check(rms(a)>.0001&&peakOf(a)<.94f&&peakOf(actual)<.94f,"linear range for wet comparison");
        Samples expected(x.size());
        for(size_t j=0;j<x.size();j++)expected[j]=float((1.-mix)*gain*ref[j]+mix*a[j]);
        const double wetError=residual(a,b),mixError=residual(actual,expected);
        std::printf("PC %03d incl ALT: full wet RMS difference %.9g, aligned mix vs delayed dry + original wet %.9g\n",pc,wetError,mixError);
        check(wetError<1e-7&&mixError<1e-7,"preserve wet processing and original MIX/LEVEL coefficients");
    }
}
void switchAndRestore(AudioComponent c){
    Host a(c),b(c),moving(c);
    dry(a,false);dry(b,true);dry(moving,false);
    for(auto* h:{&a,&b,&moving})h->render(4096);
    for(int enable:{1,0}){
        moving.set(parameter,float(enable));
        auto from=a.render(1536)[0],to=b.render(1536)[0],y=moving.render(1536)[0];
        if(!enable)from.swap(to);
        // Recover the actual crossfade weight where the paths are distinct.
        double last=0;int previous=-1,midpoint=-1;
        for(int j=0;j<960;j++){
            const double span=double(to[j])-from[j];
            if(std::abs(span)<.001)continue;
            const double w=(double(y[j])-from[j])/span;
            check(w>=last-.0001&&w<=1.0001&&w-last<.003*(j-previous),"smooth dry handover");
            if(w>=.5&&midpoint<0)midpoint=j;
            last=w;previous=j;
        }
        check(midpoint>450&&midpoint<510&&residual(y,to,961)<1.e-7,"20 ms transition and warm delay history");
    }
    CFPropertyListRef saved=nullptr;UInt32 bytes=sizeof(saved);
    need(AudioUnitGetProperty(b.au,kAudioUnitProperty_ClassInfo,0,0,&saved,&bytes),"save aligned state");
    check(saved!=nullptr,"valid saved state");
    b.set(parameter,0);
    Host copy(c);
    need(AudioUnitSetProperty(copy.au,kAudioUnitProperty_ClassInfo,0,0,&saved,sizeof(saved)),"restore aligned state");
    CFRelease(saved);
    check(copy.get(parameter)==1&&b.get(parameter)==0,"ClassInfo keeps alignment per instance");
    Samples x(4096);
    for(int j=0;j<int(x.size());j++)x[j]=copy.input.sample(j);
    check(copy.render(unsigned(x.size()))[0]==delayed(x),"restored aligned path from first sample");
    std::puts("PASS bidirectional Align Dry automation, ClassInfo and independent instances");
}
void mixedLevels(AudioComponent c){
    // The full preset is allowed to sound different when the dry phase changes.
    // Compare energy, including the relative phase of dry and modulated guitar.
    auto x=plucks(48000,-12);
    auto dryRef=delayed(x);
    Host old(c),now(c);
    now.set(parameter,1);
    for(int pc=0;pc<6;pc++)for(int alt=0;alt<2;alt++){
        auto take=[&](Host& h){
            need(MusicDeviceMIDIEvent(h.au,0xc0,pc,0,0),"recall PC for level comparison");
            h.render(64,0);h.set("ALT",alt);
            need(AudioUnitReset(h.au,0,0),"reset before level comparison");
            h.input.samples=&x;h.input.origin=h.input.pos;
            auto y=h.render(unsigned(x.size()))[0];h.input.samples=nullptr;
            check(peakOf(y)<.94f,"level comparison below protection threshold");
            return y;
        };
        auto a=take(old),b=take(now);
        auto addDry=[&](Samples& y){
            for(size_t j=0;j<y.size();++j)y[j]=.5f*(y[j]+dryRef[j]);
            return dB(rms(y)/rms(dryRef));
        };
        const auto delta=dB(rms(b)/rms(a));
        const auto before=addDry(a),after=addDry(b);
        std::printf("PC %03d ALT %d insert ON vs OFF %+.4f dB, parallel 50:50 vs dry OFF %+.4f dB ON %+.4f dB\n",
                    pc,alt,delta,before,after);
    }
}
}
int alignmentChecks(AudioComponent c){
    for(int fs:{44100,48000,96000,192000})alignment::dryPaths(c,fs);
    alignment::tones(c);
    alignment::presets(c);
    alignment::switchAndRestore(c);
    alignment::mixedLevels(c);
    std::puts("PASS Align Dry AU checks");
    return 0;
}

// Run with the registered 0.1.15 first, then with 0.1.16 by path. Separate
// processes avoid loading two AU bundles with the same identifier together.
int legacyCheck(AudioComponent c){
    Host h(c);
    NSString* file=@"build-au/legacy015.plist";
    const bool original=!h.params.contains(alignment::parameter);
    NSMutableDictionary* ids=[NSMutableDictionary dictionary];
    for(const auto& [k,v]:h.params)if(k!=alignment::parameter)ids[@(k.c_str())]=@(v.id);
    check(ids.count==34,"34 original parameters");
    NSDictionary* state=nil;
    if(original){
        h.set("Mix",.415f);h.set("Curve",.35f);h.set("Side",.62f);h.set("Fold",.6f);h.set("Wave",1);
        CFPropertyListRef data=nullptr; UInt32 bytes=sizeof(data);
        need(AudioUnitGetProperty(h.au,kAudioUnitProperty_ClassInfo,0,0,&data,&bytes),"get 0.1.15 ClassInfo");
        state=CFBridgingRelease(data);
    }else{
        NSDictionary* legacy=[NSDictionary dictionaryWithContentsOfFile:file];
        check(legacy&&[ids isEqual:legacy[@"ids"]],"all 34 older parameter IDs");
        state=legacy[@"state"];
        h.set(alignment::parameter,1);
        auto data=(__bridge CFPropertyListRef)state;
        need(AudioUnitSetProperty(h.au,kAudioUnitProperty_ClassInfo,0,0,&data,sizeof(data)),"load 0.1.15 ClassInfo");
        check(h.get(alignment::parameter)==0,"old state resets alignment");
    }
    auto x=plucks(48000,-12);
    h.input.samples=&x;
    auto y=h.render(unsigned(x.size()))[0];
    unsigned char digest[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(y.data(),CC_LONG(y.size()*sizeof(float)),digest);
    auto sha=[NSData dataWithBytes:digest length:sizeof(digest)];
    if(original){
        check(state&&[@{@"state":state,@"ids":ids,@"hash":sha} writeToFile:file atomically:YES],"save temporary compatibility fixture");
        std::puts("PASS 0.1.15 state, IDs and audio captured");
    }else{
        check([sha isEqual:[NSDictionary dictionaryWithContentsOfFile:file][@"hash"]],"legacy audio SHA-256");
        std::puts("PASS 34 original parameter IDs unchanged, 0.1.15 ClassInfo -> ALIGN off, edited patch SHA-256 identical");
    }
    return 0;
}
