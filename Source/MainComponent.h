#pragma once

#include "Slicer.h"

namespace kw
{

//==============================================================================
/** The left pane: folders, samples and kits.
    Click a sample: hear it.  Double-click: folder = enter, sample = put on the pad, kit = open.
    Drag samples onto a pad or the slicer.
*/
class Browser  : public juce::Component,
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
    void resized() override;

private:
    Session& session;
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

    /** Runs next, after asking if the kit has unsaved changes. */
    void ifDiscardable (std::function<void()> next);

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;

private:
    juce::PropertiesFile* settings;
    Session session;
    Look look;

    juce::TextButton newButton { "NEW" }, saveButton { "SAVE" }, cardButton;
    juce::Label nameLabel { {}, "KIT" };
    juce::TextEditor nameEditor;
    Browser browser { session };
    std::vector<std::unique_ptr<PadButton>> padButtons;

    InfoBox padInfo { "PAD" };
    juce::ListBox slotList { {}, this };
    juce::TextButton removeButton { "REMOVE" }, clearButton { "CLEAR PAD" }, sliceButton { "SLICE" }, reverseButton { "REVERSE" };
    ValueBox volumeBox { "VOL", -48, 12, 0, 1, 6 }, panBox { "PAN", -64, 63, 0, 1, 8 }, tuneBox { "TUNE", -24, 24, 0, 1, 12 };
    Slicer slicer { session };
    InfoBox status { "STATUS" };

    std::shared_ptr<juce::FileChooser> chooser;
    int selectedPad = 0;
    std::array<size_t, Kit::numPads> nextRound {};      // round robin while auditioning
    bool dirty = false, cardShown = false;
    int cardCheckTicks = 0;

    Pad& getPad()                                   { return session.kit.pads[static_cast<size_t> (selectedPad)]; }
    void say (const juce::String&, bool isError);
    void setDirty (bool);
    void padChanged();                                  // edited: refresh + mark unsaved
    void refreshPad();
    void refreshAll();
    void chooseCard();
    bool needCard();
    void save();
    void saveNow();
    void slicesDivided (const std::vector<juce::File>&, bool toPads);
    void timerCallback() override;

    int getNumRows() override;
    void paintListBoxItem (int, juce::Graphics&, int, int, bool) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override;
    void deleteKeyPressed (int row) override;
};

} // namespace kw
