#include "MainComponent.h"
#include <set>

namespace kw
{

namespace
{
    void setUp (juce::Component& parent, std::initializer_list<juce::TextButton*> buttons)
    {
        for (auto* b : buttons)
        {
            b->setWantsKeyboardFocus (false);
            b->setMouseClickGrabsKeyboardFocus (false);
            parent.addAndMakeVisible (b);
        }
    }

    void drawRow (juce::Graphics& g, int width, int height, bool selected)
    {
        g.fillAll (selected ? Palette::centreBar : Palette::valueBg);
        g.setFont (uiFont (13.0f, false));
        juce::ignoreUnused (width, height);
    }
}

//==============================================================================
Browser::Browser (Session& s) : session (s)
{
    setUp (*this, { &upButton, &homeButton, &cardButton, &kitsButton, &sliceButton });
    addAndMakeVisible (list);
    list.setRowHeight (18);
    list.setMultipleSelectionEnabled (true);
    list.setOutlineThickness (0);

    upButton.onClick   = [this] { const auto from = folder; setFolder (folder.getParentDirectory()); select ({ from }); };
    homeButton.onClick = [this] { setFolder (juce::File::getSpecialLocation (juce::File::userHomeDirectory)); };

    cardButton.onClick = [this]
    {
        if (session.card.isValid())
            setFolder (session.card.getUser().isDirectory() ? session.card.getUser() : session.card.root);
        else
            session.say ("NO CARD: CLICK 'NO CARD' ON TOP TO CHOOSE IT", true);
    };

    kitsButton.onClick = [this]
    {
        if (session.card.isValid() && session.card.getKitFolder().isDirectory())
            setFolder (session.card.getKitFolder());
        else
            session.say ("NO USER/DRUM SETS FOLDER YET", true);
    };

    sliceButton.onClick = [this]
    {
        if (const auto f = getSelected(); f.existsAsFile() && onSlice)
            onSlice (f);
    };
}

void Browser::setFolder (const juce::File& f)
{
    folder = f;
    files.clear();

    auto found = f.findChildFiles (juce::File::findFilesAndDirectories | juce::File::ignoreHiddenFiles, false);
    found.sort();

    for (const bool wantFolders : { true, false })
        for (const auto& child : found)
            if (child.isDirectory() == wantFolders && ! child.getFileName().startsWithChar ('.')
                && (wantFolders || session.cache.canRead (child) || child.hasFileExtension ("eldrum")))
                files.push_back (child);

    list.deselectAllRows();
    list.updateContent();
    list.scrollToEnsureRowIsOnscreen (0);
    repaint();
}

void Browser::select (const std::vector<juce::File>& wanted)
{
    juce::SparseSet<int> rows;
    int first = -1;

    for (int i = 0; i < getNumRows(); ++i)
        if (std::find (wanted.begin(), wanted.end(), files[static_cast<size_t> (i)]) != wanted.end())
        {
            rows.addRange ({ i, i + 1 });
            first = first < 0 ? i : first;
        }

    list.setSelectedRows (rows, juce::dontSendNotification);

    if (first >= 0)
        list.scrollToEnsureRowIsOnscreen (first);
}

juce::File Browser::getSelected() const
{
    const int row = list.getSelectedRow();
    return juce::isPositiveAndBelow (row, static_cast<int> (files.size())) ? files[static_cast<size_t> (row)] : juce::File();
}

void Browser::hear (int row)
{
    if (! juce::isPositiveAndBelow (row, getNumRows()))
        return;

    const auto& f = files[static_cast<size_t> (row)];

    if (f.isDirectory() || f.hasFileExtension ("eldrum"))
        return;

    juce::String error;

    if (auto s = session.cache.get (f, error))
        session.player.play (Player::previewVoice, std::move (s));
    else
        session.say (error, true);
}

void Browser::activate (int row)
{
    if (! juce::isPositiveAndBelow (row, getNumRows()))
        return;

    const auto f = files[static_cast<size_t> (row)];

    if (f.isDirectory())
        setFolder (f);
    else if (f.hasFileExtension ("eldrum"))
        onOpenKit (f);
    else
        onOpenSample (f);
}

void Browser::listBoxItemClicked (int row, const juce::MouseEvent& e)
{
    if (e.getNumberOfClicks() == 1 && ! e.mods.isShiftDown() && ! e.mods.isCommandDown())
        hear (row);
}

void Browser::selectedRowsChanged (int row)
{
    // Up / down keys; clicks are handled above
    if (list.getNumSelectedRows() == 1 && ! juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
        hear (row);
}

juce::var Browser::getDragSourceDescription (const juce::SparseSet<int>& rows)
{
    juce::Array<juce::var> paths;

    for (int i = 0; i < rows.size(); ++i)
        if (const auto& f = files[static_cast<size_t> (rows[i])]; f.existsAsFile() && ! f.hasFileExtension ("eldrum"))
            paths.add (f.getFullPathName());

    return paths.isEmpty() ? juce::var() : juce::var (paths);
}

void Browser::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (! juce::isPositiveAndBelow (row, getNumRows()))
        return;

    const auto& f = files[static_cast<size_t> (row)];
    drawRow (g, width, height, selected);
    g.setColour (f.isDirectory() ? Palette::folderText : f.hasFileExtension ("eldrum") ? Palette::accent : Palette::valueText);
    g.drawText (f.getFileName() + (f.isDirectory() ? "/" : ""), 6, 0, width - 8, height, juce::Justification::centredLeft, true);
}

void Browser::paint (juce::Graphics& g)
{
    g.fillAll (Palette::panel);
    auto r = getLocalBounds();
    r.removeFromTop (26);
    const auto path = r.removeFromTop (22);
    g.setColour (Palette::valueBg);
    g.fillRect (path);
    drawAmigaBevel (g, path, true, 1);
    g.setColour (Palette::dimText);
    g.setFont (uiFont (12.0f, false));

    // The end of a long path is the part that matters
    auto text = folder.getFullPathName();
    const int maxChars = juce::jmax (8, (path.getWidth() - 12) / juce::jmax (1, juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), "M")));

    if (text.length() > maxChars)
        text = ".." + text.getLastCharacters (maxChars - 2);

    g.drawText (text, path.reduced (6, 0), juce::Justification::centredLeft, false);
    drawAmigaBevel (g, list.getBounds().expanded (2), true);
}

