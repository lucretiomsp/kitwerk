#pragma once

#include "MainComponent.h"
#include <iostream>

namespace kw
{

/** Everything that ends up on the card, checked by reading it back. Returns the number of failures.
    realKit (optional): a kit from a Tonverk, which must survive opening and saving. */
inline int runSelfTest (const juce::File& folder, const juce::File& realKit)
{
    int failures = 0;

    const auto check = [&failures] (bool ok, const juce::String& what)
    {
        std::cout << (ok ? "ok    " : "FAIL  ") << what << std::endl;
        failures += ok ? 0 : 1;
    };

    if (! folder.createDirectory().wasOk() || folder.getNumberOfChildFiles (juce::File::findFilesAndDirectories) > 0)
    {
        std::cout << "needs an empty folder: " << folder.getFullPathName() << std::endl;
        return 1;
    }

    const auto root = folder.getChildFile ("CARD"), computer = folder.getChildFile ("computer");
    computer.createDirectory();
    root.getChildFile ("User/Single Samples/Drums").createDirectory();
    root.getChildFile ("User/Drum Sets").createDirectory();

    // Four decaying hits, 0.25 s apart
    const auto writeHits = [] (const juce::File& f, double rate, float level, double pitch)
    {
        juce::AudioBuffer<float> b (1, static_cast<int> (rate));

        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const double t = i / rate, sinceHit = std::fmod (t, 0.25);
            b.setSample (0, i, level * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * pitch * sinceHit) * std::exp (-sinceHit * 25.0)));
        }

        std::unique_ptr<juce::OutputStream> out (f.createOutputStream());
        auto writer = juce::WavAudioFormat().createWriterFor (out, juce::AudioFormatWriterOptions{}.withSampleRate (rate).withNumChannels (1).withBitsPerSample (24));
        writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    };

    const auto onCard = root.getChildFile ("User/Single Samples/Drums/Bob's Kick.wav");
    const auto hits = computer.getChildFile ("hits.wav"), cd = computer.getChildFile ("cd.wav");
    writeHits (onCard, 48000.0, 0.5f, 100.0);
    writeHits (hits, 48000.0, 0.9f, 1000.0);
    writeHits (cd, 44100.0, 0.5f, 1000.0);

    MainComponent main (nullptr);
    auto& session = main.getSession();
    auto& kit = session.kit;
    main.setCard (root);
    const auto kitwerk = session.card.getSampleFolder();
    juce::String error;

    // Slicing
    main.getSlicer().open (hits);
    main.getSlicer().autoSlice();
    const auto cuts = main.getSlicer().getView().getCuts();
    check (cuts.size() == 3, "auto slice finds the 3 later hits (" + juce::String (static_cast<int> (cuts.size())) + ")");
    check (cuts.size() == 3 && std::abs (cuts[0] - 12000) < 150 && std::abs (cuts[2] - 36000) < 150, "cuts are on the hits");
    main.getSlicer().divide (true);
    const auto slice1 = kitwerk.getChildFile ("hits-1.wav"), slice4 = kitwerk.getChildFile ("hits-4.wav");
    check (slice1.existsAsFile() && slice4.existsAsFile() && ! kitwerk.getChildFile ("hits-5.wav").exists(), "divide writes hits-1..4.wav");

    const auto original = session.cache.get (hits, error);
    int total = 0, wrong = 0;

    for (int i = 1; i <= 4; ++i)
        if (const auto s = session.cache.get (kitwerk.getChildFile ("hits-" + juce::String (i) + ".wav"), error))
            for (int n = 0; n < s->buffer.getNumSamples(); ++n, ++total)
                wrong += std::abs (s->buffer.getSample (0, n) - original->buffer.getSample (0, juce::jmin (total, 47999))) > 1.0e-5f ? 1 : 0;

    check (total == 48000 && wrong == 0, "the slices joined are the original");
    check (kit.pads[3].getNumSlots() == 1 && kit.pads[4].getNumSlots() == 0, "slices are on pads 1-4");
    main.getSlicer().divide (false);
    check (kitwerk.getNumberOfChildFiles (juce::File::findFiles) == 4, "dividing again adds nothing");
    main.getSlicer().getView().setCuts ({ 24000 });
    main.getSlicer().divide (false);
    check (kitwerk.getChildFile ("hits_2-2.wav").existsAsFile() && slice1.getSize() < kitwerk.getChildFile ("hits_2-1.wav").getSize(),
           "other cuts get another name, old slices stay");

    // More slices than pads: a Multi Player instrument
    const auto instruments = root.getChildFile ("User/Multi-sampled Instruments");
    const auto cutInto = [&main] (int slices)
    {
        std::vector<int> wanted;

        for (int i = 1; i < slices; ++i)
            wanted.push_back (i * 48000 / slices);

        main.getSlicer().getView().setCuts (wanted);
        main.getSlicer().divide (true);
    };
    const int filesBefore = kitwerk.getNumberOfChildFiles (juce::File::findFiles);
    cutInto (8);
    check (! instruments.exists(), "8 slices still go to the pads");
    const int filesAfter = kitwerk.getNumberOfChildFiles (juce::File::findFiles);
    const int slotsBefore = kit.pads[7].getNumSlots();
    cutInto (12);
    const auto multi = instruments.getChildFile ("hits/hits.elmulti");
    const auto multiText = multi.loadFileAsString();
    check (filesAfter == filesBefore + 8 && kitwerk.getNumberOfChildFiles (juce::File::findFiles) == filesAfter
           && kit.pads[7].getNumSlots() == slotsBefore, "12 slices leave the pads and Single Samples alone");
    check (multiText.startsWith ("# ELEKTRON MULTI-SAMPLE MAPPING FORMAT\nversion = 0\nname = 'hits'\n\n[[key-zones]]\npitch = 60\nkey-center = 60.0\n\n"
                                 "[[key-zones.velocity-layers]]\nvelocity = 0.49411765\nstrategy = 'Forward'\n\n"
                                 "[[key-zones.velocity-layers.sample-slots]]\nsample = 'hits-000-060-c3.wav'\n\n[[key-zones]]\npitch = 61\n"),
           "12 slices make hits/hits.elmulti from c3 up");
    check (multiText.trim().endsWith ("sample = 'hits-000-071-h3.wav'") && multi.getParentDirectory().getNumberOfChildFiles (juce::File::findFiles) == 13,
           "to h3, 12 samples and the mapping");

    juce::StringArray multiLines;
    multiLines.addLines (multiText);
    int multiTotal = 0, multiWrong = 0;

    for (const auto& line : multiLines)
        if (line.startsWith ("sample = "))
            if (const auto s = session.cache.get (multi.getSiblingFile (line.fromFirstOccurrenceOf ("'", false, false).upToLastOccurrenceOf ("'", false, false)), error))
                for (int n = 0; n < s->buffer.getNumSamples(); ++n, ++multiTotal)
                    multiWrong += std::abs (s->buffer.getSample (0, n) - original->buffer.getSample (0, juce::jmin (multiTotal, 47999))) > 1.0e-5f ? 1 : 0;

    check (multiTotal == 48000 && multiWrong == 0, "its samples in key order are the original");

    // The MULTI tab
    InstrumentView* tab = nullptr;
    PadButton* padButton = nullptr;

    for (auto* c : main.getChildren())
    {
        if (auto* t = dynamic_cast<InstrumentView*> (c))    tab = t;
        if (auto* b = dynamic_cast<PadButton*> (c))         padButton = b;
    }

    check (tab->isVisible() && ! padButton->isVisible() && tab->getSamples().size() == 12
           && tab->getSamples().back() == multi.getSiblingFile ("hits-000-071-h3.wav"), "the MULTI tab shows it instead of the pads");
    check (getNoteName (60) == "C3" && getNoteName (71) == "B3" && getNoteName (123) == "D#8", "notes are named as in the files");

    for (auto* c : tab->getChildren())
        if (auto* list = dynamic_cast<juce::ListBox*> (c))
        {
            const int plays = session.player.getPlayCount (Player::previewVoice);
            list->selectRow (3);
            check (session.player.getPlayCount (Player::previewVoice) == plays + 1, "choosing a note plays its sample");
        }

    main.keyPressed (juce::KeyPress ('1', 0, '1'));
    check (! tab->isVisible() && padButton->isVisible(), "a pad key goes back to the pads");
    cutInto (12);
    check (instruments.getNumberOfChildFiles (juce::File::findDirectories) == 1, "the same slices again add nothing");
    cutInto (64);
    check (instruments.getChildFile ("hits_2/hits_2-000-123-d#8.wav").existsAsFile() && multi.loadFileAsString() == multiText,
           "64 slices fit, as hits_2: the first instrument stays");

    // Back to the four hits on the pads
    for (size_t i = 4; i < kit.pads.size(); ++i)
        kit.pads[i] = {};

    // Cutting with the mouse
    auto& view = main.getSlicer().getView();
    const auto mouse = [&view] (int x, int y, int downX, int clicks, bool right, bool dragged)
    {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), juce::Point<int> (x, y).toFloat(),
                                 right ? juce::ModifierKeys::rightButtonModifier : juce::ModifierKeys::leftButtonModifier,
                                 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &view, &view, now, juce::Point<int> (downX, y).toFloat(), now, clicks, dragged);
    };
    const int y = view.getHeight() / 2, x = view.getWidth() / 3;
    const auto click = [&] (int at, int clicks = 1, bool right = false)
    {
        view.mouseDown (mouse (at, y, at, clicks, right, false));
        view.mouseUp (mouse (at, y, at, clicks, right, false));
    };
    const auto doubleClick = [&] (int at)
    {
        click (at);
        click (at, 2);
        view.mouseDoubleClick (mouse (at, y, at, 2, false, false));
    };
    view.setCuts ({});
    click (x);
    check (view.getCuts().empty() && view.getSelectedSlice() == 0, "a click only selects");
    doubleClick (x);
    check (view.getCuts().size() == 1 && std::abs (view.getCuts()[0] - 16000) < 200 && view.getSelectedSlice() == 1, "a double-click cuts there");
    view.mouseDoubleClick (mouse (x, y, x, 3, false, false));
    check (view.getCuts().size() == 1, "a third click leaves the cut");
    view.mouseDown (mouse (x, y, x, 1, false, false));
    view.mouseDrag (mouse (x * 2, y, x, 1, false, true));
    view.mouseUp (mouse (x * 2, y, x, 1, false, true));
    check (view.getCuts().size() == 1 && std::abs (view.getCuts()[0] - 32000) < 200, "dragging a cut moves it");
    doubleClick (x);
    click (x * 2, 1, true);
    check (view.getCuts().size() == 1 && view.getCuts()[0] < 17000, "a right-click deletes it");
    doubleClick (x);
    check (view.getCuts().empty(), "so does a double-click on it");
    doubleClick (4);
    doubleClick (x);
    doubleClick (x + 6);
    const auto close = view.getCuts();
    view.mouseDown (mouse (x * 2, 5, x * 2, 1, false, false));
    view.mouseUp (mouse (x * 2, 5, x * 2, 1, false, false));
    check (close.size() == 3 && view.getCuts() == close && view.getSelectedSlice() == 3 && ! view.isPlaying(), "the number strip plays while held");

    // The end
    {
        const int right = view.getWidth() - 3, bottom = view.getHeight() - 8;
        const auto drag = [&] (int from, int to, int atY)
        {
            view.mouseDown (mouse (from, atY, from, 1, false, false));
            view.mouseDrag (mouse (to, atY, from, 1, false, true));
            view.mouseUp (mouse (to, atY, from, 1, false, true));
        };
        main.getSlicer().open (hits);
        check (view.getEnd() == 48000, "the end is the sample's at first");
        view.setCuts ({ 12000, 24000 });
        drag (right, x * 2, y);
        const int end = view.getEnd();
        check (std::abs (end - 32000) < 300 && view.getCuts().size() == 2, "dragging the end moves it");
        doubleClick (x * 2 + 60);
        check (view.getCuts().size() == 2 && view.getEnd() == end, "no cuts after it");
        main.getSlicer().divide (false);
        bool stops = false;

        for (const auto& f : kitwerk.findChildFiles (juce::File::findFiles, false, "hits_*-3.wav"))
            if (const auto s = session.cache.get (f, error))
                stops = stops || s->buffer.getNumSamples() == end - 24000;

        check (stops, "the last slice stops there");
        main.getSlicer().autoSlice();
        check (view.getCuts().size() == 2 && view.getEnd() == end, "auto slice only looks before it");
        drag (x * 2 - 15, x, bottom);
        check (view.getEnd() > view.getCuts().back() && view.getEnd() < view.getCuts().back() + 200, "its flag drags it too, no further than the last cut");
        click (2 + static_cast<int> (view.getEnd() * (view.getWidth() - 4.0) / 48000) + 1, 1, true);
        check (view.getEnd() == 48000 && view.getCuts().size() == 2, "a right-click puts it back");
        drag (right, x * 2, y);
        drag (x * 2, right + 20, y);
        check (view.getEnd() == 48000, "so does dragging it to the edge");
        drag (right, x * 2, y);
        main.undo();
        check (view.getEnd() == 48000, "undo moving the end");
        main.redo();
        check (view.getEnd() == end, "and redo");
        view.setCuts ({ 12000 }, 24000);
        main.getSlicer().append ({ hits });
        check (view.getLength() == 72000 && view.getEnd() == 72000 && view.getCuts() == std::vector<int> { 12000, 24000 }, "added files start at the end");
        main.getSlicer().open (hits);
        view.setCuts (close);
    }

    // PLAY and SLICE
    int found = 0;

    for (auto* c : main.getSlicer().getChildren())
    {
        if (auto* button = dynamic_cast<juce::TextButton*> (c); button != nullptr && button->getButtonText() == "PLAY")
        {
            ++found;
            button->onClick();
            check (view.isPlaying() && button->getButtonText() == "STOP", "PLAY plays the selected slice");
            button->onClick();
            check (! view.isPlaying() && button->getButtonText() == "PLAY", "STOP stops it");
        }

        if (auto* box = dynamic_cast<ValueBox*> (c); box != nullptr && box->formatter (0) == "ALL")
        {
            ++found;
            view.setCuts (close);
            view.selectSlice (3);
            check (box->getValue() == 4, "SLICE shows the selected one");
            box->setValue (2);
            check (view.getSelectedSlice() == 1 && view.isPlaying(), "choosing a slice plays it");
            box->setValue (99);
            check (box->getValue() == 4, "no further than the last");
            box->setValue (0);
            check (view.getSelectedSlice() == SliceView::wholeSample && view.isPlaying(), "ALL plays the whole sample");
            view.setCuts ({ 24000 });
            check (! view.isPlaying(), "other cuts stop it");
        }
    }

    check (found == 2, "there are PLAY and SLICE");
    const juce::KeyPress space (juce::KeyPress::spaceKey);
    view.selectSlice (1);
    main.keyPressed (space);
    main.keyPressed (space);
    check (view.isPlaying(), "space plays, holding it changes nothing");
    main.keyStateChanged (false);
    main.keyPressed (space);
    main.keyStateChanged (false);
    check (! view.isPlaying() && view.getSelectedSlice() == 1, "space again stops");

    // Dropping files: on the waveform they're added, on the bars they replace it
    auto& slicer = main.getSlicer();
    const int onWave = view.getBounds().getCentreY(), onBar = 5;
    const auto broken = computer.getChildFile ("broken.wav"), tiny = computer.getChildFile ("tiny.wav"), wide = computer.getChildFile ("wide.wav");
    broken.replaceWithText ("not audio");
    juce::AudioBuffer<float> few (1, 10), sides (2, 4800);
    few.clear();
    juce::FloatVectorOperations::fill (sides.getWritePointer (0), 0.5f, 4800);
    juce::FloatVectorOperations::fill (sides.getWritePointer (1), -0.25f, 4800);
    const auto fewWav = makeWav (few), sidesWav = makeWav (sides);
    tiny.replaceWithData (fewWav.getData(), fewWav.getSize());
    wide.replaceWithData (sidesWav.getData(), sidesWav.getSize());

    slicer.open (hits);
    view.setCuts ({ 24000 });
    check (slicer.isInterestedInFileDrag ({ hits.getFullPathName(), cd.getFullPathName() }) && ! slicer.isInterestedInFileDrag ({ "/tmp/a.txt" }),
           "the slicer takes several audio files");
    slicer.filesDropped ({ cd.getFullPathName(), broken.getFullPathName(), wide.getFullPathName() }, 10, onWave);
    check (view.getLength() == 100800 && view.getCuts() == std::vector<int> { 24000, 48000, 96000 },
           "dropped files join the end, a slice each; 44.1 kHz is converted, unreadable is skipped");

    if (view.getLength() == 100800)
    {
        const auto joined = view.getSample(), before = session.cache.get (hits, error);
        const auto& b = joined->buffer;
        bool same = b.getNumChannels() == 2;

        for (int n = 0; same && n < 48000; ++n)
            same = juce::exactlyEqual (b.getSample (0, n), before->buffer.getSample (0, n))
                && juce::exactlyEqual (b.getSample (1, n), before->buffer.getSample (0, n));

        check (same, "what was there is unchanged, mono on both sides");
        check (std::abs (b.getSample (0, 98000) - 0.5f) < 1.0e-4f && std::abs (b.getSample (1, 98000) + 0.25f) < 1.0e-4f, "stereo stays stereo");
    }

    slicer.fileDragMove ({ hits.getFullPathName() }, 10, onWave);
    const auto dropImage = main.createComponentSnapshot (main.getLocalBounds());
    juce::FileOutputStream dropPng (folder.getChildFile ("drop.png"));
    juce::PNGImageFormat().writeImageToStream (dropImage, dropPng);

    slicer.filesDropped ({ broken.getFullPathName() }, 10, onBar);
    check (view.getLength() == 100800, "an unreadable file replaces nothing");
    slicer.filesDropped ({ tiny.getFullPathName(), hits.getFullPathName() }, 10, onBar);
    check (view.getLength() == 96 + 48000 && view.getCuts() == std::vector<int> { 96 }, "on the bar they replace it; a very short one is still a slice");
    juce::StringArray many;

    for (int n = 0; n < 70; ++n)
        many.add (tiny.getFullPathName());

    slicer.filesDropped (many, 10, onWave);
    check (view.getCuts().size() == 63 && view.getLength() == 96 * 63 + 48000, "64 slices at most, nothing uncut at the end");
    slicer.divide (true);
    check (instruments.getChildFile ("tiny/tiny.elmulti").existsAsFile() && instruments.getChildFile ("tiny").getNumberOfChildFiles (juce::File::findFiles) == 65,
           "dropped files become an instrument, a key each");

    // Dropping a folder on the left pane
    for (auto* c : main.getChildren())
        if (auto* browser = dynamic_cast<Browser*> (c))
        {
            check (browser->isInterestedInFileDrag ({ computer.getFullPathName() }) && ! browser->isInterestedInFileDrag ({ hits.getFullPathName() }),
                   "the browser takes a folder, not a file");
            browser->filesDropped ({ computer.getFullPathName() }, 10, 100);
            browser->select ({ hits });
            check (browser->getFolder() == computer && browser->getSelected() == hits, "a dropped folder is shown");
        }

    // Kit: reference, copy, convert, render, round robin
    main.addToPad (4, { onCard });
    main.addToPad (5, { hits, onCard });
    main.addToPad (6, { cd });
    main.addToPad (7, { hits });
    kit.pads[7].settings = { -6, -64, 12, true };
    kit.name = "TEST KIT";
    const auto saved = kit.save (session.card, session.cache);
    const auto file = root.getChildFile ("User/Drum Sets/TEST KIT.eldrum");
    check (saved.error.isEmpty() && file.existsAsFile(), "saved " + saved.error);
    const auto text = file.loadFileAsString();
    check (text.contains ("sample = \"../Single Samples/Drums/Bob's Kick.wav\""), "a sample on the card is referenced where it is");
    check (text.contains ("sample = '../Single Samples/kitwerk/hits.wav'") && kitwerk.getChildFile ("hits.wav").hasIdenticalContentTo (hits),
           "a computer sample is copied to User/Single Samples/kitwerk");

    const auto converted = session.cache.get (kitwerk.getChildFile ("cd.wav"), error);
    const auto reference = session.cache.get (cd, error);
    float worst = 1.0f;

    if (converted != nullptr && juce::exactlyEqual (converted->rate, 48000.0) && converted->buffer.getNumSamples() == 48000)
    {
        worst = 0.0f;

        for (int n = 200; n < 11000; ++n)
        {
            const double t = n / 48000.0;
            const float ideal = 0.5f * static_cast<float> (std::sin (juce::MathConstants<double>::twoPi * 1000.0 * t) * std::exp (-t * 25.0));
            worst = juce::jmax (worst, std::abs (converted->buffer.getSample (0, n) - ideal));
        }
    }

    check (worst < 0.001f, "44.1 kHz is converted to 48 kHz (error " + juce::String (worst, 6) + ")");

    const auto rendered = session.cache.get (kitwerk.getChildFile ("hits v-6 L64 t+12 r.wav"), error);
    check (rendered != nullptr && rendered->buffer.getNumChannels() == 2 && rendered->buffer.getNumSamples() == 24000, "vol / pan / tune / reverse are rendered");

    if (rendered != nullptr)
    {
        const float left = rendered->buffer.getMagnitude (0, 0, 24000), right = rendered->buffer.getMagnitude (1, 0, 24000);
        const float source = original->buffer.getMagnitude (0, 48000);
        check (std::abs (left - source * 0.5012f) < 0.02f && juce::exactlyEqual (right, 0.0f), "at -6 dB, hard left");
        check (rendered->buffer.getMagnitude (0, 23000, 900) > rendered->buffer.getMagnitude (0, 0, 900) * 5.0f, "and backwards");
    }

    // Back in
    Kit loaded;
    const auto loadError = Kit::load (loaded, file, session.card);
    check (loadError.isEmpty() && loaded.name == "TEST KIT", "loads back " + loadError);
    check (loaded.pads[5].getNumSlots() == 2 && loaded.pads[5].layers.size() == 1 && loaded.pads[5].getSlot (1)->file == onCard, "round robin kept");
    check (loaded.pads[7].settings.volume == -6 && loaded.pads[7].settings.pan == -64 && loaded.pads[7].settings.tune == 12
           && loaded.pads[7].settings.reverse && loaded.pads[7].getSlot (0)->file == hits, "settings come back with the original sample");
    const int before = kitwerk.getNumberOfChildFiles (juce::File::findFiles);
    loaded.save (session.card, session.cache);
    check (file.loadFileAsString() == text && kitwerk.getNumberOfChildFiles (juce::File::findFiles) == before, "saving again changes nothing");

    hits.moveFileTo (computer.getChildFile ("gone.wav"));
    Kit orphan;
    Kit::load (orphan, file, session.card);
    check (orphan.pads[7].settings.isNeutral() && orphan.pads[7].getSlot (0)->file.getFileName() == "hits v-6 L64 t+12 r.wav",
           "without the original, the rendered sample is used as it is");

    // A kit made on the Tonverk, its samples not here
    const auto foreign = root.getChildFile ("User/Drum Sets/foreign.eldrum");
    foreign.replaceWithText ("# ELEKTRON DRUM SET MAPPING FORMAT\nversion = 0\nname = 'New'\n\n[[key-zones]]\npitch = 72\nkey-center = 72.0\n\n"
                             "[[key-zones.velocity-layers]]\nvelocity = 0.54901963\nstrategy = 'PingPong'\n\n"
                             "[[key-zones.velocity-layers.sample-slots]]\nsample = '../Single Samples/x/a.wav'\ntrim-start = 5\n\n"
                             "[[key-zones.velocity-layers.sample-slots]]\nsample = '/mnt/sdcard/Elektron/b.wav'\n", false, false, "\n");
    const auto foreignText = foreign.loadFileAsString();
    Kit f;
    check (Kit::load (f, foreign, session.card).isEmpty() && f.name == "foreign", "opens a kit called 'New' by its file name");
    f.save (session.card, session.cache);
    check (foreign.loadFileAsString() == foreignText.replace ("'New'", "'foreign'"), "missing samples and unknown keys survive a save");

    foreign.replaceWithText ("version = 0\n[[key-zones]]\npitch = 40\n");
    check (Kit::load (f, foreign, session.card).isNotEmpty() && f.name == "foreign", "a kit on other notes is refused");

    // Round robin orders
    {
        juce::Random random (1);
        const auto play = [&random] (RoundRobin mode, int slots, int times)
        {
            std::vector<int> played;

            for (int i = 0, last = -1; i < times; ++i)
                played.push_back (last = getRoundRobinSlot (mode, slots, i, last, random));

            return played;
        };
        using Order = std::vector<int>;
        check (play (RoundRobin::forward, 3, 7) == Order { 0, 1, 2, 0, 1, 2, 0 }, "forward: first to last, looping");
        check (play (RoundRobin::pingPong, 3, 7) == Order { 0, 1, 2, 1, 0, 1, 2 }, "ping-pong: up, then back down");
        check (play (RoundRobin::reverse, 3, 7) == Order { 2, 1, 0, 2, 1, 0, 2 }, "reverse: last to first, looping");
        const auto count = [] (const Order& o)
        {
            int repeats = 0;

            for (size_t i = 1; i < o.size(); ++i)
                repeats += o[i] == o[i - 1] ? 1 : 0;

            return std::pair { repeats, std::set<int> (o.begin(), o.end()) };
        };
        const auto any = count (play (RoundRobin::random, 3, 300)), noRepeat = count (play (RoundRobin::randomNoRepeat, 3, 300));
        const std::set<int> all { 0, 1, 2 };
        check (any.first > 0 && any.second == all && noRepeat.first == 0 && noRepeat.second == all, "random repeats, random no repeat doesn't");
        bool single = true;

        for (const auto& t : roundRobinTypes)
            single = single && play (t.mode, 1, 3) == Order { 0, 0, 0 };

        check (single, "one sample plays in any order");

        Kit k;
        k.name = "ROUND ROBIN";
        bool kept = true;

        for (const auto& t : roundRobinTypes)
        {
            k.pads[0] = {};
            k.pads[0].addFile (onCard);
            k.pads[0].addFile (cd);
            k.pads[0].setStrategy (t.strategy);
            const auto kitSaved = k.save (session.card, session.cache);
            Kit back;
            kept = kept && kitSaved.error.isEmpty() && Kit::load (back, k.file, session.card).isEmpty()
                    && back.pads[0].hasRoundRobin() && findRoundRobin (back.pads[0].getStrategy()) == &t;
        }

        check (kept, "each order is saved and comes back");
        check (findRoundRobin ("ping-pong") == &roundRobinTypes[1] && findRoundRobin ("Sideways") == nullptr, "other spellings are read, unknown ones aren't guessed");
    }

    // Undo: one history for the pads, the name and the slicer
    {
        auto& look = juce::LookAndFeel::getDefaultLookAndFeel();
        const juce::ScopeGuard restoreLook { [&look] { juce::LookAndFeel::setDefaultLookAndFeel (&look); } };     // closing w resets it
        const auto source = computer.getChildFile ("gone.wav");     // hits.wav, renamed above
        MainComponent w (nullptr);
        w.setCard (root);
        auto& s = w.getSlicer();
        auto& v = s.getView();
        auto& k = w.getSession().kit;
        const auto key = [&w] (int modifiers) { w.keyPressed (juce::KeyPress ('z', modifiers, 0)); };
        const int cmd = juce::ModifierKeys::commandModifier, shift = juce::ModifierKeys::shiftModifier;
        const int middle = v.getBounds().getCentreY();
        const auto press = [&] (int at, int to, int clicks = 1)
        {
            const auto now = juce::Time::getCurrentTime();
            const auto event = [&] (int px, bool dragged)
            {
                return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), juce::Point<int> (px, v.getHeight() / 2).toFloat(),
                                         juce::ModifierKeys::leftButtonModifier, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &v, &v, now,
                                         juce::Point<int> (at, v.getHeight() / 2).toFloat(), now, clicks, dragged);
            };
            v.mouseDown (event (at, false));

            for (int px = at; px != to; px += to > at ? 1 : -1)
                v.mouseDrag (event (px, true));

            v.mouseUp (event (to, to != at));

            if (clicks == 2)
                v.mouseDoubleClick (event (to, false));
        };

        w.undo();
        check (! w.isDirty() && v.getSample() == nullptr, "undo: nothing to undo at first");
        s.open (source);
        press (200, 200, 2);
        const auto one = v.getCuts();
        press (200, 300);
        const auto moved = v.getCuts();
        s.filesDropped ({ cd.getFullPathName(), wide.getFullPathName() }, 10, middle);
        const auto joined = v.getSample();
        const auto joinedCuts = v.getCuts();
        check (one.size() == 1 && moved.size() == 1 && one != moved && joinedCuts.size() == 3, "(a cut, a drag, a drop)");
        key (cmd);
        check (v.getLength() == 48000 && v.getCuts() == moved, "undo a drop: the sample and cuts from before");
        key (cmd);
        check (v.getCuts() == one, "undo a drag, in one step");
        key (cmd);
        check (v.getCuts().empty() && v.getLength() == 48000, "undo a cut");
        key (cmd);
        check (v.getSample() == nullptr, "undo loading");
        for (int i = 0; i < 4; ++i)
            key (cmd | shift);
        check (v.getSample() == joined && v.getCuts() == joinedCuts, "redo all of it");
        check (! w.isDirty(), "slicing alone leaves the kit saved");

        for (auto* c : s.getChildren())
            if (auto* button = dynamic_cast<juce::TextButton*> (c); button != nullptr && button->getButtonText() == "REMOVE")
            {
                v.playSelected();
                button->onClick();
                check (v.getSample() == nullptr && v.getCuts().empty() && ! v.isPlaying() && ! button->isEnabled() && source.existsAsFile(),
                       "REMOVE empties the slicer, the file stays");
                w.undo();
                check (v.getSample() == joined && v.getCuts() == joinedCuts && button->isEnabled(), "undo REMOVE");
            }

        s.filesDropped ({ source.getFullPathName() }, 10, 5);
        w.undo();
        check (v.getSample() == joined, "undo a replace");
        press (400, 400);
        w.undo();
        check (v.getLength() == 48000, "selecting a slice is no step");
        w.redo();
        s.autoSlice();
        w.undo();
        check (v.getCuts() == joinedCuts, "undo AUTO");

        w.addToPad (7, { source });      // plays it too
        w.selectPad (0);
        const int playsBefore = w.getSession().player.getPlayCount (7);
        w.keyPressed (juce::KeyPress ('8', 0, '8'));
        check (w.getSession().player.getPlayCount (7) == playsBefore + 1, "key 8 plays pad 8");
        w.undo();

        w.addToPad (2, { source });
        w.addToPad (3, { cd, onCard });
        w.selectPad (0);
        w.undo();
        check (k.pads[3].getNumSlots() == 0 && k.pads[2].getNumSlots() == 1 && v.getSample() == joined, "undo a pad, the slicer stays");
        w.redo();
        w.selectPad (3);

        for (auto* c : w.getChildren())
            if (auto* box = dynamic_cast<juce::ComboBox*> (c))
            {
                box->setSelectedItemIndex (4, juce::sendNotificationSync);
                const auto chosen = k.pads[3].getStrategy();
                w.undo();
                check (chosen == roundRobinTypes[4].strategy && k.pads[3].getStrategy() == "Forward" && box->getText() == "FORWARD",
                       "choosing a round robin order, and undoing it");
                w.selectPad (2);
                check (! box->isEnabled(), "one sample: no order to choose");
            }

        k.name = "UNDO KIT";
        w.addToPad (4, { onCard });
        const auto undoFile = root.getChildFile ("User/Drum Sets/UNDO KIT.eldrum");
        w.save();
        check (undoFile.existsAsFile() && ! w.isDirty(), "saved");
        w.undo();
        check (w.isDirty() && k.pads[4].getNumSlots() == 0, "undo past a save: unsaved");
        w.redo();
        check (! w.isDirty() && k.pads[4].getNumSlots() == 1, "redo to it: saved");
        w.addToPad (5, { onCard });
        w.undo();
        w.addToPad (6, { onCard });
        w.redo();
        check (k.pads[5].getNumSlots() == 0 && k.pads[6].getNumSlots() == 1, "a new edit ends redo");
        w.openKit (undoFile);
        check (k.pads[6].getNumSlots() == 0 && ! w.isDirty(), "open the saved one");
        w.undo();
        check (k.pads[6].getNumSlots() == 1 && w.isDirty(), "undo opening: the unsaved kit is back");

        for (int i = 0; i < 300; ++i)
            v.setCuts ({ 1000 + i * 10 }), s.onEdit ("TEST");
        int count = 0;
        for (; count < 1000; ++count)
        {
            const auto was = v.getCuts();
            w.undo();
            if (v.getCuts() == was)
                break;
        }
        check (count == 199, "200 steps are kept (" + juce::String (count) + ")");
    }

    if (realKit.existsAsFile())
    {
        const auto copy = root.getChildFile ("User/Drum Sets").getChildFile (realKit.getFileName());
        realKit.copyFileTo (copy);
        const auto withoutName = [] (const juce::File& k)
        {
            juce::StringArray lines;
            lines.addLines (k.loadFileAsString().trim());
            lines.remove (2);
            return lines.joinIntoString ("\n");
        };
        Kit k;
        const auto kitError = Kit::load (k, copy, session.card);
        const auto kitSaved = k.save (session.card, session.cache);
        check (kitError.isEmpty() && kitSaved.error.isEmpty() && withoutName (copy) == withoutName (realKit),
               realKit.getFileName() + " survives open + save, now named " + k.name + " " + kitError + kitSaved.error);
    }

    // The picture
    main.getSlicer().open (computer.getChildFile ("gone.wav"));
    view.setCuts ({}, 42000);
    main.getSlicer().autoSlice();
    kit.pads[7].settings = { -6, -20, 3, true };
    main.openKit (file);
    kit.pads[5].setStrategy (roundRobinTypes[4].strategy);
    main.selectPad (5);
    const auto image = main.createComponentSnapshot (main.getLocalBounds());
    juce::FileOutputStream png (folder.getChildFile ("window.png"));
    juce::PNGImageFormat().writeImageToStream (image, png);

    cutInto (12);
    main.getSlicer().getView().selectSlice (2);
    juce::FileOutputStream multiPng (folder.getChildFile ("window-multi.png"));
    juce::PNGImageFormat().writeImageToStream (main.createComponentSnapshot (main.getLocalBounds()), multiPng);

    std::cout << (failures == 0 ? "all passed" : juce::String (failures) + " FAILED") << std::endl;
    return failures;
}

} // namespace kw
