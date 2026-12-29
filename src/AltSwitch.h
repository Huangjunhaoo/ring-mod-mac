#pragma once

namespace rm {
// Message thread only. Remember physical presses separately from their audible
// effect: a held key or a stream of high CC values is a single press.
class AltSwitch {
public:
    enum Source : unsigned { Mouse=1, Space=2, Midi=4 };
    bool toggleMode() const { return toggle; }
    bool active() const { return toggle ? latched : held!=0; }
    bool isDown(Source source) const { return (down & source)!=0; }

    void cancel() { held=0; latched=false; }
    void setToggle(bool selected) {
        if(selected==toggle) return;
        cancel();
        toggle=selected;
    }
    void input(Source source,bool pressed,bool enabled=true) {
        if(!pressed) {
            down&=~source;
            held&=~source;
            return;
        }
        if(isDown(source)) return;
        down|=source;
        if(!enabled) return;
        if(toggle) latched=!latched;
        else held|=source;
    }
    void resetController() {
        input(Midi,false);
        cancel();
    }
private:
    unsigned down=0,held=0;
    bool toggle=false,latched=false;
};
}
