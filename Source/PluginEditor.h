#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"

namespace ZMColours
{
    const juce::Colour bg      { 0xff16181d };
    const juce::Colour panel   { 0xff1f2229 };
    const juce::Colour panelHi { 0xff292d36 };
    const juce::Colour line    { 0xff2f3440 };
    const juce::Colour text    { 0xffe6e8ec };
    const juce::Colour dim     { 0xff8c93a1 };
    const juce::Colour accent  { 0xffff8a3d };
    const juce::Colour teal    { 0xff3dd6c6 };
    const juce::Colour red     { 0xffff5c5c };

    /** Colour per round-robin slot. */
    juce::Colour forRR (int rr);
}

class ZoneMapperEditor;

//==============================================================================
/** Shared view state: which keys are visible, and which zones are selected. */
struct ViewState
{
    float viewLo = 21.0f, viewHi = 109.0f;   // visible key range (A0..C8 in C3=60 naming: A-1..C7)
    juce::StringArray selected;              // zone ids

    bool isSelected (const juce::String& id) const { return selected.contains (id); }
};

//==============================================================================
class MapGrid : public juce::Component,
                public juce::FileDragAndDropTarget,
                public juce::SettableTooltipClient
{
public:
    MapGrid (ZoneMapperProcessor&, ViewState&, ZoneMapperEditor&);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int x, int) override { dropKey = (int) xToKey ((float) x); repaint(); }
    void fileDragMove (const juce::StringArray&, int x, int) override  { dropKey = (int) xToKey ((float) x); repaint(); }
    void fileDragExit (const juce::StringArray&) override              { dropKey = -1; repaint(); }
    void filesDropped (const juce::StringArray&, int x, int y) override;

    void tick();   // called by the editor's timer (flashes zones as they play)

    float keyToX (float key) const;
    float xToKey (float x) const;
    float velToY (float vel) const;
    float yToVel (float y) const;
    juce::Rectangle<float> zoneRect (const Zone&) const;

private:
    enum class Drag { none, move, resizeLeft, resizeRight, resizeTop, resizeBottom, rubberBand };
    int zoneAt (juce::Point<float>, bool cycle) const;
    Drag edgeAt (const Zone&, juce::Point<float>) const;

    ZoneMapperProcessor& processor;
    ViewState& view;
    ZoneMapperEditor& editor;

    Drag drag = Drag::none;
    juce::String dragZoneId, collapseOnUpId;
    juce::Point<float> dragStart;
    std::vector<Zone> dragOriginal;   // selected zones at mouse-down
    bool undoPushed = false;
    juce::Rectangle<float> rubber;
    int dropKey = -1;
    int lastClickedIndex = -1;
    juce::String hoverText;

    std::vector<juce::uint32> lastHits;
    std::map<juce::String, float> flash;
};

//==============================================================================
/** A chromatic keyboard aligned with the grid's columns. Click to play. */
class KeyStrip : public juce::Component, private juce::MidiKeyboardState::Listener
{
public:
    KeyStrip (ZoneMapperProcessor&, ViewState&, MapGrid&);
    ~KeyStrip() override;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    void handleNoteOn (juce::MidiKeyboardState*, int, int, float) override  { triggerAsyncRepaint(); }
    void handleNoteOff (juce::MidiKeyboardState*, int, int, float) override { triggerAsyncRepaint(); }
    void triggerAsyncRepaint() { juce::MessageManager::callAsync ([sp = juce::Component::SafePointer<KeyStrip> (this)] { if (sp) sp->repaint(); }); }
    void play (const juce::MouseEvent&);

    ZoneMapperProcessor& processor;
    ViewState& view;
    MapGrid& grid;
    int heldNote = -1;
};

//==============================================================================
class ZoneList : public juce::Component, private juce::TableListBoxModel
{
public:
    ZoneList (ZoneMapperProcessor&, ViewState&, ZoneMapperEditor&);
    void resized() override { table.setBounds (getLocalBounds()); }
    void refresh();

private:
    int getNumRows() override;
    void paintRowBackground (juce::Graphics&, int row, int w, int h, bool selected) override;
    void paintCell (juce::Graphics&, int row, int col, int w, int h, bool selected) override;
    void selectedRowsChanged (int lastRowSelected) override;
    void cellDoubleClicked (int row, int col, const juce::MouseEvent&) override;
    void deleteKeyPressed (int) override;

