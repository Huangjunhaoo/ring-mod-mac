#pragma once
#include "../src/Params.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace rm {
// Host projects keep these fields next to their own copy of the live parameters.
// selected is the SAVE destination. active identifies the loaded sound, if any.
struct SlotInfo {
    int selected=0;
    int active=-1;
    bool audition=false;
    juce::String name;
    bool operator==(const SlotInfo&) const = default;
};
// Reads only a valid PC file, leaving the caller's values untouched on failure.
bool readPreset(const juce::File&, Params&, juce::String&);
bool readSlot(const juce::File& root, int pc, Params& params, juce::String& name);


// Message-thread component. Host owns the live base patch. Never call disk functions
// or send a Program Change here directly from audio / MIDI callback threads.
class Bank final : public juce::Component {
public:
    Bank(juce::File settingsDirectory, Params& current);
    ~Bank() override;
    void changed();
    void setEditingAlt(bool);
    bool editingName() const;
    void programChange(int pc);
    bool stepPreset(int direction);
    bool auditionFile(const juce::File&);
    SlotInfo slotInfo() const;
    void restoreSlotInfo(const SlotInfo&); // UI only, no notifications or file writes
    void saveSession(); // AU: flush metadata to the host only
    std::function<void()> onLoad; // both parameters and metadata are ready
    std::function<void()> onMetaChange;
    std::function<void(int)> onDiskChange;
    void resized() override;
private:
    class Bar;
    std::unique_ptr<Bar> bar;
};
}
