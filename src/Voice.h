#pragma once
#include "Params.h"
#include "WaveShape.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace rm {

// Mono guitar processor. All storage is per instance and fixed in size.
// The original mode uses the all-pass I leg for dry, ring and bypass.
// Align Dry substitutes a pure delay for dry and bypass only. The I/Q
// carrier paths keep their original phase and envelope in both modes.
class Voice {
    static constexpr int dryDelay=47; // fixed resampler latency at host rate
    static constexpr double pi = std::numbers::pi_v<double>;
    static double sat(double x) { return std::clamp(x,0.,1.); }
    static double smooth(double x) { x=sat(x); return x*x*(3.-2.*x); }
    static double slew(double x,double target,double step) {
        if (std::abs(target-x)<=step) return target;
        return x+std::copysign(step,target-x);
    }
    static double follow(double x,double target,double a) {
        return std::abs(target-x)<1.e-11 ? target : x+(target-x)*a;
    }
    struct Analytic {
        double i, q;
        Analytic operator+(Analytic y) const { return {i+y.i,q+y.q}; }
        Analytic operator*(double w) const { return {i*w,q*w}; }
    };
    struct Quadrature {
        // Least-squares fit of phase difference on log tan(w/2) in [-7.5,2.3].
        // Each branch is strictly all-pass. See tests/voice-design.py.
        static constexpr double a[] = {
            -.999703812603227,-.9990333408355645,-.9981095763418315,-.9966949509702588,
            -.9944283919771345,-.990734396005101,-.9846831972216122,-.9747752860294678,
            -.9586197315324515,-.9324877380218975,-.8907830787953691,-.8256441214879825,
            -.7272536751719906,-.5859029607081786,-.3967679687326168,-.16630868609295318,
             .0847709839216148,.32766890581260405,.5383992120472566,.7072089326674122,
             .838815663613724,.9477055607861987
        };
        double z[22]{};
        Analytic tick(double x) {
            double i=x,q=x;
            for(int k=0;k<22;k+=2) {
                double y=q*a[k]+z[k], w=i*a[k+1]+z[k+1];
                z[k]=q-y*a[k]; z[k+1]=i-w*a[k+1];
                q=y; i=w;
            }
            return {i,q};
        }
    } analytic;

    // 95-tap Kaiser halfband, split into a pure delay and a symmetric FIR.
    // Interpolation before multiplication keeps sum frequencies outside
    // the baseband from folding back in as wanted difference frequencies.
    template<class Sample> struct History {
        Sample buffer[96]{};
        int n=0;
        void push(Sample s) {
            n=(n==0?47:n-1); buffer[n]=buffer[n+48]=s;
        }
        Sample at(int d) const { return buffer[n+d]; }
        Sample half() const {
            static constexpr double h[] = {
                -.00005051202203806378,.00013518589861050137,-.0002755975127349498,.0004918949419986084,
                -.0008080942539150771,.001252316077149265,-.0018570519882844206,.00265953056027658,
                -.0037022943594784423,.0050341617027293084,-.006711845812541943,.008802668165560594,
                -.011389089588705992,.01457630979302806,-.01850520818485066,.02337500055985157,
                -.029484610004311972,.0373127793398672,-.04768603662981462,.06217089142789909,
                -.08413832612844997,.12238244001362764,-.20921171646712872,.6356272044716564
            };
            Sample s{};
            for(int k=0;k<24;++k) s=s+(at(k)+at(47-k))*h[k];
            return s;
        }
    };
    History<Analytic> up;
    std::array<float,dryDelay> direct{};
    int directIndex=0;
    double alignment=0;

    struct Timing {
        double ds=0, param=0, pitch=0, envFast=0, envSlow=0, hp=0, rise=0;
        double attack[2]{},release[2]{},velAttack=0,velRelease=0;
        double charge=0, discharge=0;
        int dead=0,grab=0;
        explicit Timing(double fs=48000.) {
            ds=1./fs;
            auto t90=[this](double seconds){return 1.-std::exp(-std::log(10.)*ds/seconds);};
            param=t90(.012); pitch=t90(.007);
            attack[0]=t90(.006); attack[1]=t90(.008);
            release[0]=t90(.120); release[1]=t90(.220);
            velAttack=t90(.020); velRelease=t90(.700);
            charge=t90(.110); discharge=t90(1.10);
            envFast=std::exp(-ds/.014); envSlow=std::exp(-ds/.085);
            hp=1.-std::exp(-2.*pi*3.*ds);
            rise=1.-std::exp(-ds/.005);
            dead=int(.045*fs); grab=int(.013*fs);
        }
    } t;