    ZoneMapperProcessor& processor;
    ViewState& view;
    ZoneMapperEditor& editor;
    juce::TableListBox table;
    bool updating = false;
};

//==============================================================================
/** Waveform with draggable start / end / loop markers for one zone. */
class WaveEditor : public juce::Component
{
public:
    explicit WaveEditor (ZoneMapperProcessor&);
    void setZone (const juce::String& zoneId);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;

private:
    enum class Marker { none, start, end, loopStart, loopEnd };
    Marker markerAt (float x) const;
    float fracToX (double f) const;
    double xToFrac (float x) const;

    ZoneMapperProcessor& processor;
    juce::String zoneId;
    Marker dragging = Marker::none;
};

//==============================================================================
class Inspector : public juce::Component
{
public:
    Inspector (ZoneMapperProcessor&, ViewState&, ZoneMapperEditor&);
    void refresh();
    void paint (juce::Graphics&) override;
    void resized() override;

private:
    struct Field
    {
        juce::Label label;
        juce::Slider slider { juce::Slider::LinearBar, juce::Slider::TextBoxLeft };
        std::function<void (Zone&, double)> apply;
        std::function<double (const Zone&)> read;
    };
    void addField (const juce::String& name, double lo, double hi, double step,
                   std::function<double (const Zone&)> read, std::function<void (Zone&, double)> apply,
                   bool isNote = false, const juce::String& suffix = {});
    void applyToSelection (const std::function<void (Zone&)>&, bool pushUndo);

    ZoneMapperProcessor& processor;
    ViewState& view;
    ZoneMapperEditor& editor;
    std::vector<std::unique_ptr<Field>> fields;
    juce::ToggleButton oneShot { "One-shot (ignore note-off)" }, loop { "Loop" };
    juce::TextButton audition { "Audition" }, remove { "Remove" };
    WaveEditor wave;
    juce::String header, subHeader;
    bool updating = false;
};

//==============================================================================
class ZoneMapperEditor : public juce::AudioProcessorEditor,
                         private juce::ChangeListener,
                         private juce::Timer
{
public:
    explicit ZoneMapperEditor (ZoneMapperProcessor&);
    ~ZoneMapperEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

    // Called by the child components
    void selectionChanged();
    void setStatus (const juce::String&);
    void showDropMenu (const juce::Array<juce::File>& files, int key, const juce::String& onZoneId);
    void audition (const Zone&);
    void deleteSelected();
    std::vector<Zone*> selectedZones (Instrument&) const;   // in list order

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback() override;
    void refreshAll();
    void fitView();
    void showToolsMenu();
    void showExportMenu();
    void openProject();
    void saveProject (bool saveAs);
    void addSamples();
    void addZones (std::vector<Zone> zones, const juce::String& description);
    void setupGlobal (juce::Slider&, juce::Label&, const juce::String& name, double lo, double hi, double skewCentre,
                      std::function<float& (GlobalSettings&)> field, const juce::String& suffix);

    ZoneMapperProcessor& processor;
    juce::LookAndFeel_V4 lnf;
    juce::TooltipWindow tooltips { this, 600 };
    ViewState view;

    juce::TextButton newButton { "New" }, openButton { "Open..." }, saveButton { "Save" }, saveAsButton { "Save As..." },
                     addButton { "Add Samples..." }, toolsButton { "Tools" }, exportButton { "Export" },
                     undoButton { "Undo" }, redoButton { "Redo" };

    MapGrid grid;
    KeyStrip keys;
    ZoneList list;
    Inspector inspector;

    juce::Slider attack, decay, sustain, release, volume, velSens;
    juce::Label attackL, decayL, sustainL, releaseL, volumeL, velSensL, rrModeL;
    juce::ComboBox rrMode;
    juce::Label status, titleLabel;
    bool updatingGlobals = false;
    size_t lastZoneCount = 0;
    juce::File lastProjectFile;
    juce::TextButton fitButton { "Zoom to fit" };
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ZoneMapperEditor)
};
