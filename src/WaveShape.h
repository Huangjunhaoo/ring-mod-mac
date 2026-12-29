#pragma once
#include "Params.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace rm {
// Store the edited cycle as a Fourier series. Build only on a shape change.
// Each lane retires its own partials at the current oversampled Nyquist.
struct WaveShape {
    static constexpr int partials=32;
    struct Coeff { double c=0,s=0; };
    std::array<Coeff,partials> coeff{};
    double depth=0, duty=.5;

    static bool matches(const Params& a,const Params& b){
        return a.wave==b.wave && a.waveCurve==b.waveCurve
            && a.waveSym==b.waveSym && a.waveFold==b.waveFold;
    }
    static double cycle(int wave,double phase,double curve,double sym,double fold){
        // Warp the positive half of a cosine around phase zero. On a square
        // this moves both edges, setting the pulse duty cycle.
        const double f=phase>.5 ? phase-1. : phase;
        const double u=std::abs(f)*2.;
        const double v=u<sym ? .5*u/sym : .5+.5*(u-sym)/(1.-sym);
        const double cs=std::cos(std::numbers::pi*v);
        double x=cs;
        if(wave==1){
            const double step=std::copysign(1.,cs);
            // Curve the flat plateaus towards sine or scoop their centres.
            x=curve<0.?std::lerp(step,cs,-curve):step*(1.-.78*curve*std::abs(cs));
        }else{
            if(wave==2)x=1.-2.*v;
            if(wave==3){
                const double shift=std::copysign(v,f)-.5;
                x=shift-std::copysign(1.,shift);
            }
            const double k=curve*(curve<0.?.84:6.);
            x=x*(1.+k)/(1.+k*std::abs(x));
        }
        if(fold>0.){
            const double input=wave==1?std::lerp(x,cs,.62):x;
            const double y=input*(1.+3.*fold);
            const double folded=1.-std::abs(std::fmod(y+5.,4.)-2.);
            x=std::lerp(x,folded,.68*std::min(1.,4.*fold));
        }
        return x;
    }
    static WaveShape build(const Params& p){
        WaveShape r;
        const double curve=std::clamp(double(p.waveCurve),-1.,1.);
        const double sym=std::clamp(double(p.waveSym),.1,.9);
        const double fold=std::clamp(double(p.waveFold),0.,1.);
        // Neutral uses the original high-resolution oscillators exclusively.
        r.depth=std::min(1.,4.*std::max({std::abs(curve),std::abs(sym-.5)*2.5,fold}));
        if(r.depth==0.)return r;
        if(p.wave==1)r.duty=sym;
        constexpr int n=256;
        double sum=0.,energy=0.,lo=1.,hi=-1.;
        for(int i=0;i<n;++i){
            const double phase=(i+.5)/n;
            const double x=cycle(p.wave,phase,curve,sym,fold);
            sum+=x;energy+=x*x;
            lo=std::min(lo,x);hi=std::max(hi,x);
            const double a=phase*2.*std::numbers::pi;
            const double c=std::cos(a),s=std::sin(a);
            double re=c,im=s;
            for(auto& h:r.coeff){
                h.c+=x*re; h.s+=x*im;
                const double next=re*c-im*s;
                im=re*s+im*c; re=next;
            }
        }
        // Omit DC to avoid unshifted guitar leakage. Limit the amount of
        // gain compensation on narrow pulses and near-cancelling folds.
        const double rms2=p.wave==0?.5:p.wave==1?1.:1./3.;
        const double variance=std::max(1.e-8,energy/n-(sum/n)*(sum/n));
        const double peak=std::max({1.e-8,hi-sum/n,sum/n-lo});
        // Keep headroom for overshoot when truncating the Fourier series.
        const double gain=std::min({1.8,std::sqrt(rms2/variance),1.48/peak});
        const double scale=(2./n)*r.depth*gain;
        for(int i=0;i<partials;++i){
            const double tail=std::max(0.,(i+1.-partials*.5)/(partials*.5));
            const double w=scale*(1.-tail*tail*(3.-2.*tail));
            r.coeff[i].c*=w;r.coeff[i].s*=w;
        }
        return r;
    }
    void advance(const WaveShape& goal,int remaining){
        if(remaining<=1){*this=goal;return;}
        const double t=1./remaining;
        depth+=(goal.depth-depth)*t;
        duty+=(goal.duty-duty)*t;
        for(int i=0;i<partials;++i){
            coeff[i].c+=(goal.coeff[i].c-coeff[i].c)*t;
            coeff[i].s+=(goal.coeff[i].s-coeff[i].s)*t;
        }
    }
    template<class Value> Value sample(Value c,Value s,double dt)const{
        Value re=c,im=s,result{};
        // For low carriers all partial weights are unity. Keep the same
        // recurrence and summation order, skipping 32 per-partial rolloffs.
        if(2.*dt*partials<=.8){
            for(const auto& h:coeff){
                result+=h.c*re+h.s*im;
                const Value next=re*c-im*s;
                im=re*s+im*c; re=next;
            }
            return result;
        }
        for(int i=0;i<partials;++i){
            const double rate=2.*dt*(i+1);
            if(rate>=1.)break;
            const double w=std::min(1.,5.*(1.-rate));
            result+=(coeff[i].c*re+coeff[i].s*im)*(w*w*(3.-2.*w));
            const Value next=re*c-im*s;
            im=re*s+im*c; re=next;
        }
        return result;
    }
};
} // rm