void Browser::paintOverChildren (juce::Graphics& g)
{
    if (hot)
    {
        g.setColour (Palette::accent);
        g.drawRect (list.getBounds(), 2);
    }
}

bool Browser::isInterestedInFileDrag (const juce::StringArray& paths)
{
    return paths.size() == 1 && juce::File (paths[0]).isDirectory();
}

void Browser::filesDropped (const juce::StringArray& paths, int, int)
{
    setHot (false);
    setFolder (juce::File (paths[0]));
}

void Browser::resized()
{
    auto r = getLocalBounds();
    auto bar = r.removeFromTop (26);
    const int w = bar.getWidth() / 5;

    for (auto* b : { &upButton, &homeButton, &cardButton, &kitsButton })
        b->setBounds (bar.removeFromLeft (w));

    sliceButton.setBounds (bar);
    r.removeFromTop (22);
    list.setBounds (r.reduced (2));
}

//==============================================================================
PadButton::PadButton (Session& s, int i) : session (s), index (i)
{
    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);
}

void PadButton::setSelected (bool s)    { if (selected != s) { selected = s; repaint(); } }
void PadButton::setLit (bool l)         { if (lit != l) { lit = l; repaint(); } }

void PadButton::paint (juce::Graphics& g)
{
    auto& pad = session.kit.pads[static_cast<size_t> (index)];
    auto r = getLocalBounds();
    g.setColour (hot ? Palette::centreBar : lit ? Palette::bevelLight : Palette::panel);
    g.fillRect (r);
    drawAmigaBevel (g, r, lit);

    if (selected)
    {
        g.setColour (Palette::accent);
        g.drawRect (r.reduced (2), 2);
    }

    r = r.reduced (9, 7);
    const int n = pad.getNumSlots();
    auto top = r.removeFromTop (18);
    g.setFont (uiFont (17.0f));
    g.setColour (selected ? Palette::accent : Palette::panelTextHi);
    g.drawText (juce::String (index + 1), top, juce::Justification::centredLeft);

    if (n > 1)
    {
        g.setFont (uiFont (12.0f));
        g.setColour (Palette::fxValue);
        g.drawText ((pad.layers.size() > 1 ? "LAYERS x" : "RR x") + juce::String (n), top, juce::Justification::centredRight);
    }

    const auto bottom = r.removeFromBottom (14);
    g.setFont (uiFont (12.0f, false));

    if (n == 0)
    {
        g.setColour (Palette::dimText);
        g.drawText ("EMPTY", r, juce::Justification::centredLeft);
        return;
    }

    const auto& file = pad.getSlot (0)->file;
    g.setColour (file.existsAsFile() ? Palette::valueText : Palette::error);
    g.drawFittedText (file.getFileNameWithoutExtension(), r, juce::Justification::centredLeft, 2, 1.0f);
    g.setColour (Palette::folderText);
    g.drawText (pad.settings.getSuffix().trim(), bottom, juce::Justification::centredLeft);
}

bool PadButton::isInterestedInDragSource (const SourceDetails& d)   { return ! getDraggedFiles (d.description).isEmpty(); }

void PadButton::itemDropped (const SourceDetails& d)
{
    setHot (false);
    onFiles (getDraggedFiles (d.description));
}

bool PadButton::isInterestedInFileDrag (const juce::StringArray& paths)
{
    return std::all_of (paths.begin(), paths.end(), [this] (const juce::String& p) { return session.cache.canRead (juce::File (p)); });
}

