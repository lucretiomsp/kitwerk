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
    if (playingSlice >= 0)
        session.player.stop (Player::previewVoice);

    sample = std::move (s);
    cuts.clear();
    hoverCut = dragCut = playingSlice = playhead = -1;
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
void SliceView::setCuts (std::vector<int> wanted)
{
    std::sort (wanted.begin(), wanted.end());
    cuts.clear();
    int last = 0;

    for (auto c : wanted)
    {
        if (c - last >= getMinGap() && getLength() - c >= getMinGap() && static_cast<int> (cuts.size()) < maxCuts)
        {
            cuts.push_back (c);
            last = c;
        }
    }

    hoverCut = dragCut = -1;
    changed();
}

void SliceView::removeCut (int index)
{
    cuts.erase (cuts.begin() + index);
    hoverCut = dragCut = -1;
    changed();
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

int SliceView::findCutNear (int x, int tolerance) const
{
    int best = -1, distance = tolerance + 1;

    for (int i = 0; i < static_cast<int> (cuts.size()); ++i)
        if (const int d = std::abs (sampleToX (cuts[static_cast<size_t> (i)]) - x); d < distance)
        {
            best = i;
            distance = d;
        }

    return best;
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
    const int cut = e.y >= getWaveArea().getY() ? findCutNear (e.x, 4) : -1;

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

    if (sample == nullptr)
        return;

    const int cut = findCutNear (e.x, 4);

    if (e.y < getWaveArea().getY())     // the number strip: listen
    {
        const int pos = xToSample (e.x);
        playingSlice = static_cast<int> (std::upper_bound (cuts.begin(), cuts.end(), pos) - cuts.begin());
        const auto n = static_cast<size_t> (playingSlice);
        session.player.play (Player::previewVoice, sample, {}, n == 0 ? 0 : cuts[n - 1], n < cuts.size() ? cuts[n] : getLength());
        repaint();
    }
    else if (e.mods.isPopupMenu())
    {
        if (cut >= 0)
            removeCut (cut);
    }
    else if (cut >= 0)
    {
        dragCut = cut;
    }
    else if (e.getNumberOfClicks() == 1)
    {
        const int pos = snapToZero (xToSample (e.x));
        auto wanted = cuts;
        wanted.push_back (pos);
        std::sort (wanted.begin(), wanted.end());

        // Too close to a cut or an end: leave the cuts alone
        const auto it = std::find (wanted.begin(), wanted.end(), pos);
        const int before = it == wanted.begin() ? 0 : *(it - 1);
        const int after = it + 1 == wanted.end() ? getLength() : *(it + 1);

        if (pos - before < getMinGap() || after - pos < getMinGap())
            return;

        setCuts (std::move (wanted));
        dragCut = findCutNear (sampleToX (pos), 1);     // keep dragging to place it
    }
}

void SliceView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragCut < 0 || ! e.mouseWasDraggedSinceMouseDown())
        return;

    const auto n = static_cast<size_t> (dragCut);
    const int lo = (n == 0 ? 0 : cuts[n - 1]) + getMinGap();
    const int hi = (n + 1 < cuts.size() ? cuts[n + 1] : getLength()) - getMinGap();
    cuts[n] = juce::jlimit (lo, juce::jmax (lo, hi), snapToZero (xToSample (e.x)));
    changed();
}

void SliceView::mouseUp (const juce::MouseEvent&)
{
    if (playingSlice >= 0)
        session.player.stop (Player::previewVoice);

    dragCut = playingSlice = -1;
    repaint();

    if (cuts != cutsAtMouseDown && onEdit)
        onEdit (cuts.size() > cutsAtMouseDown.size() ? "CUT" : cuts.size() < cutsAtMouseDown.size() ? "DELETE CUT" : "MOVE CUT");
}

