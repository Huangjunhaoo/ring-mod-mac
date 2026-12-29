#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
namespace rm::ui {
using namespace juce;
using Box=Rectangle<float>;
const Colour ivory(0xfff1e5d1), paper(0xffe9dbc6), ink(0xff191813), teal(0xff113d3d),
             dark(0xff0e302f), orange(0xffdf6a2b), sun(0xfff8ab42), light(0xfffff2da);
inline Font face(float sz,bool mono=false,bool bold=true) {
    return Font(FontOptions(mono?"Menlo":"Helvetica Neue",sz,bold?Font::bold:Font::plain));
}
inline void text(Graphics& g,String s,Box b,float sz,Colour c=ink,bool mono=false,int align=Justification::centred,bool bold=true){
    g.setColour(c); g.setFont(face(sz,mono,bold));
    g.drawFittedText(s,b.toNearestInt(),Justification(align),1,.68f);
}
inline void button(Graphics& g,Box b,String s,bool on=false,float sz=34,bool raised=false){
    if(raised){g.setColour(Colours::black.withAlpha(.45f)); g.fillRoundedRectangle(b.translated(1,6),10);}
    g.setGradientFill(ColourGradient(on?teal.brighter(.08f):light,b.getCentreX(),b.getY(),
                                     on?dark:paper,b.getCentreX(),b.getBottom(),false));
    g.fillRoundedRectangle(b,7);g.setColour(ink);g.drawRoundedRectangle(b,7,2.2f);
    text(g,s,b.reduced(6,1),sz,on?ivory:ink);
}
inline void arrow(Graphics& g,float x,float y,float size,bool down,Colour c){
    float d=down?1:-1;
    g.setColour(c);g.drawLine(x,y-d*size,x,y+d*size,4);
    for(int sign:{-1,1}) g.drawLine(x+sign*.72f*size,y+d*.22f*size,x,y+d*size,4);
}
}