void PadButton::filesDropped (const juce::StringArray& paths, int, int)
{
    setHot (false);
    juce::Array<juce::File> files;

    for (const auto& p : paths)
        files.add (juce::File (p));

    onFiles (files);
}

//==============================================================================
InstrumentView::InstrumentView (Session& s) : session (s)
{
    addAndMakeVisible (info);
    addAndMakeVisible (list);
    info.setHint ("CLICK = HEAR");
    list.setRowHeight (18);
    list.setOutlineThickness (0);
}

void InstrumentView::setSamples (const std::vector<juce::File>& files)
{
    samples = files;
    const int n = getNumRows();
    info.setText (n == 0 ? juce::String()
                         : samples.front().getParentDirectory().getFileName() + "   " + juce::String (n) + (n == 1 ? " SAMPLE   " : " SAMPLES   ")
                               + getNoteName (firstSliceNote) + " .. " + getNoteName (firstSliceNote + n - 1));
    list.deselectAllRows();
    list.updateContent();
    list.scrollToEnsureRowIsOnscreen (0);
    repaint();
}

void InstrumentView::hear (int row)
{
    if (! juce::isPositiveAndBelow (row, getNumRows()))
        return;

    juce::String error;

    if (auto s = session.cache.get (samples[static_cast<size_t> (row)], error))
        session.player.play (Player::previewVoice, std::move (s));
    else
        session.say (error, true);
}

void InstrumentView::selectedRowsChanged (int row)
{
    // Up / down keys; clicks are handled by listBoxItemClicked
    if (! juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
        hear (row);
}

void InstrumentView::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    if (! juce::isPositiveAndBelow (row, getNumRows()))
        return;

    const auto& f = samples[static_cast<size_t> (row)];
    const int note = firstSliceNote + row;
    const bool there = f.existsAsFile();
    drawRow (g, width, height, selected);
    g.setColour (Palette::accent);
    g.drawText (getNoteName (note), 6, 0, 40, height, juce::Justification::centredLeft, false);
    g.setColour (Palette::folderText);
    g.drawText (juce::String (note), 46, 0, 40, height, juce::Justification::centredLeft, false);
    g.setColour (there ? Palette::valueText : Palette::error);
    g.drawText (f.getFileName() + (there ? "" : "   NOT FOUND"), 86, 0, width - 88, height, juce::Justification::centredLeft, true);
}

void InstrumentView::paint (juce::Graphics& g)
{
    drawAmigaBevel (g, list.getBounds().expanded (2), true);
}

void InstrumentView::paintOverChildren (juce::Graphics& g)
{
    if (! samples.empty())
        return;

    g.setColour (Palette::dimText);
    g.setFont (uiFont (14.0f));
    g.drawText ("CUT MORE THAN " + juce::String (Kit::numPads) + " SLICES, THEN DIVIDE > MULTI", list.getBounds(), juce::Justification::centred);
}

void InstrumentView::resized()
{
    auto r = getLocalBounds();
    info.setBounds (r.removeFromTop (26));
    list.setBounds (r.reduced (2));
}

