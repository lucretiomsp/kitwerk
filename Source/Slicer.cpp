#include "Slicer.h"
#include "TransientSlicer.h"

namespace kw
{

juce::Array<juce::File> getDraggedFiles (const juce::var& description)
{
    juce::Array<juce::File> files;

    if (const auto* list = description.getArray())
        for (const auto& path : *list)
            files.add (juce::File (path.toString()));

    return files;
}

//==============================================================================
SliceView::SliceView (Session& s) : session (s)
{
    setOpaque (true);
    startTimerHz (40);
}

void SliceView::setSample (SamplePtr s)
{
    stopPlaying();
    sample = std::move (s);
    cuts.clear();
    end = getLength();
    hoverCut = dragCut = -1;
    selectedSlice = wholeSample;
    zoomAll();
}

void SliceView::changed()
{
    peaksDirty = true;
    repaint();

    if (onChange)
        onChange();
}

int SliceView::getMinGap() const
{
    return sample == nullptr ? 1 : juce::jmax (1, static_cast<int> (std::ceil (minCardSamples * sample->rate / cardRate)));
}

/** Sorted, and never closer to each other or the ends than the shortest sample the Tonverk takes. */
void SliceView::setCuts (std::vector<int> wanted, int newEnd)
{
    const int oldEnd = std::exchange (end, juce::jlimit (juce::jmin (getMinGap(), getLength()), getLength(), newEnd));
    std::sort (wanted.begin(), wanted.end());
    const auto old = std::exchange (cuts, {});
    int last = 0;

    for (auto c : wanted)
    {
        if (c - last >= getMinGap() && end - c >= getMinGap() && static_cast<int> (cuts.size()) < maxCuts)
        {
            cuts.push_back (c);
            last = c;
        }
    }

    hoverCut = dragCut = -1;

    if (cuts != old)
    {
        stopPlaying();
        selectedSlice = wholeSample;
    }
    else if (end != oldEnd)
    {
        stopPlaying();
    }

    changed();
}

/** Selects the slice that starts there. */
void SliceView::addCut (int x)
{
    const int pos = snapToZero (xToSample (x));
    const int slice = static_cast<int> (std::upper_bound (cuts.begin(), cuts.end(), pos) - cuts.begin());

    // Too close to a cut or an end: leave the cuts alone
    if (pos - getSliceStart (slice) < getMinGap() || getSliceEnd (slice) - pos < getMinGap() || static_cast<int> (cuts.size()) >= maxCuts)
        return;

    stopPlaying();
    cuts.insert (cuts.begin() + slice, pos);
    selectedSlice = slice + 1;
    changed();
}

void SliceView::removeCut (int index)
{
    stopPlaying();
    cuts.erase (cuts.begin() + index);
    hoverCut = dragCut = -1;

    if (selectedSlice > index)
        --selectedSlice;

    changed();
}

/** Not before the last cut. */
void SliceView::moveEnd (int s)
{
    const int first = juce::jmin (getLength(), (cuts.empty() ? 0 : cuts.back()) + getMinGap());
    s = juce::jlimit (first, getLength(), s);

    if (s != end)
    {
        stopPlaying();
        end = s;
        changed();
    }
}

//==============================================================================
int SliceView::getSliceAt (int x) const
{
    return static_cast<int> (std::upper_bound (cuts.begin(), cuts.end(), xToSample (x)) - cuts.begin());
}

void SliceView::selectSlice (int slice)
{
    selectedSlice = juce::jlimit (wholeSample, static_cast<int> (cuts.size()), slice);
    repaint();

    if (onChange)
        onChange();
}

void SliceView::playSelected()
{
    if (sample == nullptr)
        return;

    session.player.play (Player::previewVoice, sample, {}, getSliceStart (selectedSlice), getSliceEnd (selectedSlice));
    playCount = session.player.getPlayCount (Player::previewVoice);
    playingSlice = selectedSlice;
    playing = true;
    repaint();

    if (onChange)
        onChange();
}

void SliceView::stopPlaying()
{
    if (! playing)
        return;

    if (ownsVoice())        // else the browser has taken it over
        session.player.stop (Player::previewVoice);

    playing = playingWhileHeld = false;
    playhead = -1;
    repaint();

    if (onChange)
        onChange();
}

//==============================================================================
void SliceView::setViewStart (double start)
{
    viewStart = juce::jlimit (0.0, juce::jmax (0.0, getLength() - viewLength), start);
    changed();
}

void SliceView::zoomAll()
{
    viewLength = juce::jmax (1, getLength());
    setViewStart (0.0);
}

void SliceView::setDropText (const juce::String& text)
{
    if (dropText != text)
    {
        dropText = text;
        repaint();
    }
}

void SliceView::zoom (double factor, int anchorX)
{
    const auto r = getWaveArea();

    if (getLength() == 0 || r.getWidth() <= 0)
        return;

    const double proportion = anchorX < 0 ? 0.5 : juce::jlimit (0.0, 1.0, (anchorX - r.getX()) / static_cast<double> (r.getWidth()));
    const double anchor = viewStart + proportion * viewLength;
    const double length = getLength();
    viewLength = juce::jlimit (juce::jmin (length, 64.0), length, viewLength * factor);
    setViewStart (anchor - proportion * viewLength);
}

int SliceView::sampleToX (int s) const
{
    return static_cast<int> (juce::jlimit (-1.0e5, 1.0e5, std::floor (getWaveArea().getX() + (s - viewStart) / samplesPerPixel())));
}

int SliceView::xToSample (int x) const
{
    return juce::jlimit (0, juce::jmax (0, getLength() - 1), juce::roundToInt (viewStart + (x - getWaveArea().getX()) * samplesPerPixel()));
}

int SliceView::findMarkerAt (juce::Point<int> p) const
{
    int best = -1, distance = 5;

    for (int i = 0; i < static_cast<int> (cuts.size()); ++i)
        if (const int d = std::abs (sampleToX (cuts[static_cast<size_t> (i)]) - p.x); d < distance)
        {
            best = i;
            distance = d;
        }

    if (sample != nullptr && (std::abs (sampleToX (end) - p.x) < distance || (best < 0 && getEndFlag().contains (p))))
        best = static_cast<int> (cuts.size());

    return best;
}

/** The handle at the bottom, left of the end: also in reach when the end is at the edge. */
juce::Rectangle<int> SliceView::getEndFlag() const
{
    return { sampleToX (end) - 34, getWaveArea().getBottom() - 18, 34, 18 };
}

/** The nearest zero crossing within 2 ms, so slices start and end without a click. */
int SliceView::snapToZero (int s) const
{
    const auto& b = sample->buffer;
    const auto value = [&b] (int i)
    {
        float v = 0.0f;

        for (int ch = 0; ch < b.getNumChannels(); ++ch)
            v += b.getSample (ch, i);

        return v;
    };

    for (int d = 0; d < static_cast<int> (0.002 * sample->rate); ++d)
        for (const int i : { s - d, s + d })
            if (i > 0 && i < getLength() && (value (i - 1) <= 0.0f) != (value (i) <= 0.0f))
                return i;

    return s;
}

//==============================================================================
void SliceView::mouseMove (const juce::MouseEvent& e)
{
    const int cut = e.y >= getWaveArea().getY() ? findMarkerAt (e.getPosition()) : -1;

    if (cut != hoverCut)
    {
        hoverCut = cut;
        setMouseCursor (cut >= 0 ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void SliceView::mouseExit (const juce::MouseEvent&)
{
    hoverCut = -1;
    repaint();
}

void SliceView::mouseDown (const juce::MouseEvent& e)
{
    cutsAtMouseDown = cuts;
    endAtMouseDown = end;

    if (sample == nullptr)
        return;

    const int cut = findMarkerAt (e.getPosition());
    const bool afterEnd = xToSample (e.x) >= end;

    if (e.y < getWaveArea().getY())     // the number strip: listen
    {
        if (afterEnd)
            return;

        selectSlice (getSliceAt (e.x));
        playSelected();
        playingWhileHeld = true;
    }
    else if (e.mods.isPopupMenu())
    {
        if (isEnd (cut))
            moveEnd (getLength());
        else if (cut >= 0)
            removeCut (cut);
    }
    else if (cut >= 0)
    {
        dragCut = cut;
        dragOffset = isEnd (cut) ? sampleToX (end) - e.x : 0;       // the flag is beside the end
    }
    else if (! afterEnd)
    {
        selectSlice (getSliceAt (e.x));
    }
}

void SliceView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragCut < 0 || ! e.mouseWasDraggedSinceMouseDown())
        return;

    if (isEnd (dragCut))
    {
        const int x = e.x + dragOffset;
        moveEnd (x >= sampleToX (getLength()) ? getLength() : snapToZero (xToSample (x)));
        return;
    }

    stopPlaying();
    const auto n = static_cast<size_t> (dragCut);
    const int lo = (n == 0 ? 0 : cuts[n - 1]) + getMinGap();
    const int hi = (n + 1 < cuts.size() ? cuts[n + 1] : end) - getMinGap();
    cuts[n] = juce::jlimit (lo, juce::jmax (lo, hi), snapToZero (xToSample (e.x)));
    changed();
}

void SliceView::mouseUp (const juce::MouseEvent&)
{
    if (playingWhileHeld)
        stopPlaying();

    dragCut = -1;
    repaint();

    if (cuts != cutsAtMouseDown && onEdit)
        onEdit (cuts.size() < cutsAtMouseDown.size() ? "DELETE CUT" : "MOVE CUT");
    else if (end != endAtMouseDown && onEdit)
        onEdit ("MOVE END");
}

void SliceView::mouseDoubleClick (const juce::MouseEvent& e)
{
    // Also called for a third click, which must not take the new cut away again
    if (sample == nullptr || e.y < getWaveArea().getY() || e.mods.isPopupMenu() || e.getNumberOfClicks() != 2)
        return;

    const auto before = cuts.size();

    if (const int cut = findMarkerAt (e.getPosition()); isEnd (cut))
    {
        if (end != getLength())
        {
            moveEnd (getLength());

            if (onEdit)
                onEdit ("MOVE END");
        }
    }
    else if (cut >= 0)
        removeCut (cut);
    else
        addCut (e.x);

    if (cuts.size() != before && onEdit)
        onEdit (cuts.size() > before ? "CUT" : "DELETE CUT");
}

void SliceView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    const float dx = w.isReversed ? -w.deltaX : w.deltaX, dy = w.isReversed ? -w.deltaY : w.deltaY;

    if (std::abs (dx) > std::abs (dy))
        setViewStart (viewStart - static_cast<double> (dx) * viewLength * 0.5);
    else if (! juce::exactlyEqual (dy, 0.0f))
        zoom (std::pow (2.0, static_cast<double> (-dy) * 4.0), e.x);
}

void SliceView::timerCallback()
{
    if (! playing)
        return;

    const int p = ownsVoice() ? session.player.getPosition (Player::previewVoice) : -1;

    if (p < 0)
    {
        stopPlaying();
        return;
    }

    if (p != playhead)
    {
        playhead = p;
        repaint();
    }
}

//==============================================================================
void SliceView::rebuildPeaks()
{
    peaksDirty = false;
    peaks.clear();
    const auto r = getWaveArea();

    if (sample == nullptr || r.getWidth() <= 0)
        return;

    const auto& b = sample->buffer;

    for (int x = 0; x < r.getWidth(); ++x)
    {
        const int s0 = juce::jlimit (0, getLength() - 1, static_cast<int> (viewStart + x * samplesPerPixel()));
        // one sample of overlap keeps the trace connected when zoomed in
        const int s1 = juce::jlimit (s0 + 1, getLength(), static_cast<int> (viewStart + (x + 1) * samplesPerPixel()) + 1);
        juce::Range<float> range = b.findMinMax (0, s0, s1 - s0);

        for (int ch = 1; ch < b.getNumChannels(); ++ch)
            range = range.getUnionWith (b.findMinMax (ch, s0, s1 - s0));

        peaks.emplace_back (range.getStart(), range.getEnd());
    }
}

void SliceView::paint (juce::Graphics& g)
{
    g.fillAll (Palette::patternBg);
    drawAmigaBevel (g, getLocalBounds(), true);
    const auto r = getWaveArea();

    if (sample == nullptr)
    {
        g.setColour (Palette::dimText);
        g.setFont (uiFont (14.0f));
        g.drawText ("DROP SAMPLES HERE TO SLICE THEM", getLocalBounds(), juce::Justification::centred);

        if (dropText.isNotEmpty())
        {
            g.setColour (Palette::accent);
            g.drawRect (r, 3);
        }

        return;
    }

    if (peaksDirty)
        rebuildPeaks();

    g.reduceClipRegion (getLocalBounds().reduced (2));
    const auto numSlices = cuts.size() + 1;
    g.setFont (uiFont (13.0f));

    for (size_t i = 0; i < numSlices; ++i)
    {
        const int x0 = sampleToX (i == 0 ? 0 : cuts[i - 1]);
        const int x1 = i < cuts.size() ? sampleToX (cuts[i]) : sampleToX (end);
        const bool lit = playing && (playingSlice == wholeSample || static_cast<int> (i) == playingSlice);
        const bool selected = static_cast<int> (i) == selectedSlice;

        if (x1 < r.getX() || x0 > r.getRight())
            continue;

        if (lit || selected || i % 2 == 1)
        {
            g.setColour (lit ? Palette::accent.withAlpha (0.18f) : selected ? Palette::centreBar.withAlpha (0.7f) : juce::Colour (0x14ffffff));
            g.fillRect (x0, r.getY(), x1 - x0, r.getHeight());
        }

        const juce::Rectangle<int> tab (x0, r.getY() - stripHeight, x1 - x0, stripHeight - 1);
        g.setColour (lit || selected ? Palette::centreBar : Palette::panel);
        g.fillRect (tab);

        if (tab.getWidth() > 4)
            drawAmigaBevel (g, tab, lit, 1);

        g.setColour (selected ? Palette::accent : Palette::panelTextHi);
        g.drawText (juce::String (static_cast<int> (i) + 1), tab.withLeft (juce::jmax (tab.getX(), r.getX())).reduced (5, 0),
                    juce::Justification::centredLeft, false);
    }

    const float middle = static_cast<float> (r.getCentreY()), half = static_cast<float> (r.getHeight()) * 0.48f;
    g.setColour (Palette::scopeTrace);

    for (size_t x = 0; x < peaks.size(); ++x)
    {
        const float top = middle - juce::jlimit (-1.0f, 1.0f, peaks[x].second) * half;
        const float bottom = middle - juce::jlimit (-1.0f, 1.0f, peaks[x].first) * half;
        g.fillRect (static_cast<float> (r.getX() + static_cast<int> (x)), top, 1.0f, juce::jmax (1.0f, bottom - top));
    }

    const int endX = sampleToX (end);

    if (end < getLength() && endX < r.getRight())       // in no slice
    {
        g.setColour (Palette::patternBg.withAlpha (0.7f));
        g.fillRect (r.withLeft (juce::jmax (r.getX(), endX)));
    }

    for (int i = 0; i < static_cast<int> (cuts.size()); ++i)
    {
        g.setColour (i == hoverCut || i == dragCut ? Palette::panelTextHi : Palette::accent);
        g.fillRect (sampleToX (cuts[static_cast<size_t> (i)]), r.getY() - stripHeight, 1, r.getHeight() + stripHeight);
    }

    // The line is left of the end, to be seen when that's the edge
    const auto flag = getEndFlag();
    g.setColour (isEnd (hoverCut) || isEnd (dragCut) ? Palette::panelTextHi : Palette::accent);
    g.fillRect (endX - 2, r.getY() - stripHeight, 2, r.getHeight() + stripHeight);
    g.fillRect (flag);
    g.setColour (Palette::patternBg);
    g.drawText ("END", flag, juce::Justification::centred, false);

    if (playhead >= 0)
    {
        g.setColour (Palette::panelTextHi);
        g.fillRect (sampleToX (playhead), r.getY(), 1, r.getHeight());
    }

    if (dropText.isNotEmpty())
    {
        const auto box = r.withSizeKeepingCentre (juce::jmin (r.getWidth(), 260), 36);
        g.setColour (Palette::patternBg.withAlpha (0.9f));
        g.fillRect (box);
        g.setColour (Palette::accent);
        g.drawRect (r, 3);
        g.drawRect (box, 1);
        g.setFont (uiFont (16.0f));
        g.drawText (dropText, box, juce::Justification::centred);
    }
}

//==============================================================================
Slicer::Slicer (Session& s) : session (s), view (s)
{
    for (auto* b : { &autoButton, &clearButton, &divideButton, &padsButton, &zoomOut, &zoomIn, &zoomFull, &playButton, &removeButton })
    {
        b->setWantsKeyboardFocus (false);
        b->setMouseClickGrabsKeyboardFocus (false);
        addAndMakeVisible (b);
    }

    addAndMakeVisible (info);
    addAndMakeVisible (countBox);
    addAndMakeVisible (sliceBox);
    addAndMakeVisible (view);
    addAndMakeVisible (scrollBar);
    scrollBar.setAutoHide (false);
    scrollBar.addListener (this);

    autoButton.onClick   = [this] { autoSlice(); };
    clearButton.onClick  = [this] { view.setCuts ({}); edited ("CLEAR CUTS"); };
    divideButton.onClick = [this] { divide (false); };
    padsButton.onClick   = [this] { divide (true); };
    zoomOut.onClick      = [this] { view.zoom (2.0); };
    zoomIn.onClick       = [this] { view.zoom (0.5); };
    zoomFull.onClick     = [this] { view.zoomAll(); };
    playButton.onClick   = [this] { playOrStop(); };
    removeButton.onClick = [this] { removeSample(); };
    sliceBox.formatter   = [] (int v) { return v == 0 ? juce::String ("ALL") : juce::String (v); };
    sliceBox.onValueChange = [this] (int v) { view.selectSlice (v - 1); view.playSelected(); };
    view.onChange        = [this] { update(); };
    view.onEdit          = [this] (const juce::String& what) { edited (what); };
    update();
}

void Slicer::setState (const State& s)
{
    file = s.file;
    numFiles = s.numFiles;

    if (s.sample != view.getSample())       // else keep the zoom
        view.setSample (s.sample);

    view.setCuts (s.cuts, s.end);
}

void Slicer::open (const juce::File& f)
{
    juce::String error;

    if (auto s = session.cache.get (f, error))
    {
        file = f;
        numFiles = 1;
        view.setSample (std::move (s));
        edited ("LOAD " + f.getFileName());
    }
    else
    {
        session.say (error, true);
    }
}

void Slicer::append (const juce::Array<juce::File>& files)
{
    const auto old = view.getSample();
    auto cuts = view.getCuts();
    auto first = file;
    double rate = 0.0;      // the first sample sets it
    int total = 0, channels = 1, added = 0;
    std::vector<juce::AudioBuffer<float>> parts;
    juce::StringArray problems;

    const auto addPart = [&] (const Sample& s, int end = std::numeric_limits<int>::max())
    {
        if (parts.empty())
            rate = s.rate;

        // Silence after anything too short to be a slice
        auto part = resample (s.buffer, s.rate / rate);
        const int shortest = static_cast<int> (std::ceil (minCardSamples * rate / cardRate));
        part.setSize (part.getNumChannels(), juce::jmax (juce::jmin (part.getNumSamples(), end), shortest), true, true);
        total += part.getNumSamples();
        channels = juce::jmax (channels, part.getNumChannels());
        parts.push_back (std::move (part));
    };

    if (old != nullptr)
        addPart (*old, view.getEnd());

    for (const auto& f : files)
    {
        juce::String error;
        const auto s = session.cache.get (f, error);

        if (s == nullptr)
        {
            problems.add (error);
            continue;
        }

        if (parts.empty())
        {
            first = f;
        }
        else
        {
            if (static_cast<int> (cuts.size()) >= SliceView::maxCuts)
            {
                problems.add ("NO MORE THAN " + juce::String (SliceView::maxCuts + 1) + " SLICES");
                break;
            }

            if (total / rate + s->buffer.getNumSamples() / s->rate > maxLoadSeconds)
            {
                problems.add ("NO ROOM FOR " + f.getFileName() + " (10 MINUTES AT MOST)");
                continue;
            }

            cuts.push_back (total);
        }

        addPart (*s);
        ++added;
    }

    if (added > 0)
    {
        auto joined = std::make_shared<Sample>();
        joined->rate = rate;
        joined->buffer.setSize (channels, total);
        int start = 0;

        for (const auto& part : parts)
        {
            for (int ch = 0; ch < channels; ++ch)       // mono goes to both sides
                joined->buffer.copyFrom (ch, start, part, juce::jmin (ch, part.getNumChannels() - 1), 0, part.getNumSamples());

            start += part.getNumSamples();
        }

        file = first;
        numFiles = (old != nullptr ? numFiles : 0) + added;
        view.setSample (std::move (joined));
        view.setCuts (std::move (cuts));
        edited ("ADD " + juce::String (added) + (added == 1 ? " SAMPLE" : " SAMPLES"));
    }

    if (! problems.isEmpty())
        session.say (problems.joinIntoString (", "), true);
    else if (added > 0)
        session.say ("ADDED " + juce::String (added) + (added == 1 ? " SAMPLE" : " SAMPLES"), false);
}

void Slicer::autoSlice()
{
    if (const auto s = view.getSample())
    {
        auto starts = findTransientSlices (s->buffer, view.getEnd(), s->rate, countBox.getValue());
        starts.erase (starts.begin());      // always 0
        view.setCuts (std::move (starts));
        edited ("AUTO SLICE");
    }
}

void Slicer::removeSample()
{
    if (view.getSample() == nullptr)
        return;

    const auto name = file.getFileName();
    file = juce::File();
    numFiles = 0;
    view.setSample ({});
    edited ("REMOVE " + name);
}

void Slicer::divide (bool toPads)
{
    const auto s = view.getSample();

    if (s == nullptr || (needCard && ! needCard()))
        return;

    if (view.getCuts().empty())
    {
        session.say ("DOUBLE-CLICK ON WAVE TO CREATE SLICE FIRST", true);
        return;
    }

    const bool instrument = toPads && needsInstrument();
    const auto result = (instrument ? makeInstrument : divideSample) (*s, file.getFileNameWithoutExtension(), view.getCuts(), view.getEnd(), session.card);

    if (result.error.isNotEmpty())
        session.say (result.error, true);
    else if (instrument)
    {
        if (onInstrument)
            onInstrument (result.files);
    }
    else if (onDivided)
        onDivided (result.files, toPads);
}

void Slicer::update()
{
    const bool loaded = view.getSample() != nullptr;
    const auto n = static_cast<int> (view.getCuts().size());

    info.setText (loaded ? file.getFileName() + (numFiles > 1 ? " +" + juce::String (numFiles - 1) : juce::String()) + "   " + juce::String (view.getEnd() / view.getSample()->rate, 2) + " s   "
                             + juce::String (n + 1) + (n == 0 ? " SLICE" : " SLICES")
                         : juce::String());

    for (auto* b : { &autoButton, &clearButton, &divideButton, &padsButton, &zoomOut, &zoomIn, &zoomFull, &playButton, &removeButton })
        b->setEnabled (loaded);

    playButton.setButtonText (view.isPlaying() ? "STOP" : "PLAY");
    sliceBox.setEnabled (loaded);
    sliceBox.setMaximum (loaded ? n + 1 : 0);
    sliceBox.setValue (view.getSelectedSlice() + 1, juce::dontSendNotification);
    padsButton.setButtonText (needsInstrument() ? "DIVIDE > MULTI" : "DIVIDE > PADS");

    scrollBar.setRangeLimits (0.0, juce::jmax (1, view.getLength()), juce::dontSendNotification);
    scrollBar.setCurrentRange (view.getViewStart(), view.getViewLength(), juce::dontSendNotification);
}

void Slicer::paint (juce::Graphics& g)
{
    g.fillAll (Palette::panel);
    g.setColour (Palette::accent);
    g.setFont (uiFont (14.0f));
    g.drawText ("DOUBLE-CLICK ON WAVE TO CREATE SLICE  SPACE = PLAY", hintArea, juce::Justification::centredLeft);
}

void Slicer::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (26);
    removeButton.setBounds (top.removeFromRight (80));
    info.setBounds (top);

