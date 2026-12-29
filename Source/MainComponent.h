#pragma once

#include "Slicer.h"

namespace kw
{

//==============================================================================
/** The left pane: folders, samples and kits.
    Click a sample: hear it.  Double-click: folder = enter, sample = put on the pad, kit = open.
    Drag samples onto a pad or the slicer.  Drop a folder here: show it.
*/
class Browser  : public juce::Component,
                 public juce::FileDragAndDropTarget,
                 private juce::ListBoxModel
{
public:
    explicit Browser (Session&);

    void setFolder (const juce::File&);
    juce::File getFolder() const                    { return folder; }
    void refresh()                                  { setFolder (folder); }
    void select (const std::vector<juce::File>&);
    juce::File getSelected() const;

    std::function<void (const juce::File&)> onOpenSample, onOpenKit, onSlice;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override    { setHot (true); }
    void fileDragExit (const juce::StringArray&) override               { setHot (false); }
    void filesDropped (const juce::StringArray&, int, int) override;

private:
    Session& session;
    bool hot = false;
    void setHot (bool h)                                                { hot = h; repaint(); }
    juce::File folder;
    std::vector<juce::File> files;
    juce::ListBox list { {}, this };
    juce::TextButton upButton { "UP" }, homeButton { "HOME" }, cardButton { "CARD" }, kitsButton { "KITS" }, sliceButton { "SLICE" };

    void hear (int row);
    void activate (int row);

    int getNumRows() override                       { return static_cast<int> (files.size()); }
    void paintListBoxItem (int, juce::Graphics&, int, int, bool) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override   { activate (row); }
    void returnKeyPressed (int row) override        { activate (row); }
    void selectedRowsChanged (int row) override;
    juce::var getDragSourceDescription (const juce::SparseSet<int>&) override;
};

//==============================================================================
class PadButton  : public juce::Component,
                   public juce::DragAndDropTarget,
                   public juce::FileDragAndDropTarget
{
public:
    PadButton (Session&, int index);

    std::function<void()> onPress;
    std::function<void (const juce::Array<juce::File>&)> onFiles;
    void setSelected (bool);
    void setLit (bool);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override                   { if (onPress) onPress(); }

    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragEnter (const SourceDetails&) override                  { setHot (true); }
    void itemDragExit (const SourceDetails&) override                   { setHot (false); }
    void itemDropped (const SourceDetails&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override    { setHot (true); }
    void fileDragExit (const juce::StringArray&) override               { setHot (false); }
    void filesDropped (const juce::StringArray&, int, int) override;

private:
    Session& session;
    const int index;
    bool selected = false, hot = false, lit = false;
    void setHot (bool h)                                                { hot = h; repaint(); }
};

//==============================================================================
/** The MULTI tab: the instrument DIVIDE > MULTI made last, a row for each note and its sample.
    Click a row, or up / down keys: hear it.
*/
class InstrumentView  : public juce::Component,
                        private juce::ListBoxModel
{
public:
    explicit InstrumentView (Session&);

    /** One sample per key, from firstSliceNote up. */
    void setSamples (const std::vector<juce::File>&);
    const std::vector<juce::File>& getSamples() const   { return samples; }

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized() override;

private:
    Session& session;
    std::vector<juce::File> samples;
    InfoBox info { "MULTI" };
    juce::ListBox list { {}, this };

    void hear (int row);

    int getNumRows() override                       { return static_cast<int> (samples.size()); }
    void paintListBoxItem (int, juce::Graphics&, int, int, bool) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override     { hear (row); }
    void selectedRowsChanged (int row) override;
};

//==============================================================================
/** Leaves undo / redo to the window, which has one history for everything. */
class NameEditor  : public juce::TextEditor
{
public:
    static bool isUndoKey (const juce::KeyPress& k)     { return k == juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0); }
    static bool isRedoKey (const juce::KeyPress& k)
    {
        return k == juce::KeyPress ('z', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0)
            || k == juce::KeyPress ('y', juce::ModifierKeys::commandModifier, 0);
    }

    bool keyPressed (const juce::KeyPress& k) override  { return ! isUndoKey (k) && ! isRedoKey (k) && juce::TextEditor::keyPressed (k); }
};

//==============================================================================
class MainComponent  : public juce::Component,
                       public juce::DragAndDropContainer,
                       private juce::ListBoxModel,
                       private juce::Timer
{
public:
    /** settings may be null (tests): nothing is remembered then. */
    explicit MainComponent (juce::PropertiesFile* settings);
    ~MainComponent() override;

    Session& getSession()                           { return session; }
    Slicer& getSlicer()                             { return slicer; }
    void setCard (const juce::File&);
    void openKit (const juce::File&);
    void addToPad (int pad, const juce::Array<juce::File>&);
    void selectPad (int);
    void playPad (int);
    void save();
    void undo();
    void redo();
    bool isDirty() const;

    /** Runs next, after asking if the kit has unsaved changes. */
    void ifDiscardable (std::function<void()> next);

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    bool keyStateChanged (bool isKeyDown) override;

private:
    juce::PropertiesFile* settings;
    Session session;
    Look look;

    juce::TextButton newButton { "NEW" }, saveButton { "SAVE" }, undoButton { "UNDO" }, redoButton { "REDO" }, cardButton;
    juce::Label nameLabel { {}, "KIT" };
    NameEditor nameEditor;
    Browser browser { session };
    juce::TextButton padsTab { "PADS" }, multiTab { "MULTI" };     // what's above the slicer
    InstrumentView instrument { session };
    std::vector<std::unique_ptr<PadButton>> padButtons;

    InfoBox padInfo { "PAD" };
    juce::ListBox slotList { {}, this };
    juce::TextButton removeButton { "REMOVE" }, clearButton { "CLEAR PAD" }, sliceButton { "SLICE" }, reverseButton { "REVERSE" };
    ValueBox volumeBox { "VOL", -48, 12, 0, 1, 6 }, panBox { "PAN", -64, 63, 0, 1, 8 }, tuneBox { "TUNE", -24, 24, 0, 1, 12 };
    juce::ComboBox roundRobinBox;
    Slicer slicer { session };
    bool spaceIsDown = false;
    InfoBox status { "STATUS" };

    std::shared_ptr<juce::FileChooser> chooser;
    int selectedPad = 0;

    struct Round { int count = 0, last = -1; };
    std::array<Round, Kit::numPads> rounds {};          // round robin while auditioning
    juce::Random random;
    bool cardShown = false;

    /** Everything as it was after an edit. */
    struct Step
    {
        Kit kit;
        Slicer::State slicer;
        int kitVersion = 0, kitNumber = 0;  // another version = edited, another number = another kit (NEW, opened)
        int pad = -1;                       // the one edited
        juce::String what, mergeKey;
    };

    static constexpr size_t maxSteps = 200, maxStepBytes = 512 * 1024 * 1024;
    std::vector<Step> steps;
    size_t currentStep = 0;
    juce::uint32 lastEditTime = 0;
    int kitVersion = 0, lastKitVersion = 0, kitNumber = 0;
    std::map<juce::String, int> savedVersions { { juce::String(), 0 } };    // by kit file; no file = a new kit

    int cardCheckTicks = 0;

    Pad& getPad()                                   { return session.kit.pads[static_cast<size_t> (selectedPad)]; }
    void say (const juce::String&, bool isError);
    void addStep (const juce::String& what, int pad, const juce::String& mergeKey);
    void showStep (size_t, int pad);
    void updateButtons();
    void kitEdited (const juce::String& what, int pad = -1, const juce::String& mergeKey = {});
    void kitReplaced (const juce::String& what);        // NEW, opened
    void slicerEdited (const juce::String& what);
    void padEdited (const juce::String& what, bool merge = false);      // the selected one
    void showMulti (bool);                              // or the pads
    void refreshPad();
    void refreshAll();
    void chooseCard();
    bool needCard();
    void saveNow();
    void slicesDivided (const std::vector<juce::File>&, bool toPads);
    void instrumentMade (const std::vector<juce::File>& samples);
    void timerCallback() override;

    int getNumRows() override;
    void paintListBoxItem (int, juce::Graphics&, int, int, bool) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override;
    void deleteKeyPressed (int row) override;
};

} // namespace kw