//==============================================================================
MainComponent::MainComponent (juce::PropertiesFile* s) : settings (s)
{
    juce::LookAndFeel::setDefaultLookAndFeel (&look);
    session.say = [this] (const juce::String& text, bool isError) { say (text, isError); };

    setUp (*this, { &newButton, &saveButton, &undoButton, &redoButton, &cardButton, &removeButton, &clearButton, &sliceButton, &reverseButton,
                     &padsTab, &multiTab });
    addChildComponent (instrument);

    for (auto* c : std::initializer_list<juce::Component*> { &nameLabel, &nameEditor, &browser, &padInfo, &slotList, &volumeBox,
                                                             &panBox, &tuneBox, &roundRobinBox, &slicer, &status })
        addAndMakeVisible (c);

    for (int i = 0; i < Kit::numPads; ++i)
    {
        auto& b = *padButtons.emplace_back (std::make_unique<PadButton> (session, i));
        b.onPress = [this, i] { selectPad (i); playPad (i); };
        b.onFiles = [this, i] (const juce::Array<juce::File>& files) { addToPad (i, files); };
        addAndMakeVisible (b);
    }

    padsTab.onClick  = [this] { showMulti (false); };
    multiTab.onClick = [this] { showMulti (true); };

    nameEditor.setFont (uiFont (15.0f));
    nameEditor.setInputRestrictions (24);       // what the Tonverk's display has room for
    nameEditor.onTextChange = [this] { session.kit.name = nameEditor.getText().trim(); kitEdited ("KIT NAME", -1, "NAME"); };
    nameEditor.onReturnKey = nameEditor.onEscapeKey = [this] { grabKeyboardFocus(); };

    newButton.onClick  = [this] { ifDiscardable ([this] { session.kit = {}; session.kit.name = "KIT"; kitReplaced ("NEW KIT"); }); };
    saveButton.onClick = [this] { save(); };
    undoButton.onClick = [this] { undo(); };
    redoButton.onClick = [this] { redo(); };
    cardButton.onClick = [this] { chooseCard(); };

    browser.onOpenSample = [this] (const juce::File& f) { addToPad (selectedPad, { f }); };
    browser.onOpenKit    = [this] (const juce::File& f) { ifDiscardable ([this, f] { openKit (f); }); };
    browser.onSlice      = [this] (const juce::File& f) { slicer.open (f); };

    padInfo.setHint ("KEYS 1-8 = PLAY PADS");
    slotList.setRowHeight (18);
    slotList.setOutlineThickness (0);

    removeButton.onClick = [this] { deleteKeyPressed (slotList.getSelectedRow()); };
    clearButton.onClick  = [this] { getPad() = {}; padEdited ("CLEAR PAD"); };
    sliceButton.onClick  = [this]
    {
        if (const auto* slot = getPad().getSlot (juce::jmax (0, slotList.getSelectedRow())))
            slicer.open (slot->file);
    };

    for (auto* b : { &volumeBox, &panBox, &tuneBox })
        b->setLabelWidth (50);

    volumeBox.formatter = [] (int v) { return (v > 0 ? "+" : "") + juce::String (v) + " dB"; };
    panBox.formatter    = [] (int v) { return PadSettings { 0, v, 0, false }.getPanText(); };
    panBox.parser       = [] (const juce::String& t)
    {
        const auto text = t.trim().toUpperCase();
        const int v = text.retainCharacters ("-0123456789").getIntValue();
        return text.startsWithChar ('L') ? -v : v;
    };
    tuneBox.formatter   = [] (int v) { return (v > 0 ? "+" : "") + juce::String (v) + " st"; };

    volumeBox.onValueChange = [this] (int v) { getPad().settings.volume = v; padEdited ("VOL", true); };
    panBox.onValueChange    = [this] (int v) { getPad().settings.pan = v; padEdited ("PAN", true); };
    tuneBox.onValueChange   = [this] (int v) { getPad().settings.tune = v; padEdited ("TUNE", true); };
    reverseButton.onClick   = [this] { getPad().settings.reverse = ! getPad().settings.reverse; padEdited ("REVERSE"); };

    for (const auto& t : roundRobinTypes)
        roundRobinBox.addItem (t.label, static_cast<int> (t.mode) + 1);

    roundRobinBox.setTooltip ("The order in which the samples of this pad play");
    roundRobinBox.setWantsKeyboardFocus (false);
    roundRobinBox.setMouseClickGrabsKeyboardFocus (false);
    roundRobinBox.onChange = [this]
    {
        const int i = roundRobinBox.getSelectedItemIndex();

        if (i < 0)
            return;

        getPad().setStrategy (roundRobinTypes[static_cast<size_t> (i)].strategy);
        rounds[static_cast<size_t> (selectedPad)] = {};
        padEdited ("ROUND ROBIN");
    };

    slicer.onEdit    = [this] (const juce::String& what) { slicerEdited (what); };
    slicer.needCard  = [this] { return needCard(); };
    slicer.onDivided = [this] (const std::vector<juce::File>& files, bool toPads) { slicesDivided (files, toPads); };
    slicer.onInstrument = [this] (const std::vector<juce::File>& samples) { instrumentMade (samples); };

    session.kit.name = "KIT";
    addStep ({}, -1, {});
    setCard (settings != nullptr ? juce::File (settings->getValue ("card")) : juce::File());

    const juce::File last (settings != nullptr ? settings->getValue ("folder") : juce::String());
    browser.setFolder (last.isDirectory() ? last : session.card.isValid() ? session.card.root
                                                 : juce::File::getSpecialLocation (juce::File::userHomeDirectory));
    setWantsKeyboardFocus (true);
    refreshAll();
    showMulti (false);
    setSize (1100, 720);
    startTimerHz (20);
}

MainComponent::~MainComponent()
{
    if (settings != nullptr)
        settings->setValue ("folder", browser.getFolder().getFullPathName());

    juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
}

//==============================================================================
void MainComponent::say (const juce::String& text, bool isError)
{
    status.setTextColour (isError ? Palette::error : Palette::fxValue);
    status.setText (text);
}

//==============================================================================
bool MainComponent::isDirty() const
{
    const auto it = savedVersions.find (session.kit.file.getFullPathName());
    return it == savedVersions.end() || it->second != kitVersion;
}

void MainComponent::updateButtons()
{
    saveButton.setButtonText (isDirty() ? "SAVE *" : "SAVE");
    undoButton.setEnabled (currentStep > 0);
    redoButton.setEnabled (currentStep + 1 < steps.size());
}