    // One pre-effect attack detector. Compare level, slope, and pick-edge
    // energy (third difference) with independent recent peaks. A new
    // string can have a clear attack even below the existing sustain.
    // The 45 ms lockout merges a strum; never listen to modulated output.
    struct Pick {
        double last=0, fast=0, slow=0, edge=0, baseline=0, peak=0;
        double diff=0, sharp=0, haze=0, corner=0;
        double env[2]{}, velocity=0, excitation=0;
        int age=1000000;
        bool tick(double x,double reference,const Timing& t) {
            const double a=std::abs(x), d=std::abs(x-last);
            const double snap=std::abs(x-last-diff-corner);
            corner=x-last-diff;
            diff=x-last;
            last=x;
            const double floor=std::max(.00035,reference*.012);
            bool hit=age>=t.dead && a>floor &&
                ((a>slow*1.80+floor*.2 && std::max(d,edge)>1.24*baseline) ||
                 ((std::max(d,edge)>baseline*2.1+floor*.05 ||
                   std::max(snap,sharp)>haze*2.4+floor*.008) &&
                  std::max(a,fast)>.4*slow));
            if(hit) { age=0; peak=0; }
            if(age<t.grab) peak=std::max(peak,a);
            fast=std::max(fast*t.envFast,a);
            edge=std::max(edge*t.envFast,d);
            sharp=std::max(sharp*t.envFast,snap);
            slow=fast>slow ? slow+t.rise*(fast-slow) : slow*t.envSlow;
            baseline=edge>baseline ? baseline+t.rise*(edge-baseline) : baseline*t.envSlow;
            haze=sharp>haze ? haze+t.rise*(sharp-haze) : haze*t.envSlow;
            double v=sat(peak/reference);
            excitation=age<t.grab ? v : 0.;
            for(int k=0;k<2;++k) {
                if(excitation>env[k]) env[k]=follow(env[k],excitation,t.attack[k]);
                else env[k]=follow(env[k],0.,t.release[k]);
            }
            velocity=(age<2*t.grab && v>velocity)
                    ? follow(velocity,v,t.velAttack) : follow(velocity,0.,t.velRelease);
            if(age<t.dead) ++age;
            return hit;
        }
    } pick;

    // A separate, opto-inspired tail. Charge only during the pick capture
    // window, so sustained signal or background noise cannot hold it open.
    // Bright and dark have different base releases; keep them independent.
    struct TouchTail {
        double heat=0, tail[2]{};
        double tick(const Pick& pick,const Timing& t,bool dark,double depth) {
            if(depth<=0.) {
                *this={};
                return pick.env[dark];
            }
            double energy=pick.excitation*pick.excitation;
            heat=follow(heat,energy,energy>heat?t.charge:t.discharge);
            double recovery=1./(1.+4.*heat);
            for(int k=0;k<2;++k)
                tail[k]=std::max(pick.env[k],follow(tail[k],0.,t.release[k]*recovery));
            return std::lerp(pick.env[dark],tail[dark],depth);
        }
    };

