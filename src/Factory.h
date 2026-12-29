#pragma once
#include <juce_core/juce_core.h>

namespace rm {
// Fresh installs only. Never re-fill deleted slots in an existing library.
inline bool seedNewLibrary(const juce::File& library,const juce::File& examples) {
    if(library.exists()||library.isSymbolicLink())return false;
    const char* names[]={"Afterglow","Brass Bloom","Low Tide","Nickel Pulse","Wire Spring","Still Water"};
    auto source=[&](int i){return examples.getChildFile(juce::String(names[i])+".rmpreset");};
    for(int i=0;i<6;++i)if(!source(i).existsAsFile())return false;
    const auto pcs=library.getChildFile("Presets");
    if(pcs.createDirectory().failed())return false;
    for(int i=0;i<6;++i){
        auto dst=pcs.getChildFile("PC 00"+juce::String(i)+".rmpreset");
        if(dst.exists()||dst.isSymbolicLink()||!source(i).copyFileTo(dst))return false;
    }
    return true;
}
}