void MainComponent::addStep (const juce::String& what, int pad, const juce::String& mergeKey)
{
    if (! steps.empty())
        steps.resize (currentStep + 1);     // nothing left to redo

    // Turning a value or typing a name is one step
    static constexpr juce::uint32 mergeMs = 1000;
    const auto now = juce::Time::getMillisecondCounter();

    if (mergeKey.isNotEmpty() && steps.back().mergeKey == mergeKey && now - lastEditTime < mergeMs)
        steps.pop_back();

    lastEditTime = now;
    steps.push_back ({ session.kit, slicer.getState(), kitVersion, kitNumber, pad, what, mergeKey });

    // Forget the oldest ones; long samples count once however many steps they're in
    const auto isTooBig = [this]
    {
        std::set<const Sample*> samples;
        size_t bytes = 0;

        for (const auto& s : steps)
            if (const auto* sample = s.slicer.sample.get(); sample != nullptr && samples.insert (sample).second)
                bytes += static_cast<size_t> (sample->buffer.getNumChannels()) * static_cast<size_t> (sample->buffer.getNumSamples()) * sizeof (float);

        return steps.size() > maxSteps || bytes > maxStepBytes;
    };

    while (steps.size() > 2 && isTooBig())
        steps.erase (steps.begin());

    currentStep = steps.size() - 1;
    updateButtons();
}

void MainComponent::kitEdited (const juce::String& what, int pad, const juce::String& mergeKey)
{
    kitVersion = ++lastKitVersion;
    addStep (what, pad, mergeKey);
}

void MainComponent::kitReplaced (const juce::String& what)
{
    kitVersion = ++lastKitVersion;
    kitNumber = kitVersion;
    savedVersions[session.kit.file.getFullPathName()] = kitVersion;
    addStep (what, -1, {});
    refreshAll();
    showMulti (false);
}

void MainComponent::slicerEdited (const juce::String& what)
{
    const auto now = slicer.getState();

    if (now == steps[currentStep].slicer)
        return;

    addStep (what, -1, {});
}

void MainComponent::padEdited (const juce::String& what, bool merge)
{
    const auto text = "PAD " + juce::String (selectedPad + 1) + " " + what;
    kitEdited (text, selectedPad, merge ? text : juce::String());
    refreshPad();
}

void MainComponent::showStep (size_t index, int pad)
{
    currentStep = index;
    const auto& s = steps[index];
    session.kit = s.kit;

    if (kitVersion != s.kitVersion)     // else only the slicer changes
        showMulti (false);

    kitVersion = s.kitVersion;
    kitNumber = s.kitNumber;
    lastEditTime = juce::Time::getMillisecondCounter() - 60000;     // the next edit is a step of its own
    slicer.setState (s.slicer);

    if (pad >= 0)
        selectedPad = pad;

    refreshAll();
    updateButtons();
}

void MainComponent::undo()
{
    if (currentStep == 0)
    {
        say ("NOTHING TO UNDO", false);
        return;
    }

    const auto what = steps[currentStep].what;
    showStep (currentStep - 1, steps[currentStep].pad);
    say ("UNDO: " + what, false);
}

void MainComponent::redo()
{
    if (currentStep + 1 >= steps.size())
    {
        say ("NOTHING TO REDO", false);
        return;
    }

    showStep (currentStep + 1, steps[currentStep + 1].pad);
    say ("REDO: " + steps[currentStep].what, false);
}

//==============================================================================
void MainComponent::showMulti (bool multi)
{
    padsTab.setToggleState (! multi, juce::dontSendNotification);
    multiTab.setToggleState (multi, juce::dontSendNotification);
    instrument.setVisible (multi);

    for (auto& b : padButtons)
        b->setVisible (! multi);

    for (auto* c : std::initializer_list<juce::Component*> { &padInfo, &slotList, &volumeBox, &panBox, &tuneBox, &roundRobinBox,
                                                             &removeButton, &clearButton, &sliceButton, &reverseButton })
        c->setVisible (! multi);

    repaint();
}

void MainComponent::refreshPad()
{
    const auto& pad = getPad();
    const auto n = pad.getNumSlots();
    padInfo.setText (juce::String (selectedPad + 1) + "   " + juce::String (n) + (n == 1 ? " SAMPLE" : " SAMPLES")
                     + (pad.hasRoundRobin() ? "   ROUND ROBIN" : ""));
    volumeBox.setValue (pad.settings.volume, juce::dontSendNotification);
    panBox.setValue (pad.settings.pan, juce::dontSendNotification);
    tuneBox.setValue (pad.settings.tune, juce::dontSendNotification);
    reverseButton.setToggleState (pad.settings.reverse, juce::dontSendNotification);

    if (const auto* type = findRoundRobin (pad.getStrategy()))
        roundRobinBox.setSelectedId (static_cast<int> (type->mode) + 1, juce::dontSendNotification);
    else
        roundRobinBox.setText (pad.getStrategy(), juce::dontSendNotification);      // one we don't know, kept as it is

    roundRobinBox.setEnabled (pad.hasRoundRobin());
    slotList.updateContent();
    slotList.repaint();
    padButtons[static_cast<size_t> (selectedPad)]->repaint();
}

