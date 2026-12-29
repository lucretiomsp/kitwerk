#pragma once

#include "Kit.h"
#include "Widgets.h"

namespace kw
{

/** Shared by the whole window. */
struct Session
{
    Card card;
    SampleCache cache;
    Player player;
    Kit kit;
    std::function<void (const juce::String&, bool isError)> say;
};

/** Files dragged from the browser: an array of full paths. */
juce::Array<juce::File> getDraggedFiles (const juce::var& description);

//==============================================================================
/** The waveform, its cuts and its end: what comes after the end is in no slice.
    Double-click: add a cut.  Drag a cut: move it.  Right- or double-click a cut: delete it.
    Drag END: move the end.  Right- or double-click it: back to the end of the sample.
    Click: select a slice.  Hold the mouse on a slice's number (the strip on top): play it too.
    Wheel: zoom around the pointer, sideways: scroll.
*/
class SliceView  : public juce::Component,
                   private juce::Timer
{
public:
    static constexpr int maxCuts = 63, stripHeight = 20;

    explicit SliceView (Session&);

    void setSample (SamplePtr);
    SamplePtr getSample() const                     { return sample; }
    const std::vector<int>& getCuts() const         { return cuts; }
    void setCuts (std::vector<int> wanted)          { setCuts (std::move (wanted), end); }
    void setCuts (std::vector<int>, int newEnd);
    /** Where the last slice ends. */
    int getEnd() const                              { return end; }

    double getViewStart() const                     { return viewStart; }
    double getViewLength() const                    { return viewLength; }
    int getLength() const                           { return sample != nullptr ? sample->buffer.getNumSamples() : 0; }
    void setViewStart (double);
    void zoom (double factor, int anchorX = -1);
    void zoomAll();

    static constexpr int wholeSample = -1;
    int getSelectedSlice() const                    { return selectedSlice; }
    void selectSlice (int);                         // or wholeSample
    bool isPlaying() const                          { return playing; }
    void playSelected();
    void stopPlaying();

    /** Shown over the waveform while files are dragged; empty = no drag. */
    void setDropText (const juce::String&);

    std::function<void()> onChange;                 // cuts, visible range, selection, playing or not
    std::function<void (const juce::String&)> onEdit;   // cuts and end, by mouse: once per click or drag

    void paint (juce::Graphics&) override;
    void resized() override                         { peaksDirty = true; }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    Session& session;
    SamplePtr sample;
    std::vector<int> cuts, cutsAtMouseDown;
    std::vector<std::pair<float, float>> peaks;
    bool peaksDirty = true;
    int end = 0, endAtMouseDown = 0, dragOffset = 0;
    int hoverCut = -1, dragCut = -1;                // cuts.size() = the end
    int selectedSlice = wholeSample, playingSlice = wholeSample, playhead = -1, playCount = 0;
    bool playing = false, playingWhileHeld = false;
    double viewStart = 0.0, viewLength = 1.0;
    juce::String dropText;

    juce::Rectangle<int> getWaveArea() const        { return getLocalBounds().reduced (2).withTrimmedTop (stripHeight); }
    double samplesPerPixel() const                  { return viewLength / juce::jmax (1, getWaveArea().getWidth()); }
    int sampleToX (int) const;
    int xToSample (int) const;
    int findMarkerAt (juce::Point<int>) const;      // a cut, cuts.size() = the end, or -1
    bool isEnd (int marker) const                   { return marker == static_cast<int> (cuts.size()); }
    juce::Rectangle<int> getEndFlag() const;
    void moveEnd (int);
    int getMinGap() const;                          // in source samples
    int snapToZero (int) const;
    int getSliceStart (int slice) const             { return slice <= 0 ? 0 : cuts[static_cast<size_t> (slice - 1)]; }
    int getSliceEnd (int slice) const               { return slice < 0 || slice >= static_cast<int> (cuts.size()) ? end : cuts[static_cast<size_t> (slice)]; }
    int getSliceAt (int x) const;
    bool ownsVoice() const                          { return session.player.getPlayCount (Player::previewVoice) == playCount; }
    void addCut (int x);
    void removeCut (int index);
    void rebuildPeaks();
    void changed();
    void timerCallback() override;
};

//==============================================================================
/** SliceView + its tool bar. DIVIDE writes the slices as files.
    More slices than pads: DIVIDE > PADS becomes DIVIDE > MULTI, which makes a Multi Player instrument.
    Files dropped on the waveform are joined onto its end, each one a new slice; dropped on the bars, they replace it.
*/
class Slicer  : public juce::Component,
                public juce::DragAndDropTarget,
                public juce::FileDragAndDropTarget,
                private juce::ScrollBar::Listener
{
public:
    explicit Slicer (Session&);

    void open (const juce::File&);
    /** Joins them on at END (what's after it is dropped), at the rate of what's there. Nothing there: they become the sample. */
    void append (const juce::Array<juce::File>&);
    void autoSlice();
    /** Empties the slicer; the file stays. */
    void removeSample();
    /** The selected slice, or the whole sample. */
    void playOrStop()                               { view.isPlaying() ? view.stopPlaying() : view.playSelected(); }
    SliceView& getView()                            { return view; }

    /** For undo. The audio is shared, not copied. */
    struct State
    {
        SamplePtr sample;
        std::vector<int> cuts;
        int end = 0;
        juce::File file;
        int numFiles = 0;

        bool operator== (const State&) const = default;
    };

    State getState() const                          { return { view.getSample(), view.getCuts(), view.getEnd(), file, numFiles }; }
    void setState (const State&);
    /** After every edit, with a name for it. */
    std::function<void (const juce::String&)> onEdit;

    /** The files written, and whether they go to the pads too. */
    std::function<void (const std::vector<juce::File>&, bool toPads)> onDivided;
    /** The samples of the instrument written. */
    std::function<void (const std::vector<juce::File>&)> onInstrument;
    /** Returns false if there's no card (and asks for one). */
    std::function<bool()> needCard;

    /** toPads: with more slices than pads, makes an instrument instead. */
    void divide (bool toPads);

    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragMove (const SourceDetails& d) override                 { showDrop (d.localPosition.y); }
    void itemDragExit (const SourceDetails&) override                   { view.setDropText ({}); }
    void itemDropped (const SourceDetails&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragMove (const juce::StringArray&, int, int y) override   { showDrop (y); }
    void fileDragExit (const juce::StringArray&) override               { view.setDropText ({}); }
    void filesDropped (const juce::StringArray&, int, int) override;

private:
    Session& session;
    juce::File file;            // the first one: DIVIDE names the slices after it
    int numFiles = 0;
    SliceView view;
    InfoBox info { "SLICER" };
    juce::TextButton autoButton { "AUTO" }, clearButton { "CLEAR" }, divideButton { "DIVIDE" }, padsButton { "DIVIDE > PADS" };
    juce::TextButton zoomOut { "-" }, zoomIn { "+" }, zoomFull { "ALL" }, playButton { "PLAY" }, removeButton { "REMOVE" };
    ValueBox countBox { "SLICES", 2, SliceView::maxCuts + 1, 8, 1, 4 };
    ValueBox sliceBox { "SLICE", 0, 1, 0, 1, 4 };      // 0 = the whole sample
    juce::Rectangle<int> hintArea;
    juce::ScrollBar scrollBar { false };

    bool needsInstrument() const                    { return static_cast<int> (view.getCuts().size()) + 1 > Kit::numPads; }
    void update();
    void edited (const juce::String& what)          { if (onEdit) onEdit (what); }
    bool dropReplaces (int y) const                 { return view.getSample() != nullptr && ! view.getBounds().contains (view.getX(), y); }
    void showDrop (int y);
    void drop (const juce::Array<juce::File>&, int y);
    void scrollBarMoved (juce::ScrollBar*, double start) override   { view.setViewStart (start); }
};

} // namespace kw