void SliceView::mouseDoubleClick (const juce::MouseEvent& e)
{
    // The first click of a double-click on empty waveform has just added a cut: this takes it away again
    if (e.y >= getWaveArea().getY())
        if (const int cut = findCutNear (e.x, 4); cut >= 0)
        {
            removeCut (cut);

            if (onEdit)
                onEdit ("DELETE CUT");
        }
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
    const int p = playingSlice >= 0 ? session.player.getPosition (Player::previewVoice) : -1;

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
        const int x1 = i < cuts.size() ? sampleToX (cuts[i]) : sampleToX (getLength());
        const bool playing = static_cast<int> (i) == playingSlice;

        if (x1 < r.getX() || x0 > r.getRight())
            continue;

        if (playing || i % 2 == 1)
        {
            g.setColour (playing ? Palette::accent.withAlpha (0.18f) : juce::Colour (0x14ffffff));
            g.fillRect (x0, r.getY(), x1 - x0, r.getHeight());
        }

        const juce::Rectangle<int> tab (x0, r.getY() - stripHeight, x1 - x0, stripHeight - 1);
        g.setColour (playing ? Palette::centreBar : Palette::panel);
        g.fillRect (tab);

        if (tab.getWidth() > 4)
            drawAmigaBevel (g, tab, playing, 1);

        g.setColour (Palette::panelTextHi);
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

    for (int i = 0; i < static_cast<int> (cuts.size()); ++i)
    {
        g.setColour (i == hoverCut || i == dragCut ? Palette::panelTextHi : Palette::accent);
        g.fillRect (sampleToX (cuts[static_cast<size_t> (i)]), r.getY() - stripHeight, 1, r.getHeight() + stripHeight);
    }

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
    for (auto* b : { &autoButton, &clearButton, &divideButton, &padsButton, &zoomOut, &zoomIn, &zoomFull })
    {
        b->setWantsKeyboardFocus (false);
        b->setMouseClickGrabsKeyboardFocus (false);
        addAndMakeVisible (b);
    }

    addAndMakeVisible (info);
    addAndMakeVisible (countBox);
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

    view.setCuts (s.cuts);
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

    const auto addPart = [&] (const Sample& s)
    {
        if (parts.empty())
            rate = s.rate;

        // Silence after anything too short to be a slice
        auto part = resample (s.buffer, s.rate / rate);
        const int shortest = static_cast<int> (std::ceil (minCardSamples * rate / cardRate));
        part.setSize (part.getNumChannels(), juce::jmax (part.getNumSamples(), shortest), true, true);
        total += part.getNumSamples();
        channels = juce::jmax (channels, part.getNumChannels());
        parts.push_back (std::move (part));
    };

    if (old != nullptr)
        addPart (*old);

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
        auto starts = findTransientSlices (s->buffer, s->rate, countBox.getValue());
        starts.erase (starts.begin());      // always 0
        view.setCuts (std::move (starts));
        edited ("AUTO SLICE");
    }
}

void Slicer::divide (bool toPads)
{
    const auto s = view.getSample();

    if (s == nullptr || (needCard && ! needCard()))
        return;

    if (view.getCuts().empty())
    {
        session.say ("CLICK ON THE WAVEFORM TO CUT IT FIRST", true);
        return;
    }

    const bool instrument = toPads && needsInstrument();
    const auto result = (instrument ? makeInstrument : divideSample) (*s, file.getFileNameWithoutExtension(), view.getCuts(), session.card);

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

    info.setText (loaded ? file.getFileName() + (numFiles > 1 ? " +" + juce::String (numFiles - 1) : juce::String()) + "   " + juce::String (view.getLength() / view.getSample()->rate, 2) + " s   "
                             + juce::String (n + 1) + (n == 0 ? " SLICE" : " SLICES")
                         : juce::String());

    for (auto* b : { &autoButton, &clearButton, &divideButton, &padsButton, &zoomOut, &zoomIn, &zoomFull })
        b->setEnabled (loaded);

    padsButton.setButtonText (needsInstrument() ? "DIVIDE > MULTI" : "DIVIDE > PADS");

    scrollBar.setRangeLimits (0.0, juce::jmax (1, view.getLength()), juce::dontSendNotification);
    scrollBar.setCurrentRange (view.getViewStart(), view.getViewLength(), juce::dontSendNotification);
}

void Slicer::paint (juce::Graphics& g)      { g.fillAll (Palette::panel); }

void Slicer::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (26);
    info.setBounds (top);

    auto bar = r.removeFromBottom (28).withTrimmedTop (2);
    autoButton.setBounds (bar.removeFromLeft (64));
    countBox.setBounds (bar.removeFromLeft (170));
    clearButton.setBounds (bar.removeFromLeft (70));
    padsButton.setBounds (bar.removeFromRight (140));
    divideButton.setBounds (bar.removeFromRight (90));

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