void MainComponent::refreshAll()
{
    nameEditor.setText (session.kit.name, false);
    rounds = {};

    for (auto& b : padButtons)
        b->repaint();

    selectPad (selectedPad);
}

void MainComponent::selectPad (int pad)
{
    selectedPad = pad;

    for (size_t i = 0; i < padButtons.size(); ++i)
        padButtons[i]->setSelected (static_cast<int> (i) == pad);

    slotList.deselectAllRows();
    refreshPad();
}

void MainComponent::playPad (int index)
{
    const auto i = static_cast<size_t> (index);
    auto& pad = session.kit.pads[i];

    if (pad.layers.empty())
        return;

    // Like the Tonverk, in the pad's round robin order. With velocity layers, the loudest one is heard.
    const auto velocity = [] (const Layer& l) { return l.velocity.getDoubleValue(); };
    const auto& layer = *std::max_element (pad.layers.begin(), pad.layers.end(),
                                           [&] (const Layer& a, const Layer& b) { return velocity (a) < velocity (b); });
    if (layer.slots.empty())
        return;

    const auto* type = findRoundRobin (layer.strategy);
    auto& round = rounds[i];
    round.last = getRoundRobinSlot (type != nullptr ? type->mode : RoundRobin::forward, static_cast<int> (layer.slots.size()),
                                    round.count++, round.last, random);
    juce::String error;

    if (auto s = session.cache.get (layer.slots[static_cast<size_t> (round.last)].file, error))
        session.player.play (index, std::move (s), pad.settings);
    else
        say (error, true);
}

void MainComponent::addToPad (int index, const juce::Array<juce::File>& files)
{
    auto& pad = session.kit.pads[static_cast<size_t> (index)];
    juce::String error;
    int added = 0;

    for (const auto& f : files)
    {
        if (session.cache.get (f, error) == nullptr)
            continue;

        pad.addFile (f);
        ++added;
    }

    showMulti (false);
    selectPad (index);

    if (added > 0)
    {
        kitEdited ("PAD " + juce::String (index + 1) + " ADD " + (added == 1 ? "SAMPLE" : juce::String (added) + " SAMPLES"), index);
        playPad (index);
    }

    if (error.isNotEmpty())
        say (error, true);
    else
        say ("PAD " + juce::String (index + 1) + ": " + files.getLast().getFileName(), false);
}

void MainComponent::slicesDivided (const std::vector<juce::File>& files, bool toPads)
{
    auto text = juce::String (static_cast<int> (files.size())) + " FILES IN " + session.card.getSampleFolder().getFileName() + "/: "
                + files.front().getFileName() + " .. " + files.back().getFileName();

    if (toPads)
    {
        // Only empty pads: nothing already in the kit is lost
        size_t next = 0;

        for (auto& pad : session.kit.pads)
            if (pad.getNumSlots() == 0 && next < files.size())
                pad.addFile (files[next++]);

        if (next > 0)
            kitEdited ("SLICES ON PADS");

        text << "   " << static_cast<int> (next) << " ON EMPTY PADS";
        refreshAll();
        showMulti (false);
    }

    browser.setFolder (session.card.getSampleFolder());
    browser.select (files);
    say (text, false);
}

void MainComponent::instrumentMade (const std::vector<juce::File>& samples)
{
    const auto folder = samples.front().getParentDirectory();
    browser.setFolder (folder);
    browser.select (samples);
    instrument.setSamples (samples);
    showMulti (true);
    say ("INSTRUMENT " + folder.getRelativePathFrom (session.card.root) + "   " + juce::String (static_cast<int> (samples.size()))
         + " SLICES FROM " + getNoteName (firstSliceNote) + " UP", false);
}

//==============================================================================
void MainComponent::setCard (const juce::File& root)
{
    session.card = { root };

    if (! session.card.isValid())
        session.card = settings != nullptr ? Card::findMounted() : Card();

    const bool valid = cardShown = session.card.isValid();
    cardButton.setButtonText (valid ? "CARD: " + session.card.root.getFileName() : "NO CARD");
    cardButton.setTooltip (session.card.root.getFullPathName());
    cardButton.setColour (juce::TextButton::textColourOffId, valid ? Palette::fxValue : Palette::error);
}