    auto bar = r.removeFromBottom (28).withTrimmedTop (2);
    autoButton.setBounds (bar.removeFromLeft (64));
    countBox.setBounds (bar.removeFromLeft (170));
    clearButton.setBounds (bar.removeFromLeft (70));
    padsButton.setBounds (bar.removeFromRight (140));
    divideButton.setBounds (bar.removeFromRight (90));

    auto listen = r.removeFromBottom (28).withTrimmedTop (2);
    playButton.setBounds (listen.removeFromLeft (64));
    sliceBox.setBounds (listen.removeFromLeft (170));
    hintArea = listen.withTrimmedLeft (10);

    auto scroll = r.removeFromBottom (20).withTrimmedTop (2);
    zoomOut.setBounds (scroll.removeFromLeft (28));
    zoomIn.setBounds (scroll.removeFromLeft (28));
    zoomFull.setBounds (scroll.removeFromLeft (44));
    scrollBar.setBounds (scroll);
    view.setBounds (r);
}

bool Slicer::isInterestedInDragSource (const SourceDetails& d)      { return ! getDraggedFiles (d.description).isEmpty(); }
void Slicer::itemDropped (const SourceDetails& d)                   { drop (getDraggedFiles (d.description), d.localPosition.y); }

bool Slicer::isInterestedInFileDrag (const juce::StringArray& paths)
{
    return ! paths.isEmpty() && std::all_of (paths.begin(), paths.end(), [this] (const juce::String& p) { return session.cache.canRead (juce::File (p)); });
}

void Slicer::filesDropped (const juce::StringArray& paths, int, int y)
{
    juce::Array<juce::File> files;

    for (const auto& p : paths)
        files.add (juce::File (p));

    drop (files, y);
}

void Slicer::showDrop (int y)
{
    view.setDropText (view.getSample() == nullptr ? "LOAD" : dropReplaces (y) ? "REPLACE" : "ADD TO THE END");
}

void Slicer::drop (const juce::Array<juce::File>& files, int y)
{
    view.setDropText ({});

    if (dropReplaces (y))
    {
        juce::String error;

        // Keep what's there if none of them can be read
        if (std::none_of (files.begin(), files.end(), [&] (const juce::File& f) { return session.cache.get (f, error) != nullptr; }))
        {
            session.say (error, true);
            return;
        }

        view.setSample ({});
    }

    append (files);
}

} // namespace kw