    // A compact polynomial edge (integral of a cubic B-spline) suppresses
    // the alias images of low square carriers. Higher fundamentals crossfade
    // to a short sum of legal odd harmonics; no step when a partial retires.
    static double edge(double dist,double dt) {
        double u=std::abs(dist)/dt;
        double y=1.;
        if(u<2.) {
            auto quartic=[](double a){a*=a;return a*a;};
            y-=(quartic(2.-u)-4.*quartic(std::max(0.,1.-u)))/12.;
        }
        return std::copysign(y,dist);
    }
    static double square(double phase,double dt,double cosine) {
        double rate=dt*2., sq=0.;
        if(rate<.070) {
            sq=edge(std::abs(phase-.5)-.25,dt);
            if(rate<=.045) return sq;
        }
        double prev=cosine, c=cosine, sum=0., twice=4.*cosine*cosine-2.;
        for(int k=1,sign=1;k*rate<1.;k+=2,sign=-sign) {
            sum+=sign*c*smooth((1.-k*rate)*5.)/k;
            double next=twice*c-prev;
            prev=c; c=next;
        }
        return std::lerp(sq,sum*(4./pi),smooth((rate-.045)/.025));
    }
    // Near neutral, the original square still contributes to the edited pulse.
    // Move both oscillators' edges together, or the old 50% edge dominates.
    static double pulse(double phase,double dt,double cosine,double duty) {
        const double rate=2.*dt;
        const double dc=2.*duty-1.;
        const double scale=1./std::sqrt(1.-dc*dc);
        double sq=0.;
        if(rate<.070){
            sq=(edge(std::abs(phase-.5)-.5*(1.-duty),dt)-dc)*scale;
            if(rate<=.045)return sq;
        }
        // Fourier coefficients of a centred, zero-mean pulse. Include even
        // harmonics when the duty cycle differs from one half.
        const double twice=2.*std::cos(pi*duty);
        double s=std::sin(pi*duty),prevS=0.,c=cosine,prevC=1.,sum=0.;
        for(int k=1;k*rate<1.;++k){
            sum+=s*c*smooth((1.-k*rate)*5.)/k;
            const double nextC=2.*cosine*c-prevC, nextS=twice*s-prevS;
            prevC=c;c=nextC;prevS=s;s=nextS;
        }
        return std::lerp(sq,sum*(4./pi)*scale,smooth((rate-.045)/.025));
    }
    // Integrate the smoothed edge once more to round the triangle corners.
    // The peak is at zero phase, aligned with the sine and square carriers.
    static double triangle(double phase,double dt,double cosine) {
        const double rate=dt*2.;
        double tri=0.;
        if(rate<.070) {
            double d=std::abs(phase-.5)-.25;
            tri=4.*d;
            double u=(.25-std::abs(d))/dt;
            if(u<2.) {
                auto fifth=[](double a){double b=a*a;return a*b*b;};
                double correction=dt*(fifth(2.-u)-4.*fifth(std::max(0.,1.-u)))/15.;
                tri-=std::copysign(correction,d);
            }
            if(rate<=.045) return tri;
        }
        double prev=cosine,c=cosine,sum=0.,twice=4.*cosine*cosine-2.;
        for(int k=1;k*rate<1.;k+=2) {
            sum+=c*smooth((1.-k*rate)*5.)/(k*k);
            double next=twice*c-prev;
            prev=c;c=next;
        }
        return std::lerp(tri,sum*(8./(pi*pi)),smooth((rate-.045)/.025));
    }
    // Rising ramp shifted by 1/4 cycle to align its fundamental. At high
    // rates sum -sin(k*x)/k at x = 2*pi*(phase-1/4) below Nyquist.
    static double saw(double phase,double dt,double cosine) {
        const double rate=dt*2.;
        double ramp=0.;
        if(rate<.070) {
            double d=phase-.25;
            ramp=2.*d-edge(d,dt);
            if(rate<=.045) return ramp;
        }
        double prev=0.,c=cosine,sum=0.,twice=2.*std::sin(2.*pi*phase);
        for(int k=1;k*rate<1.;++k) {
            sum+=c*smooth((1.-k*rate)*5.)/k;
            double next=twice*c-prev;
            prev=c;c=next;
        }
        return std::lerp(ramp,sum*(2./pi),smooth((rate-.045)/.025));
    }
    struct Pair {double even=0,odd=0;};
    struct Mix {
        const WaveShape& shape;
        double c,s,w,tri,ramp,edited;
        Mix(double side,double sq,double triangleWeight,double sawWeight,const WaveShape& edit):shape(edit) {
            double wave=sat(sq+triangleWeight+sawWeight);
            const double plain=1.-edit.depth;
            wave+=(1.-wave)*edit.depth;
            double mg=(1.-wave)/std::sqrt(1.+side*side);
            c=mg+wave*std::abs(side)*std::numbers::sqrt2/2.;
            s=-side*(mg+wave*std::numbers::sqrt2/2.);
            const double ring=1.-std::abs(side);
            w=sq*ring*plain;
            tri=triangleWeight*ring*plain;
            ramp=sawWeight*ring*plain;
            edited=edit.depth>0.?ring:0.;
        }
        double mixSample(Analytic x,double phase,double dt,double cs,double sn,double shaped)const{
            double a=c*cs;
            if(w>0.) a+=w*(shape.duty==.5?square(phase,dt,cs):pulse(phase,dt,cs,shape.duty));
            if(tri>0.) a+=tri*triangle(phase,dt,cs);
            if(ramp>0.) a+=ramp*saw(phase,dt,cs);
            if(edited>0.)a+=edited*shaped;
            double y=a*x.i;
            if(s!=0.) y+=s*x.q*sn;
            return y;
        }
        [[clang::always_inline]] Pair mod(Analytic a,Analytic b,double& phase,double dt)const{
            const double first=phase;
            phase+=dt;if(phase>=1.)phase-=1.;
            const double second=phase;
            phase+=dt;if(phase>=1.)phase-=1.;
            const double ca=std::cos(2.*pi*first),cb=std::cos(2.*pi*second);
            const bool needSin=s!=0.||edited>0.;
            const double sa=needSin?std::sin(2.*pi*first):0.;
            const double sb=needSin?std::sin(2.*pi*second):0.;
            // Both oversampled instants share dt and the harmonic taper.
            // Evaluate them side by side without reordering any harmonic sum.
            using Two=double __attribute__((vector_size(16)));
            const Two shaped=edited>0.?shape.sample(Two{ca,cb},Two{sa,sb},dt):Two{};
            return {mixSample(a,first,dt,ca,sa,shaped[0]),mixSample(b,second,dt,cb,sb,shaped[1])};
        }
    };
    struct Bank {
        // Six lanes one octave apart. Re-enter only at ±3 where every
        // legal window is zero. Never reset phase at a lane boundary.
        double phase[6]={.17,.47,.74,.0,.41,.87}, pos=-3.;
        Pair run(Analytic a,Analytic b,const Mix& m,double dt,double distance,double width) {
            pos+=distance;
            if(pos>=3.) pos-=6.;
            if(pos< -3.) pos+=6.;
            Pair out;
            double norm=0;
            for(int j=0;j<6;++j) {
                double z=pos+j;
                if(z>=3.) z-=6.;
                double step=std::min(.49,dt*std::exp2(z));
                if(std::abs(z)>=width) {
                    phase[j]+=step*2.;
                    if(phase[j]>=1.)phase[j]-=1.;
                    continue;
                }
                double weight=.5+.5*std::cos(pi*z/width);
                norm+=weight*weight;
                const Pair y=m.mod(a,b,phase[j],step);
                out.even+=weight*y.even;
                out.odd+=weight*y.odd;
            }
            double inv=1./std::sqrt(norm);
            return {out.even*inv,out.odd*inv};
        }
    };
    struct Values {
        double pitch=0,side=0,mix=0,cut=0,touch=0,level=0,sq=0,tri=0,ramp=0;
        double shift=0,offset=0,rate=0,width=0,link=0,memory=0,reverse=0;
        double toLPF=1,toFreq=0,toSide=0;
        static Values read(const Params& p,const Play& play) {
            return {std::log2(std::max(.5f,p.hi?p.hiHz:p.loHz)),p.side,p.mix,
                    std::log2(std::max(160.f,p.lpf)),p.touch,std::pow(10.,p.level/20.),
                    double(p.wave==1),double(p.wave==2),double(p.wave==3),p.altSide,p.altOct,
                    std::log2(p.sync?std::max(play.bpm,20.f)/(60.*std::max(.25f,p.beats)):
                                          1./std::max(.1f,p.seconds)),p.width,
                    double(p.touchRate&&!p.sync),sat(p.touchMemory),
                    double(p.altReverse&&(p.mode==1||p.mode==2)),
                    double(p.touchLPF),double(p.touchFreq),double(p.touchSide)};
        }
        void approach(const Values& v,const Timing& t) {
            pitch=follow(pitch,v.pitch,t.pitch);
            side=follow(side,v.side,t.param);
            mix=follow(mix,v.mix,t.param);
            cut=follow(cut,v.cut,t.param);
            touch=follow(touch,v.touch,t.param);
            level=follow(level,v.level,t.param);
            // Direct 15 ms crossfade on a shared phase. The remainder
            // is sine, preserving the original sine/square transition.
            sq=slew(sq,v.sq,t.ds/.015);
            tri=slew(tri,v.tri,t.ds/.015);
            ramp=slew(ramp,v.ramp,t.ds/.015);
            shift=follow(shift,v.shift,t.param);
            offset=follow(offset,v.offset,t.param);
            rate=follow(rate,v.rate,t.param);
            width=follow(width,v.width,t.param);
            link=follow(link,v.link,t.param);
            memory=follow(memory,v.memory,t.param);
            reverse=follow(reverse,v.reverse,t.param);
            toLPF=follow(toLPF,v.toLPF,t.param);
            toFreq=follow(toFreq,v.toFreq,t.param);
            toSide=follow(toSide,v.toSide,t.param);
        }
    };
    struct Tone {
        Params p;
        Values v,target;
        WaveShape shape,shapeTarget;
        int shapeLeft=0;
        Bank bank;
        TouchTail tail;
        double phase=0, remaining=0, glide=0, direction=1.;
        double dc=0, s1=0, s2=0;
        History<double> downEven,downOdd;
        Meter meter;
        void set(const Params& next,const Play& play,bool reset,bool recall,int fade,const WaveShape* prepared) {
            if(next.mode!=2 || recall) remaining=0.;
            if(recall) tail={};
            if(!WaveShape::matches(p,next)){
                shapeTarget=prepared?*prepared:WaveShape::build(next);
                shapeLeft=(shape.depth>0.||shapeTarget.depth>0.)?fade:0;
            }
            if(reset){shape=shapeTarget;shapeLeft=0;}
            p=next;
            target=Values::read(p,play);
            if(reset) {
                v=target;
                direction=p.down?-1.:1.;
                glide=p.mode==1?1.:0.;
            }
        }
        double tick(const Timing& t,Analytic a,Analytic b,double dry,double foot,
                    const Pick& pick,bool hit) {
            v.approach(target,t);
            double bright=foot*(2.-foot), late=foot*foot;
            double blend=std::clamp(v.offset*100.,-1.,1.);
            double pSide=foot+blend*(late-foot);
            double pCut=foot+blend*(bright-foot);
            double envelope=tail.tick(pick,t,v.touch<0,v.memory);
            // One signed pick envelope. Keep the ALT offsets and the independent
            // velocity follower for GLISS RATE, and never write back to a knob.
            double amount=v.touch*envelope;
            double side=std::clamp(v.side+pSide*v.shift+v.toSide*amount,-1.,1.);
            double oct=std::clamp(v.cut+pCut*v.offset,std::log2(160.),std::log2(16000.))
                       +(v.touch*v.toLPF)*envelope;
            double limit=std::min(16000.,.46/t.ds);
            double cutoff=std::clamp(std::exp2(oct),80.,limit);
            double hz=std::clamp(std::exp2(v.pitch+v.toFreq*amount),.25,4800.);
            double dt=.5*t.ds*hz;
            if(shapeLeft>0)shape.advance(shapeTarget,shapeLeft--);
            Mix m(side,v.sq,v.tri,v.ramp,shape);
            Pair base=m.mod(a,b,phase,dt);
            direction=slew(direction,p.down?-1.:1.,t.ds/.030);
            double speed=std::exp2(v.rate+v.touch*v.link*pick.velocity);
            if(!p.sync) speed=std::clamp(speed,.02,10.);
            // Reverse log-frequency travel, never the oscillators themselves.
            // PICK expires on the original time budget even at pedal centre.
            double motion=1.-2.*v.reverse*smooth(foot);
            double travel=t.ds*speed*direction;
            double distance=travel*motion;
            if(hit && p.mode==2) remaining=1.;
            double fade=std::min(.020,.10/speed);
            double goal=p.mode==1?1.:p.mode==2?sat(remaining/(fade*speed)):
                        p.mode==3?smooth((foot-.25)/.75):0.;
            remaining=std::max(0.,remaining-std::abs(travel));
            glide=slew(glide,goal,t.ds/fade);
            if(glide>0.) {
                Pair g=bank.run(a,b,m,dt,distance,v.width);
                // Equal-power transition between statistically unrelated
                // carriers. Dry path is outside the crossfade.
                double wg=std::sin(.5*pi*glide), wf=std::cos(.5*pi*glide);
                base={wf*base.even+wg*g.even,wf*base.odd+wg*g.odd};
            }
            downEven.push(base.even);
            downOdd.push(base.odd);
            double wet=.5*(downEven.half()+downOdd.at(24));
            // 3 Hz wet DC servo followed by a topology-preserving
            // Butterworth SVF. State remains valid while cutoff moves.
            double y=wet-dc;
            dc+=t.hp*y;
            double g=std::tan(pi*cutoff*t.ds);
            double band=(s1+g*(y-s2))/(1.+g*(g+std::numbers::sqrt2));
            double low=s2+g*band;
            s1=2.*band-s1; s2=2.*low-s2;
            meter={float(cutoff),float(side),float(glide),float(foot),float(envelope),
                   float(direction*motion),float(tail.heat*v.memory),float(hz)};
            return (dry+v.mix*(low-dry))*v.level;
        }
    } current,old;
    bool started=false;
    int recall=0, count=0, fadeLength=1;
    double foot=0,pedal=0,bypass=0;
    bool returning=false, held=false;
    void transition(const Params& p,const Play& q,const WaveShape* prepared) {
        if(!started) {
            current.set(p,q,true,true,fadeLength,prepared);
            recall=q.recall;
            foot=pedal=sat(q.pedal);
            if(p.mode==3) current.glide=smooth((foot-.25)/.75);
            held=false; bypass=q.bypass;
            alignment=q.alignDry?1.:0.;
            started=true;
        } else if(q.recall!=recall || current.p.hi!=p.hi) {
            if(count) return; // coalesce PC bursts until previous join finishes
            old=current;
            current.set(p,q,true,q.recall!=recall,fadeLength,prepared);
            if(p.mode==3) current.glide=smooth((foot-.25)/.75);
            if(p.mode==2 && q.recall==recall) current.glide=old.glide;
            count=fadeLength;
            recall=q.recall;
        } else current.set(p,q,false,false,fadeLength,prepared);
    }
public:
    // A steady carrier at RING for the editor. Use the same synthesis as audio.
    static void preview(const Params& p,float* samples,int size) {
        if(!samples||size<2)return;
        auto shape=WaveShape::build(p);
        Mix m(0.,p.wave==1,p.wave==2,p.wave==3,shape);
        const double dt=(p.hi?p.hiHz:p.loHz)/96000.;
        for(int i=0;i<size;++i){
            double phase=double(i)/(size-1);
            samples[i]=float(m.mod({1.,0.},{},phase,dt).even);
        }
    }
    void prepare(double sampleRate) noexcept {
        *this=Voice{};
        // AU hosts also negotiate 8, 11.025 and 16 kHz. The modulator
        // runs at 2x, and the wet LPF already tracks the host Nyquist.
        t=Timing(std::clamp(sampleRate,8000.,384000.));
        fadeLength=int(.020/t.ds+.5);
    }
    // Engine always supplies the immutable shape belonging to this block.
    // Standalone offline probes may omit it and build on a parameter change.
    void process(const float* in,float* out,int n,const Params& p,const Play& q,
                 const WaveShape* prepared=nullptr) noexcept {
        if(n<=0) return;
        transition(p,q,prepared);
        const double stepIn=t.ds/(.001*std::clamp(p.altInMs,5.f,4000.f));
        const double stepOut=t.ds/(.001*std::clamp(p.altOutMs,5.f,4000.f));
        for(int j=0;j<n;++j) {
            if(count==0 && (recall!=q.recall || current.p.hi!=p.hi)) transition(p,q,prepared);
            double x=in?in[j]:0.;
            if(!std::isfinite(x)) x=0.;
            bool hit=pick.tick(x,std::max(.001f,q.reference),t);
            up.push(analytic.tick(x));
            Analytic a=up.half(), b=up.at(23);
            // Keep the input delay warm through automation, bypass and PC fades.
            // Only the dry tap changes. Both tones share it during a recall.
            const double delayed=direct[directIndex];
            direct[directIndex]=float(x);
            if(++directIndex==dryDelay)directIndex=0;
            alignment=slew(alignment,q.alignDry?1.:0.,t.ds/.020);
            const double original=up.at(dryDelay).i;
            const double dry=alignment==0.?original:alignment==1.?delayed:
                             std::lerp(original,delayed,smooth(alignment));
            pedal=follow(pedal,sat(q.pedal),t.pitch);
            bool alt=q.alt&&!q.bypass;
            if(held&&!alt) returning=true;
            if(alt) { foot=slew(foot,1.,stepIn); returning=false; }
            else if(returning) {
                foot=slew(foot,pedal,stepOut);
                if(foot==pedal) returning=false;
            } else foot=pedal;
            held=alt;
            double y=current.tick(t,a,b,dry,foot,pick,hit);
            if(count>0) {
                double former=old.tick(t,a,b,dry,foot,pick,false);
                y=std::lerp(y,former,smooth(double(count)/fadeLength));
                --count;
            }
            bypass=slew(bypass,q.bypass?1.:0.,t.ds/.010);
            out[j]=float(std::lerp(y,dry,smooth(bypass)));
        }
    }
    Meter meter() const noexcept { return current.meter; }
    static constexpr int latency() noexcept { return dryDelay; }
};
}