void MainComponent::chooseCard()
{
    chooser = std::make_shared<juce::FileChooser> ("Choose the Tonverk's SD card (or a local folder to use like one)", session.card.root);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                          [this] (const juce::FileChooser& fc)
    {
        if (const auto f = fc.getResult(); f.isDirectory())
        {
            // Picked one of the folders inside: the card is above it
            auto root = f;

            for (auto parent = f; ! parent.isRoot(); parent = parent.getParentDirectory())
                if (parent.getFileName() == "User" && parent.getChildFile ("Drum Sets").isDirectory())
                    root = parent.getParentDirectory();

            setCard (root);

            if (settings != nullptr)
                settings->setValue ("card", root.getFullPathName());

            say ("CARD: " + root.getFullPathName(), false);
        }
    });
}

bool MainComponent::needCard()
{
    if (session.card.isValid())
        return true;

    say ("CHOOSE THE TONVERK CARD FIRST", true);
    chooseCard();
    return false;
}

void MainComponent::ifDiscardable (std::function<void()> next)
{
    if (! isDirty())
    {
        next();
        return;
    }

    juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle ("KIT NOT SAVED")
                                      .withMessage ("Lose the changes to " + session.kit.name + "?")
                                      .withButton ("LOSE THEM", 1).withButton ("CANCEL", 0).withAssociatedComponent (this),
                                  [next = std::move (next)] (int button) { if (button == 1) next(); });
}

void MainComponent::openKit (const juce::File& f)
{
    if (const auto error = Kit::load (session.kit, f, session.card); error.isNotEmpty())
    {
        say (error, true);
        return;
    }

    kitReplaced ("OPEN " + f.getFileName());
    int missing = 0;

    for (auto& pad : session.kit.pads)
        for (const auto& layer : pad.layers)
            for (const auto& slot : layer.slots)
                missing += slot.file.existsAsFile() ? 0 : 1;

    if (missing > 0)
        say ("OPENED " + f.getFileName() + "   " + juce::String (missing) + " SAMPLES NOT FOUND" + (session.card.isValid() ? "" : " (NO CARD)"), true);
    else
        say ("OPENED " + f.getFileName(), false);
}

void MainComponent::save()
{
    if (! needCard())
        return;

    const auto target = session.kit.getTarget (session.card);

    if (! target.existsAsFile() || target == session.kit.file)
    {
        saveNow();
        return;
    }

    juce::AlertWindow::showAsync (juce::MessageBoxOptions().withTitle ("KIT EXISTS")
                                      .withMessage ("Replace " + target.getFileName() + " on the card?")
                                      .withButton ("REPLACE", 1).withButton ("CANCEL", 0).withAssociatedComponent (this),
                                  [this] (int button) { if (button == 1) saveNow(); });
}

void MainComponent::saveNow()
{
    const auto result = session.kit.save (session.card, session.cache);

    if (result.error.isNotEmpty())
    {
        say (result.error, true);
        return;
    }

    savedVersions[session.kit.file.getFullPathName()] = kitVersion;

    // The other steps of this kit go to the same file from now on, without asking
    for (auto& s : steps)
        if (s.kitNumber == kitNumber && s.kit.getTarget (session.card) == session.kit.file)
        {
            s.kit.file = session.kit.file;
            s.kit.fileKitName = session.kit.fileKitName;
        }

    updateButtons();
    browser.refresh();
    auto text = "SAVED " + session.kit.file.getRelativePathFrom (session.card.root);

    if (result.stored > 0)      text << "   " << result.stored << " COPIED";
    if (result.rendered > 0)    text << "   " << result.rendered << " RENDERED";

    if (! result.messages.isEmpty())
        text << "   " << result.messages.joinIntoString (", ");

    say (text, false);
}

void MainComponent::timerCallback()
{
    for (int i = 0; i < Kit::numPads; ++i)
        padButtons[static_cast<size_t> (i)]->setLit (session.player.getPosition (i) >= 0);

    // The card was plugged in or taken out
    static constexpr int ticksBetweenChecks = 40;

    if (settings != nullptr && ++cardCheckTicks % ticksBetweenChecks == 0 && ! (cardShown && session.card.isValid()))
        setCard (juce::File (settings->getValue ("card")));
}

//==============================================================================
bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress ('s', juce::ModifierKeys::commandModifier, 0))
    {
        save();
        return true;
    }

    if (NameEditor::isUndoKey (key) || NameEditor::isRedoKey (key))
    {
        if (! juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())      // not in the middle of a drag
            NameEditor::isUndoKey (key) ? undo() : redo();

        return true;
    }

    if (key == juce::KeyPress (juce::KeyPress::spaceKey))
    {
        if (! std::exchange (spaceIsDown, true))        // holding it repeats the key
            slicer.playOrStop();

        return true;
    }

    if (const int pad = static_cast<int> (key.getTextCharacter()) - '1'; juce::isPositiveAndBelow (pad, Kit::numPads))
    {
        showMulti (false);
        selectPad (pad);
        playPad (pad);
        return true;
    }

    return false;
}

bool MainComponent::keyStateChanged (bool)
{
    if (! juce::KeyPress::isKeyCurrentlyDown (juce::KeyPress::spaceKey))
        spaceIsDown = false;

    return false;
}

