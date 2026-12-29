// Included by Host.mm. Original synthetic signals are generated in memory.
double dB(double v){return 20*std::log10(std::max(1.e-12,v));}
float peakOf(const Samples& x){
    float p=0;
    for(float v:x)p=std::max(p,std::abs(v));
    return p;
}
void trimLevel(Host& h,float db){h.set("Level",(db+30.f)/36.f);}
int leadingZeros(const Samples& x){
    int n=0;for(auto sample:x){if(sample!=0)break;++n;}return n;
}
int checkSwitches(AudioComponent c){
    int failures=0;
    for(int fs:{44100,48000,96000,192000}){
        for(bool dry:{true,false}){
            Host h(c,fs),p(c,fs),m(c,fs);
            for(Host* u:{&h,&p,&m}){
                if(dry){u->set("Mix",0);trimLevel(*u,0);}
                u->render(fs/4);
            }
            for(int state:{1,0}){
                h.bypass(state); p.set("Bypass",state); m.cc(67,state?127:0);
                auto a=h.render(fs/20)[0],b=p.render(fs/20)[0],d=m.render(fs/20)[0];
                double ab=residual(a,b),ad=residual(a,d);
                std::printf("%6d %s switch %d: first zeros %d / %d / %d, property vs param/CC67 RMS %.8g / %.8g\n",
                    fs,dry?"dry":"wet",state,leadingZeros(a),leadingZeros(b),leadingZeros(d),ab,ad);
                failures+=ab>1.e-7||ad>1.e-7||leadingZeros(a)>1;
            }
        }
        Host h(c,fs);
        h.set("ALT Mode",0);
        h.cc(64,127); h.render(5000);
        check(h.get("ALT")==1,"momentary ALT on");
        need(AudioUnitReset(h.au,kAudioUnitScope_Global,0),"explicit reset");
        float held=h.get("ALT");
        auto z=h.render(4096,0);
        std::printf("%6d reset: MOM ALT %.0f silent peak %.8f\n",fs,held,peakOf(z[0]));
        failures+=held!=0||peakOf(z[0])!=0;
        h.set("ALT Mode",1);h.cc(64,127);h.render(1024);
        need(AudioUnitReset(h.au,0,0),"reset with toggle");
        check(h.get("ALT")==1,"toggle survives reset");
    }
    return failures;
}
int checkGain(AudioComponent c){
    int failures=0;
    constexpr int fs=48000;
    for(int hz:{82,110,220,440,880,1000,4000}){
        Samples signal(fs),ref(fs);
        for(int j=0;j<fs;j++)signal[j]=.25*std::sin(2*std::numbers::pi*hz*j/fs);
        for(int j=47;j<fs;j++)ref[j]=signal[j-47];
        Host dry(c),pass(c);
        dry.input.samples=pass.input.samples=&signal;
        dry.set("Mix",0);trimLevel(dry,0);
        pass.bypass(1);
        auto a=dry.render(fs)[0],b=pass.render(fs)[0],sum=b;
        for(int j=0;j<fs;j++)sum[j]=.5f*(ref[j]+b[j]);
        double gain=dB(rms(b,nullptr,fs/2)/rms(ref,nullptr,fs/2));
        double parallel=dB(rms(sum,nullptr,fs/2)/rms(ref,nullptr,fs/2));
        std::printf("%4d Hz bypass gain %+.5f dB, dry vs bypass RMS %.9g, external 50:50 %+.3f dB\n",hz,gain,residual(a,b),parallel);
        failures+=std::abs(gain)>.0001||residual(a,b)>1.e-7;
    }
    for(float db:{-30.f,-12.f,-6.f,0.f,3.f,6.f}){
        Host h(c);h.set("Mix",0);trimLevel(h,db);
        auto x=h.render(fs)[0];Samples y(fs);
        for(int j=0;j<fs;j++)y[j]=h.input.sample(j);
        double measured=dB(rms(x,nullptr,fs/2)/rms(y,nullptr,fs/2));
        std::printf("LEVEL set %+5.1f measured %+.6f dB\n",db,measured);
        failures+=std::abs(db-measured)>.0001;
    }
    for(float db:{-12.f,-1.f,0.f,6.f}){
        Samples signal(fs);
        for(int j=0;j<fs;j++)signal[j]=std::pow(10.,db/20.)*std::sin(2*std::numbers::pi*1000*j/fs);
        Host h(c);h.input.samples=&signal;h.bypass(1);
        auto y=h.render(fs)[0];
        std::printf("1 kHz bypass input %+.1f dBFS, RMS delta %+.4f dB, sample peak %+.4f dBFS\n",
            db,dB(rms(y,nullptr,fs/2)/rms(signal,nullptr,fs/2)),dB(peakOf(y)));
    }
    return failures;
}
// Same six pitches as the standalone check, with a 40 ms release on each
// synthetic pluck and 250 ms of silence for the tail. No external recordings.
Samples plucks(int fs,double peakDB){
    Samples x(fs*13/4);
    for(int n=0;n<3*fs;++n){
        double t=(n%(fs/2))/double(fs);
        double a=2*std::numbers::pi*t*std::array{82.41,110.,146.83,196.,246.94,329.63}[n/(fs/2)];
        double v=0;
        for(int k=1;k<=9;k++)v+=std::sin(a*k+.51*k*k)*std::exp(-t*(.8+.7*k))/k;
        x[n]=float(v*std::min({1.,t/.001,(.5-t)/.04}));
    }
    const double scale=std::pow(10.,peakDB/20.)/peakOf(x);
    for(auto& s:x)s*=scale;
    return x;
}
// 4x Blackman-windowed sinc, 48 taps per phase. An intersample estimate,
// not a calibrated loudness meter or a guaranteed upper bound.
double estimate4x(const Samples& x){
    constexpr int n=24;
    double peak=peakOf(x);
    for(int phase=1;phase<=3;++phase){
        double kernel[n*2],sum=0;
        for(int k=0;k<n*2;k++){
            const double angle=std::numbers::pi*(k-n+1-.25*phase);
            kernel[k]=std::sin(angle)/angle*(.42+.5*std::cos(angle/n)+.08*std::cos(2*angle/n));
            sum+=kernel[k];
        }
        for(size_t j=n;j+n<x.size();j++){
            double v=0;
            for(int k=0;k<n*2;k++)v+=kernel[k]*x[j-n+1+k];
            peak=std::max(peak,std::abs(v/sum));
        }
    }
    return peak;
}
int presetLevels(AudioComponent c){
    int bad=0;
    std::puts("PC alt fs inputPK gainRMS outPK est4xPK samplesOverGuard SHA256(Float32)");
    for(int fs:{48000,44100,96000}){
        Host h(c,fs);
        for(int level:{-12,-6,-1}){
            if(level!=-12&&fs!=48000)continue;
            auto x=plucks(fs,level);
            for(int pc=0;pc<6;pc++)for(int alt=0;alt<2;alt++){
                h.input.samples=nullptr;
                need(MusicDeviceMIDIEvent(h.au,0xc0,pc,0,0),"PC");
                h.render(64,0);
                h.set("ALT",alt);
                need(AudioUnitReset(h.au,0,0),"preset reset");
                h.input.origin=h.input.pos;
                h.input.samples=&x;
                auto y=h.render(unsigned(x.size()))[0];
                h.input.samples=nullptr;
                int guards=0;
                for(float v:y)guards+=std::abs(v)>.94f;
                const double gain=dB(rms(y)/rms(x));
                unsigned char digest[CC_SHA256_DIGEST_LENGTH];
                CC_SHA256(y.data(),CC_LONG(y.size()*sizeof(float)),digest);
                std::printf("%03d %d %6d %+3d %+.3f %+.3f %+.3f %d ",pc,alt,fs,level,gain,dB(peakOf(y)),dB(estimate4x(y)),guards);
                for(auto byte:digest)std::printf("%02x",byte);
                std::puts("");
                bad+=std::abs(gain)>4||peakOf(y)>1.f||(level==-12&&guards!=0);
            }
        }
    }
    return bad;
}
int rateCheck(AudioComponent c){
    int bad=0;
    for(int fs:{8000,11025,16000,22050,48000}){
        Host h(c,fs);
        Samples x(fs*2);
        for(size_t i=0;i<x.size();++i)x[i]=.1*std::sin(2*std::numbers::pi*660*i/fs);
        h.input.samples=&x;
        h.set("GLISS",0);h.set("Side",1);h.set("Mix",1);trimLevel(h,0);
        auto y=h.render(unsigned(x.size()))[0];
        int crossings=0;
        for(int i=fs;i<2*fs;i++)crossings+=y[i-1]<=0&&y[i]>0;
        std::printf("sample rate %d, 660 Hz + 110 Hz: %d Hz (crossings/s)\n",fs,crossings);
        bad+=std::abs(crossings-770)>1;
    }
    return bad;
}
int mixCheck(AudioComponent c){
    int bad=0;
    constexpr int fs=48000;
    Samples x(fs);
    for(int j=0;j<fs;j++)x[j]=.2*std::sin(2*std::numbers::pi*660*j/fs);
    for(float mix:{0.f,.25f,.5f,.75f,1.f}){
        Host h(c,fs);
        h.input.samples=&x;
        h.set("GLISS",0);h.set("ENV",.5f);h.set("Side",.5f);h.set("LPF",1);
        h.set("Mix",mix);trimLevel(h,0);
        auto y=h.render(fs)[0];
        const double observed=dB(rms(y,nullptr,fs/2)/rms(x,nullptr,fs/2));
        const double ideal=dB(std::hypot(1.-mix,mix*std::sqrt(.5)));
        std::printf("RING sine mix %.2f, gain %+.3f dB, ideal %+.3f dB\n",mix,observed,ideal);
        bad+=std::abs(observed-ideal)>.01;
    }
    // Force both channel independence and duplicate-mono level equality on switches.
    Host mono(c,fs),dual(c,fs,1,2),stereo(c,fs,2,2);
    double maximum=0,worst=0;
    for(int i=0;i<48;i++){
        for(Host* h:{&mono,&dual,&stereo}){
            need(MusicDeviceMIDIEvent(h->au,0xc0,i%6,0,17),"offset PC");
            h->cc(64,(i%2)?0:127);
            h->bypass((i%7)==1);
        }
        auto a=mono.render(676),b=dual.render(676),d=stereo.render(676,1);
        maximum=std::max(maximum,double(peakOf(a[0])));
        worst=std::max({worst,residual(a[0],b[0]),residual(a[0],b[1]),residual(a[0],d[0]),rms(d[1])});
    }
    std::printf("48 PC changes with ALT and bypass, peak %+.2f dBFS, max mono/stereo or crosstalk RMS %.9g\n",dB(maximum),worst);
    bad+=worst>1.e-7||maximum>.5||maximum<.01;
    return bad;
}
int levelChecks(AudioComponent c){
    int bad=checkSwitches(c)+checkGain(c)+rateCheck(c)+mixCheck(c)+presetLevels(c);
    std::printf("%s level regression (%d failures)\n",bad?"FAIL":"PASS",bad);
    return bad?2:0;
}
