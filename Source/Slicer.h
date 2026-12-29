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
/** The waveform and its cuts.
    Click: add a cut.  Drag a cut: move it.  Right- or double-click a cut: delete it.
    Hold the mouse on a slice's number (the strip on top): play that slice.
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
    void setCuts (std::vector<int>);

    double getViewStart() const                     { return viewStart; }
    double getViewLength() const                    { return viewLength; }
    int getLength() const                           { return sample != nullptr ? sample->buffer.getNumSamples() : 0; }
    void setViewStart (double);
    void zoom (double factor, int anchorX = -1);
    void zoomAll();

    std::function<void()> onChange;                 // cuts or visible range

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
    std::vector<int> cuts;
    std::vector<std::pair<float, float>> peaks;
    bool peaksDirty = true;
    int hoverCut = -1, dragCut = -1, playingSlice = -1, playhead = -1;
    double viewStart = 0.0, viewLength = 1.0;

    juce::Rectangle<int> getWaveArea() const        { return getLocalBounds().reduced (2).withTrimmedTop (stripHeight); }
    double samplesPerPixel() const                  { return viewLength / juce::jmax (1, getWaveArea().getWidth()); }
    int sampleToX (int) const;
    int xToSample (int) const;
    int findCutNear (int x, int tolerance) const;
    int getMinGap() const;                          // in source samples
    int snapToZero (int) const;
    void removeCut (int index);
    void rebuildPeaks();
    void changed();
    void timerCallback() override;
};

//==============================================================================
/** SliceView + its tool bar. DIVIDE writes the slices as files. */
class Slicer  : public juce::Component,
                public juce::DragAndDropTarget,
                public juce::FileDragAndDropTarget,
                private juce::ScrollBar::Listener
{
public:
    explicit Slicer (Session&);

    void open (const juce::File&);
    void autoSlice();
    SliceView& getView()                            { return view; }

    /** The files written, and whether they go to the pads too. */
    std::function<void (const std::vector<juce::File>&, bool toPads)> onDivided;
    /** Returns false if there's no card (and asks for one). */
    std::function<bool()> needCard;

    void divide (bool toPads);

    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;

private:
    Session& session;
    juce::File file;
    SliceView view;
    InfoBox info { "SLICER" };
    juce::TextButton autoButton { "AUTO" }, clearButton { "CLEAR" }, divideButton { "DIVIDE" }, padsButton { "DIVIDE > PADS" };
    juce::TextButton zoomOut { "-" }, zoomIn { "+" }, zoomFull { "ALL" };
    ValueBox countBox { "SLICES", 2, SliceView::maxCuts + 1, 8, 1, 4 };
    juce::ScrollBar scrollBar { false };

    void update();
    void scrollBarMoved (juce::ScrollBar*, double start) override   { view.setViewStart (start); }
};

} // namespace kw