int MainComponent::getNumRows()         { return getPad().getNumSlots(); }

void MainComponent::paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool selected)
{
    auto& pad = getPad();
    const auto* slot = pad.getSlot (row);

    if (slot == nullptr)
        return;

    drawRow (g, width, height, selected);
    juce::String text (juce::String (row + 1) + "  " + slot->file.getFileName());

    if (pad.layers.size() > 1)      // which velocity layer it's in
        for (int first = 0; const auto& l : pad.layers)
        {
            const int n = static_cast<int> (l.slots.size());

            if (row >= first && row < first + n)
                text << "   VEL " << juce::roundToInt (l.velocity.getDoubleValue() * 127.0);

            first += n;
        }

    const bool there = slot->file.existsAsFile();
    g.setColour (there ? Palette::valueText : Palette::error);
    g.drawText (text + (there ? "" : "   NOT FOUND"), 6, 0, width - 8, height, juce::Justification::centredLeft, true);
}

void MainComponent::listBoxItemClicked (int row, const juce::MouseEvent&)
{
    if (const auto* slot = getPad().getSlot (row))
    {
        juce::String error;

        if (auto s = session.cache.get (slot->file, error))
            session.player.play (selectedPad, std::move (s), getPad().settings);
        else
            say (error, true);
    }
}

void MainComponent::deleteKeyPressed (int row)
{
    if (getPad().getSlot (row) == nullptr)
    {
        say ("SELECT A SAMPLE IN THE LIST FIRST", true);
        return;
    }

    getPad().removeSlot (row);
    slotList.deselectAllRows();
    padEdited ("REMOVE SAMPLE");
}

//==============================================================================
void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (Palette::panel);
    g.setColour (Palette::accent);
    g.setFont (uiFont (20.0f));
    g.drawText ("KITWERK", 12, 4, 120, 30, juce::Justification::centredLeft);

    if (slotList.isVisible())
        drawAmigaBevel (g, slotList.getBounds().expanded (2), true);
}

void MainComponent::resized()
{
    auto r = getLocalBounds().reduced (4);
    auto top = r.removeFromTop (32).withTrimmedBottom (4);
    top.removeFromLeft (120);
    nameLabel.setBounds (top.removeFromLeft (44));
    nameEditor.setBounds (top.removeFromLeft (240));
    top.removeFromLeft (8);
    newButton.setBounds (top.removeFromLeft (70));
    saveButton.setBounds (top.removeFromLeft (90));
    undoButton.setBounds (top.removeFromLeft (60));
    redoButton.setBounds (top.removeFromLeft (60));
    cardButton.setBounds (top.removeFromRight (juce::jmin (240, top.getWidth())));

    status.setBounds (r.removeFromBottom (28).withTrimmedTop (2));
    browser.setBounds (r.removeFromLeft (juce::jlimit (240, 420, r.getWidth() * 3 / 10)));
    r.removeFromLeft (4);

    auto tabs = r.removeFromTop (26).withTrimmedBottom (2);
    padsTab.setBounds (tabs.removeFromLeft (90));
    multiTab.setBounds (tabs.removeFromLeft (90));

    const int padsHeight = juce::jlimit (160, 220, r.getHeight() * 3 / 10), panelHeight = 138;
    instrument.setBounds (r.withHeight (padsHeight + 4 + panelHeight));
    auto pads = r.removeFromTop (padsHeight);

    for (int row = 0; row < 2; ++row)
        for (int column = 0; column < 4; ++column)
            padButtons[static_cast<size_t> (row * 4 + column)]->setBounds (
                juce::Rectangle<int>::leftTopRightBottom (pads.getX() + column * pads.getWidth() / 4, pads.getY() + row * pads.getHeight() / 2,
                                                          pads.getX() + (column + 1) * pads.getWidth() / 4,
                                                          pads.getY() + (row + 1) * pads.getHeight() / 2));
    r.removeFromTop (4);
    auto panel = r.removeFromTop (panelHeight);
    padInfo.setBounds (panel.removeFromTop (26));
    auto controls = panel.removeFromRight (190).withTrimmedLeft (4);
    volumeBox.setBounds (controls.removeFromTop (28));
    panBox.setBounds (controls.removeFromTop (28));
    tuneBox.setBounds (controls.removeFromTop (28));
    reverseButton.setBounds (controls.removeFromTop (28));
    auto buttons = panel.removeFromBottom (28);
    removeButton.setBounds (buttons.removeFromLeft (80));
    clearButton.setBounds (buttons.removeFromLeft (100));
    sliceButton.setBounds (buttons.removeFromLeft (64));
    roundRobinBox.setBounds (buttons.removeFromRight (juce::jmin (190, buttons.getWidth())));
    slotList.setBounds (panel.reduced (2));

    r.removeFromTop (4);
    slicer.setBounds (r);
}

} // namespace kw
