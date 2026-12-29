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
    view.setCuts ({});
    click (x);
    check (view.getCuts().size() == 1 && std::abs (view.getCuts()[0] - 16000) < 200, "a click cuts there");
    view.mouseDown (mouse (x, y, x, 1, false, false));
    view.mouseDrag (mouse (x * 2, y, x, 1, false, true));
    view.mouseUp (mouse (x * 2, y, x, 1, false, true));
    check (view.getCuts().size() == 1 && std::abs (view.getCuts()[0] - 32000) < 200, "dragging a cut moves it");
    click (x);
    click (x * 2, 1, true);
    check (view.getCuts().size() == 1 && view.getCuts()[0] < 17000, "a right-click deletes it");
    click (x);
    click (x, 2);
    view.mouseDoubleClick (mouse (x, y, x, 2, false, false));
    check (view.getCuts().empty(), "so does a double-click");
    click (4);
    click (x);
    click (x + 6);
    const auto close = view.getCuts();
    view.mouseDown (mouse (x * 2, 5, x * 2, 1, false, false));
    view.mouseUp (mouse (x * 2, 5, x * 2, 1, false, false));
    check (view.getCuts() == close, "the number strip only plays");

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
    main.getSlicer().autoSlice();
    kit.pads[7].settings = { -6, -20, 3, true };
    main.openKit (file);
    main.selectPad (5);
    const auto image = main.createComponentSnapshot (main.getLocalBounds());
    juce::FileOutputStream png (folder.getChildFile ("window.png"));
    juce::PNGImageFormat().writeImageToStream (image, png);

    std::cout << (failures == 0 ? "all passed" : juce::String (failures) + " FAILED") << std::endl;
    return failures;
}

} // namespace kw
