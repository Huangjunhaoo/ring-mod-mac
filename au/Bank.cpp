#include "Bank.h"
#include <optional>

namespace rm {
using namespace juce;

namespace presets {
constexpr int nSlots = 128;
// Use window points rather than the scaled coordinates of the dial panel.
struct PresetMenuLook final : LookAndFeel_V4 {
    static constexpr int rowHeight=26;
    PresetMenuLook() {
        setColour(PopupMenu::backgroundColourId,Colour(0xfff5eadd));
        setColour(PopupMenu::textColourId,Colour(0xff191813));
        setColour(PopupMenu::headerTextColourId,Colour(0xff113d3d));
        setColour(PopupMenu::highlightedBackgroundColourId,Colour(0xff113d3d));
        setColour(PopupMenu::highlightedTextColourId,Colour(0xfffff2da));
    }
    Font getPopupMenuFont() override {return Font(FontOptions("Helvetica Neue",16.f,Font::plain));}
    bool shouldPopupMenuScaleWithTargetComponent(const PopupMenu::Options&) override {return false;}
    void drawPopupMenuUpDownArrow(Graphics& g,int w,int h,bool up) override {
        // Keep the next row out of the arrow's hit area, even with a long name.
        const int border=getPopupMenuBorderSize();
        g.setColour(findColour(PopupMenu::backgroundColourId));
        g.fillRect(border,up?border:0,w-2*border,h-border);
        LookAndFeel_V4::drawPopupMenuUpDownArrow(g,w,h,up);
    }
};
// Host the asynchronous JUCE menu inside the window, below the field. Confining
// the parent also bounds long names and keeps all 128 slots in one scrolling column.
struct PresetMenuArea final : Component {
    PresetMenuLook look;
    static constexpr int visibleRows=8;
    PopupMenu::Options attach(Component& field,int visibleId) {
        auto* window=field.getTopLevelComponent();
        auto anchor=window->getLocalArea(&field,field.getLocalBounds());
        // MenuWindow reserves 24 points of parent space plus a border on each edge.
        const int border=look.getPopupMenuBorderSize();
        const int padding=24+2*border;
        // Reserve the last row for the scroll arrow. Including the border twice
        // would leave PC 007 under the arrow without triggering auto-scroll.
        const int height=visibleRows*PresetMenuLook::rowHeight+padding;
        setInterceptsMouseClicks(false,true);
        setBounds(Rectangle<int>(anchor.getX()-padding/2,anchor.getBottom(),anchor.getWidth()+padding,height)
                      .getIntersection(window->getLocalBounds()));
        window->addAndMakeVisible(this);
        auto target=Rectangle<int>(anchor.getX()-getX(),border,anchor.getWidth(),1);
        return PopupMenu::Options().withTargetComponent(field).withParentComponent(this)
            .withTargetScreenArea(localAreaToGlobal(target)).withMinimumWidth(anchor.getWidth())
            .withStandardItemHeight(PresetMenuLook::rowHeight).withMaximumNumColumns(1)
            .withItemThatMustBeVisible(visibleId);
    }
    void parentSizeChanged() override {
        if(auto* menu=getChildComponent(0); menu && menu->isCurrentlyModal())
            menu->exitModalState(0);
    }
};
static bool good(int pc) { return isPositiveAndBelow(pc,nSlots); }
static String digits(int pc) { return String(pc).paddedLeft('0',3); }
static String display(int pc) { return "PC " + digits(pc); }
static String defaultName(int pc) {return "Preset " + digits(pc);}
static String tidy(String s) {return s.removeCharacters("\r\n\t").trim().substring(0,64);}
static File location(const File& dir, int pc) {
    return dir.getChildFile("Presets").getChildFile(display(pc)+".rmpreset");
}
static constexpr auto presetType = "RingMod.Preset";
struct Patch {
    String name;
    Params val;
    bool operator==(const Patch&) const = default;
};
static var encode(const Patch& patch) {
    var doc(new DynamicObject());
    auto& o = *doc.getDynamicObject();
    o.setProperty("format", presetType);
    o.setProperty("version", 1);
    o.setProperty("name", patch.name);
    auto& p=patch.val;
    #define FIELD(x) o.setProperty(#x, p.x)
    FIELD(loHz); FIELD(hiHz); FIELD(hi); FIELD(side);
    // Older builds only read square. Their fallback for new shapes is sine.
    o.setProperty("square",p.wave==1);
    FIELD(wave); FIELD(touchLPF); FIELD(touchFreq); FIELD(touchSide);
    FIELD(waveCurve); FIELD(waveSym); FIELD(waveFold);
    FIELD(mix); FIELD(lpf); FIELD(touch); FIELD(level); FIELD(altSide); FIELD(altOct); FIELD(altToggle);
    FIELD(altInMs); FIELD(altOutMs); FIELD(touchMemory); FIELD(altReverse);
    FIELD(mode); FIELD(lastMode); FIELD(down); FIELD(seconds);
    FIELD(sync); FIELD(beats); FIELD(width); FIELD(touchRate);
    #undef FIELD
    return doc;
}
// Reject partial, mistyped or out-of-range patches. Missing the entire gliss group
// denotes an earlier fixed-carrier patch. A preset never stores device or project state.
static bool decode(const var& v, Patch& out) {
    if (!v.isObject() || v["format"].toString() != presetType
        || !v["version"].isInt() || int(v["version"]) != 1 || !v["name"].isString()
        || v["name"].toString().length() > 64) return false;
    auto num = [&](const char *k, float& dst, float lo, float hi) {
        auto x = v[k];
        if (!x.isInt() && !x.isDouble()) return false;
        auto f=float(x); if (!std::isfinite(f) || f<lo || f>hi) return false;
        dst=f; return true;
    };
    auto flag = [&](const char *k, bool& dst) {
        auto x=v[k]; if (!x.isBool()) return false;
        dst=bool(x); return true;
    };
    Params p;
    bool square=false;
    if (!num("loHz", p.loHz, .5f, 45) || !num("hiHz", p.hiHz, 18,2400)
        || !flag("hi", p.hi) || !flag("square",square) || !num("side",p.side,-1,1)
        || !num("mix",p.mix,0,1) || !num("lpf",p.lpf,160,16000)
        || !num("touch",p.touch,-1,1) || !num("level",p.level,-30,6)
        || !num("altSide",p.altSide,-2,2) || !num("altOct",p.altOct,-6.644f,6.644f)) return false;
    // Up to 0.1.11 ENV always drove the LPF. Keep the existing touchRate
    // selection in the GLISS group and use fresh defaults for the other routes.
    p.wave=square?1:0;
    if (v.hasProperty("wave") || v.hasProperty("touchLPF")
        || v.hasProperty("touchFreq") || v.hasProperty("touchSide")) {
        if (!v["wave"].isInt() || !isPositiveAndBelow(int(v["wave"]),4)
            || (int(v["wave"])==1)!=square || !flag("touchLPF",p.touchLPF)
            || !flag("touchFreq",p.touchFreq) || !flag("touchSide",p.touchSide)) return false;
        p.wave=int(v["wave"]);
    }
    // Through 0.1.12 no shaping fields were stored. Keep the neutral defaults
    // for those files and reject an incomplete set in a new preset.
    if (v.hasProperty("waveCurve") || v.hasProperty("waveSym") || v.hasProperty("waveFold")) {
        if (!num("waveCurve",p.waveCurve,-1,1) || !num("waveSym",p.waveSym,.1f,.9f)
            || !num("waveFold",p.waveFold,0,1)) return false;
    }
    // Old patches open in MOM, regardless of the last loaded patch.
    if (v.hasProperty("altToggle") && !flag("altToggle",p.altToggle)) return false;
    // 0.1.2 and earlier omit the entire group and use fresh Params defaults.
    // Preserve reversal even when the current GLISS mode does not use it.
    if (v.hasProperty("altInMs") || v.hasProperty("altOutMs")
        || v.hasProperty("touchMemory") || v.hasProperty("altReverse")) {
        if (!num("altInMs",p.altInMs,5,4000) || !num("altOutMs",p.altOutMs,5,4000)
            || !num("touchMemory",p.touchMemory,0,1) || !flag("altReverse",p.altReverse)) return false;
    }
    bool gliss=false;
    for(auto k : {"mode","lastMode","down","seconds","sync","beats","width","touchRate"})
        gliss = gliss || v.hasProperty(k);
    if (gliss) {
        if (!v["mode"].isInt() || !v["lastMode"].isInt()
            || !isPositiveAndBelow(int(v["mode"]),4) || int(v["lastMode"])<1 || int(v["lastMode"])>3
            || !flag("down",p.down) || !flag("sync",p.sync) || !flag("touchRate",p.touchRate)
            || !num("seconds",p.seconds,.1f,50) || !num("beats",p.beats,.25f,16)
            || !num("width",p.width,1,3) || !isPowerOfTwo(int(p.beats*4))
            || p.beats*4!=float(int(p.beats*4))) return false;
        p.mode=int(v["mode"]); p.lastMode=int(v["lastMode"]);
    }
    out={tidy(v["name"].toString()),p};
    return true;
}
static var read(const File& f) {
    if(!f.existsAsFile() || f.getSize()>65536) return {};
    return JSON::parse(f);
}
static bool load(const File& f, Patch& dst) {return decode(read(f),dst);}
static bool atomicWrite(const File& f, const var& data) {
    Patch check;
    if (!decode(data,check) || f.getParentDirectory().createDirectory().failed()) return false;
    TemporaryFile tmp(f,TemporaryFile::useHiddenFile);
    const String text = JSON::toString(data,false,17);
    if (!tmp.getFile().appendData(text.toRawUTF8(),text.getNumBytesAsUTF8()) || tmp.getFile().loadFileAsString()!=text)
        return false;
    Patch reloaded;
    if (!decode(read(tmp.getFile()),reloaded) || !(reloaded==check)) return false;
    return tmp.overwriteTargetFileWithTemporary();
}
static bool backup(const File& dir, const File& file) {
    if(!file.exists()) return true;
    auto path=dir.getChildFile("Backups");
    if (!file.existsAsFile() || path.createDirectory().failed()) return false;
    auto copy=path.getNonexistentChildFile(file.getFileNameWithoutExtension() + " - "
        + Time::getCurrentTime().formatted("%Y-%m-%d %H.%M.%S"),".rmpreset");
    return file.copyFileTo(copy) && copy.hasIdenticalContentTo(file);
}
static bool store(const File& dir,int pc,const Patch& value) {
    if (!good(pc)) return false;
    auto f=location(dir,pc);
    return backup(dir,f) && atomicWrite(f,encode(value));
}
static bool erase(const File& dir,int pc,const Patch& expected) {
    if (!good(pc)) return false;
    auto f=location(dir,pc);
    Patch now;
    return load(f,now) && now==expected && backup(dir,f) && f.deleteFile();
}
} // presets

using namespace presets;
bool readSlot(const File& root, int pc, Params& params, String& name) {
    return good(pc)&&readPreset(location(root,pc),params,name);
}
bool readPreset(const File& file, Params& params, String& name) {
    Patch patch;
    if (!load(file,patch)) return false;
    params=patch.val;
    name=patch.name;
    return true;
}

class Bank::Bar final : public Component, private Timer {
    static Font face(float h, bool bold=false) {
        return Font(FontOptions("Helvetica Neue",h,bold?Font::bold:Font::plain));
    }
    static void bezel(Graphics& g, Rectangle<float> box, Colour fill, bool focus) {
        g.setGradientFill(ColourGradient(fill.brighter(.035f),0,box.getY(),fill.darker(.028f),0,box.getBottom(),false));
        g.fillRoundedRectangle(box,5.f);
        g.setColour(focus ? Colour(0xff084844) : Colour(0xbb443324));
        g.drawRoundedRectangle(box.reduced(1.f),5.f,focus ? 2.8f : 1.65f);
    }
    struct Key final : Button {
        bool isPC=false, isSave=false, dirty=false;
        int direction=0;
        bool nameFocused=false;
        std::function<void()> extra;
        explicit Key(const String& s):Button(s){setWantsKeyboardFocus(false);}
        void mouseDown(const MouseEvent& e) override {
            if (e.mods.isPopupMenu()) { if (extra) extra(); return; }
            Button::mouseDown(e);
        }
        void paintButton(Graphics& g,bool hover,bool held) override {
            auto faceColour=Colour((isPC||direction!=0)?0xfff5eadd:(isSave?0xffe6b455:0xffe1cba7));
            if (hover && isEnabled()) faceColour = held && !isPC ? Colour(0xff0d4440) : faceColour.brighter(.15f);
            auto b=getLocalBounds().toFloat();
            bezel(g,b,faceColour,nameFocused || (hover && isEnabled()));
            auto ink=(!isEnabled()?Colour(0xff8f806d):held && !isPC ? Colour(0xfffff7e8):Colour(0xff14120f));
            g.setColour(ink);
            g.setFont(face(33.f,true));
            if (direction!=0) {
                const float x=b.getCentreX(),y=b.getCentreY();
                Path arrow;
                arrow.startNewSubPath(x-direction*5,y-12);
                arrow.lineTo(x+direction*7,y);
                arrow.lineTo(x-direction*5,y+12);
                g.strokePath(arrow,PathStrokeType(5,PathStrokeType::curved,PathStrokeType::rounded));
            } else if (isPC) {
                g.setColour(Colour(0xff113d3d));
                g.drawFittedText(getButtonText(),getLocalBounds().withTrimmedLeft(18).withWidth(132),Justification::centredLeft,1,.75f);
                Path v;
                const float edge=float(getWidth());
                v.startNewSubPath(edge-36,23); v.lineTo(edge-25,34); v.lineTo(edge-14,23);
                g.strokePath(v,PathStrokeType(4.f,PathStrokeType::curved,PathStrokeType::rounded));
                if (dirty) {g.setColour(Colour(0xffd36b34)); g.fillEllipse(edge-62,22.f,10.f,10.f);}
            } else g.drawFittedText(getButtonText(),getLocalBounds().reduced(6,0),Justification::centred,1);
        }
    };
    Bank& owner;
    const File root;
    Params& current;
    Params beforePreview;
    // The menu selects a SAVE destination without necessarily loading it.
    std::optional<Patch> selectedPatch;
    int selected=0, active=-1;
    bool audition=false, preview=false;
    Key slot{"PC 000"}, recall{"LOAD"}, save{"SAVE"};
    Key previous{String::fromUTF8("上一个预设")}, next{String::fromUTF8("下一个预设")};
    struct PresetName final : Label {
        void paint(Graphics& g) override {
            if (isBeingEdited()) return;
            auto title=getText();
            g.setFont(getFont());
            g.setColour(title.isEmpty()?Colour(0xff85796b):Colour(0xff161512));
            g.drawText(title.isEmpty()?String("Preset name"):title,getLocalBounds(),Justification::centredLeft,true);
        }
        TextEditor* createEditorComponent() override {
            auto* editor=Label::createEditorComponent();
            editor->setInputRestrictions(64);
            editor->setMultiLine(false);
            editor->setReturnKeyStartsNewLine(false);
            editor->setJustification(Justification::centredLeft);
            editor->setBorder({});
            editor->setIndents(0,0);
            editor->setFont(getFont());
            editor->setColour(TextEditor::backgroundColourId,Colours::transparentBlack);
            editor->setColour(TextEditor::textColourId,Colour(0xff161512));
            editor->setColour(TextEditor::highlightColourId,Colour(0xff0c4742));
            editor->setColour(TextEditor::highlightedTextColourId,Colour(0xfffff4df));
            editor->setColour(TextEditor::focusedOutlineColourId,Colours::transparentBlack);
            editor->setColour(TextEditor::outlineColourId,Colours::transparentBlack);
            editor->setColour(CaretComponent::caretColourId,Colour(0xff0c4742));
            return editor;
        }
    } name;
    std::unique_ptr<AlertWindow> edit;
    std::unique_ptr<FileChooser> chooser;
    void notifyMeta() {
        if (owner.onMetaChange) owner.onMetaChange();
    }
    void notifyDisk(int pc) {
        SafePointer<Bar> self(this);
        if (owner.onDiskChange) owner.onDiskChange(pc);
        if (self) self->notifyMeta();
    }
    void timerCallback() override {
        stopTimer();
        save.setButtonText("SAVE");
    }
    void showSaved() {
        save.setButtonText("SAVED");
        startTimer(1200);
    }
    void report(const String& msg) {
        AlertWindow::showMessageBoxAsync(MessageBoxIconType::WarningIcon,"Ring Mod",msg,"OK",this);
    }
    void failure(int pc) {report(display(pc)+String::fromUTF8(" 未写入，请检查预设文件和目录权限。"));}
    void select(int pc,const Patch* item) {
        name.hideEditor(true);
        selected=pc;
        if(item) selectedPatch=*item;
        else selectedPatch.reset();
        slot.setButtonText(display(pc));
        name.setText(item ? item->name : String{},dontSendNotification);
        recall.setEnabled(item!=nullptr);
        timerCallback();
        changed();
    }
    void select(int pc) {
        Patch value;
        select(pc,load(location(root,pc),value)?&value:nullptr);
    }
    void loadPatch(int pc,const Patch& patch) {
        // Do not commit an in-flight name edit from a previous sound. The
        // processor sees exactly one complete state from onLoad below.
        name.hideEditor(true);
        setEditing(false);
        current=patch.val;
        active=pc;
        audition=(pc<0);
        if (good(pc)) select(pc,&patch);
        else {name.setText(patch.name,dontSendNotification); timerCallback(); changed();}
        if (owner.onLoad) owner.onLoad();
    }
    String saveName() const {
        const auto text=tidy(name.getText(true));
        return text.isEmpty()?defaultName(selected):text;
    }
    void writeCurrent() {
        if (preview) return;
        const int pc=selected;
        const Patch snapshot{saveName(),current};
        // All UI operations, including MIDI program events, are serialised on
        // the message thread. No delayed success notification can recall a slot.
        if (!store(root,pc,snapshot)) {failure(pc);return;}
        active=pc;
        audition=false;
        select(pc,&snapshot);
        showSaved();
        notifyDisk(pc);
    }
    void openMenu(PopupMenu& menu,int visibleId,std::function<void(int)> done) {
        auto area=std::make_shared<PresetMenuArea>();
        auto options=area->attach(slot,visibleId).withDeletionCheck(*this);
        menu.setLookAndFeel(&area->look);
        menu.showMenuAsync(options,[area,done=std::move(done)](int result){
            ignoreUnused(area); // The menu and its look live until dismissal.
            done(result);
        });
    }
    void slotMenu() {
        PopupMenu m;
        for (int i=0;i<nSlots;++i) {
            Patch p;
            auto f=location(root,i);
            String text=display(i);
            if (load(f,p)) text+="    "+p.name;
            else if (f.exists()) text+=String::fromUTF8("    [不可用]");
            m.addItem(i+1,text,true,i==selected);
        }
        openMenu(m,selected+1,[self=SafePointer<Bar>(this)](int result){
            if(self && result>0 && result<=nSlots) {
                self->select(result-1);
                self->notifyMeta();
            }
        });
    }
    void renameDialog(int pc,Patch prior) {
        if(edit && edit->isCurrentlyModal()) return;
        edit=std::make_unique<AlertWindow>(display(pc),String::fromUTF8("预设名称"),MessageBoxIconType::NoIcon,this);
        edit->addTextEditor("name",prior.name);
        if (auto* e=edit->getTextEditor("name")) {e->setInputRestrictions(64);e->selectAll();}
        edit->addButton(String::fromUTF8("改名"),1,KeyPress(KeyPress::returnKey));
        edit->addButton(String::fromUTF8("取消"),0,KeyPress(KeyPress::escapeKey));
        edit->enterModalState(true,ModalCallbackFunction::create([self=SafePointer<Bar>(this),pc,prior](int r){
            if(!self || !self->edit || !r) return;
            auto title=tidy(self->edit->getTextEditorContents("name"));
            if (title.isEmpty() || title==prior.name) return;
            Patch now;
            const Patch renamed{title,prior.val};
            if (!load(location(self->root,pc),now) || !(now==prior)
                || !store(self->root,pc,renamed)) { self->failure(pc);return; }
            if (self->selected==pc) self->select(pc,&renamed);
            self->notifyDisk(pc);
        }));
    }
    void deleteDialog(int pc,Patch prior) {
        AlertWindow::showOkCancelBox(MessageBoxIconType::WarningIcon,display(pc),
            String::fromUTF8("从预设库移除「")+prior.name+String::fromUTF8("」？会保留备份。"),
            String::fromUTF8("删除"),String::fromUTF8("取消"),this,
            ModalCallbackFunction::create([self=SafePointer<Bar>(this),pc,prior](int result){
                if(!self || result!=1) return;
                if (!erase(self->root,pc,prior)) {self->failure(pc);return;}
                if (self->active==pc) {self->active=-1;self->audition=true;}
                if (self->selected==pc) self->select(pc,nullptr);
                self->changed();
                self->notifyDisk(pc);
            }));
    }
    void importFile() {
        chooser=std::make_unique<FileChooser>(String::fromUTF8("导入 Ring Mod 预设副本"),root,"*.rmpreset");
        chooser->launchAsync(FileBrowserComponent::openMode|FileBrowserComponent::canSelectFiles,
            [self=SafePointer<Bar>(this)](const FileChooser& c){
                if (!self || c.getResult()==File{}) return;
                if (!self->auditionFile(c.getResult()))
                    self->report(String::fromUTF8("无法读取此 Ring Mod 预设。"));
            });
    }
    void manageMenu() {
        const auto pc=selected;
        Patch p;
        bool ok=load(location(root,pc),p);
        PopupMenu m;
        m.addSectionHeader(display(pc));
        m.addItem(1,String::fromUTF8("改名…"),ok);
        m.addItem(2,String::fromUTF8("删除…"),ok);
        m.addSeparator();
        m.addItem(3,String::fromUTF8("导入副本试听…"));
        openMenu(m,0,[self=SafePointer<Bar>(this),pc,p](int result){
            if (!self) return;
            if (result==1) self->renameDialog(pc,p);
            if (result==2) self->deleteDialog(pc,p);
            if (result==3) self->importFile();
        });
    }
public:
    SlotInfo slotInfo() const {
        return {selected,active,audition,tidy(name.getText(true))};
    }
    void restoreSlotInfo(const SlotInfo& info) {
        // Only compare with disk for the dirty marker and LOAD availability.
        // An edited, moved, or removed PC must never replace the project tone.
        active=good(info.active)?info.active:-1;
        audition=info.audition;
        select(good(info.selected)?info.selected:0);
        if (good(active)) {
            Patch saved;
            if (!(active==selected ? selectedPatch.has_value() : load(location(root,active),saved))) {
                active=-1;
                audition=true;
            }
        }
        name.setText(tidy(info.name),dontSendNotification);
        changed();
    }
    Bar(Bank& b, File d, Params& p):owner(b),root(d),current(p) {
        slot.isPC=true;
        save.isSave=true;
        previous.direction=-1;next.direction=1;
        previous.setComponentID("previousPreset");
        next.setComponentID("nextPreset");
        slot.setComponentID("presetPC");
        slot.setDescription(String::fromUTF8("选择预设槽，右击管理预设"));
        name.setComponentID("presetName");
        recall.setComponentID("loadPreset");
        save.setComponentID("savePreset");
        for(auto* key : {&previous,&slot,&next,&recall,&save}) {
            addAndMakeVisible(key);
            key->setMouseCursor(MouseCursor::PointingHandCursor);
        }
        addAndMakeVisible(name);
        name.setName("Preset name");
        name.setDescription(String::fromUTF8("双击改名，回车结束，Esc 取消，SAVE 写入预设"));
        name.setEditable(false,true,false);
        name.setWantsKeyboardFocus(false);
        name.setFont(face(32.f));
        name.setBorderSize({});
        name.onEditorShow=[this]{slot.nameFocused=true;slot.repaint();};
        name.onEditorHide=[this]{slot.nameFocused=false;slot.repaint();};
        name.onTextChange=[this]{changed();notifyMeta();};
        previous.onClick=[this]{step(-1);};
        next.onClick=[this]{step(1);};
        slot.onClick=[this]{slotMenu();};
        slot.extra=[this]{manageMenu();};
        recall.onClick=[this]{program(selected);};
        save.onClick=[this]{writeCurrent();};
        select(0);
    }
    void resized() override {
        auto row=getLocalBounds().reduced(24,0).withY(12).withHeight(53);
        save.setBounds(row.removeFromRight(134));
        row.removeFromRight(18);
        recall.setBounds(row.removeFromRight(142));
        row.removeFromRight(18);
        previous.setBounds(row.removeFromLeft(70));
        next.setBounds(row.removeFromLeft(70));
        row.removeFromLeft(18);
        // One bezel. The number and disclosure open the menu, the middle edits in place.
        slot.setBounds(row);
        name.setBounds(slot.getBounds().withTrimmedLeft(158).withTrimmedRight(76).reduced(0,3));
    }
    bool step(int direction) {
        if (preview || (direction!=1 && direction!=-1)) return false;
        // Never reload the starting slot when it is the only one, preserving its unsaved edits.
        for (int offset=1;offset<nSlots;++offset) {
            const int pc=(selected+direction*offset+nSlots)%nSlots;
            Patch patch;
            if (load(location(root,pc),patch)) {
                loadPatch(pc,patch);
                return true;
            }
        }
        return false;
    }
    void program(int pc) {
        if (!good(pc)) return;
        Patch patch;
        if (load(location(root,pc),patch)) loadPatch(pc,patch);
        else if (selected==pc) recall.setEnabled(false);
    }
    bool auditionFile(const File& file) {
        Patch value;
        if (!file.hasFileExtension("rmpreset") || !load(file,value)) return false;
        loadPatch(-1,value);
        return true;
    }
    void changed() {
        const bool dirty=audition || (selectedPatch && (
            (preview?beforePreview:current)!=selectedPatch->val ||
            (name.getText()!=selectedPatch->name && saveName()!=selectedPatch->name)));
        if (dirty && isTimerRunning()) timerCallback();
        if (slot.dirty!=dirty) {slot.dirty=dirty;slot.repaint();}
    }
    void setEditing(bool b) {
        if (b&&!preview) beforePreview=current;
        preview=b;
        save.setEnabled(!preview);
        previous.setEnabled(!preview);
        next.setEnabled(!preview);
        changed();
    }
    bool editingName() const {return name.isBeingEdited();}
};

Bank::Bank(File path,Params& p):bar(std::make_unique<Bar>(*this,path,p)) { addAndMakeVisible(*bar); }
Bank::~Bank()=default;
void Bank::resized() {
    bar->setBounds(getLocalBounds());
}
void Bank::changed() {bar->changed();}
void Bank::setEditingAlt(bool b) {bar->setEditing(b);}
bool Bank::editingName() const {return bar->editingName();}
void Bank::programChange(int pc) {bar->program(pc);}
bool Bank::stepPreset(int direction) {return bar->step(direction);}
bool Bank::auditionFile(const File& file) {return bar->auditionFile(file);}
SlotInfo Bank::slotInfo() const {return bar->slotInfo();}
void Bank::restoreSlotInfo(const SlotInfo& info) {bar->restoreSlotInfo(info);}
void Bank::saveSession() {if(onMetaChange) onMetaChange();}
} // rm
