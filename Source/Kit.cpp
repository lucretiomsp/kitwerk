#include "Kit.h"

namespace kw
{

namespace
{
    // Kitwerk's own notes in the .eldrum are comments, which the Tonverk skips
    const juce::String padTag { "# kitwerk-pad " }, sourceTag { "# kitwerk-source " }, keyTag { "# kitwerk-key " };
    const juce::String devicePrefix { "/mnt/sdcard/" };

    juce::String quote (const juce::String& s)
    {
        if (! s.containsChar ('\''))
            return "'" + s + "'";

        return "\"" + s.replace ("\\", "\\\\").replace ("\"", "\\\"") + "\"";
    }

    /** The value of a TOML "key = value" line: strings unquoted, comments dropped. */
    juce::String parseValue (const juce::String& text)
    {
        const auto t = text.trim();

        if (t.startsWithChar ('\''))
            return t.substring (1).upToFirstOccurrenceOf ("'", false, false);

        if (! t.startsWithChar ('"'))
            return t.upToFirstOccurrenceOf ("#", false, false).trim();

        juce::String out;

        for (int i = 1; i < t.length() && t[i] != '"'; ++i)
        {
            if (t[i] == '\\' && i + 1 < t.length())
                ++i;

            out << juce::String::charToString (t[i]);
        }

        return out;
    }

    int findIntKey (const juce::StringArray& lines, const juce::String& key, int fallback)
    {
        for (const auto& l : lines)
            if (l.upToFirstOccurrenceOf ("=", false, false).trim() == key)
                return l.fromFirstOccurrenceOf ("=", false, false).trim().getIntValue();

        return fallback;
    }

    juce::File resolvePath (const juce::String& path, const juce::File& kitFile, const Card& card)
    {
        if (path.startsWith (devicePrefix))     // as the device sees its own card
            return card.isValid() ? card.root.getChildFile (path.substring (devicePrefix.length())) : juce::File();

        if (juce::File::isAbsolutePath (path))
            return juce::File (path);

        const auto f = kitFile.getParentDirectory().getChildFile (path);

        // A kit file opened from somewhere else: its paths are meant from User/Drum Sets
        if (! f.existsAsFile() && card.isValid() && ! card.contains (kitFile))
            return card.getKitFolder().getChildFile (path);

        return f;
    }

    juce::String makePath (const juce::File& target, const juce::File& kitFile)
    {
        return target.getRelativePathFrom (kitFile.getParentDirectory()).replaceCharacter ('\\', '/');
    }

    bool playsNatively (const juce::File& f)
    {
        return f.hasFileExtension ("wav;aif;aiff;flac;caf;m4a");
    }

    juce::String numbered (const juce::String& stem, int n)
    {
        return n > 1 ? stem + "_" + juce::String (n) : stem;
    }

    template <typename IsSame>
    juce::File findFreeName (const juce::File& folder, const juce::String& stem, const juce::String& extension, IsSame&& isSame)
    {
        for (int n = 1;; ++n)
            if (auto f = folder.getChildFile (numbered (stem, n) + extension); ! f.exists() || isSame (f))
                return f;
    }

    bool hasContent (const juce::File& f, const juce::MemoryBlock& data)
    {
        juce::MemoryBlock existing;
        return f.getSize() == static_cast<juce::int64> (data.getSize()) && f.loadFileAsData (existing) && existing == data;
    }

    juce::String cleanStem (const juce::String& s)
    {
        const auto legal = juce::File::createLegalFileName (s).trim();
        return legal.isEmpty() ? juce::String ("sample") : legal;
    }

    void parsePadSettings (const juce::String& text, PadSettings& s)
    {
        for (const auto& token : juce::StringArray::fromTokens (text, " ", {}))
        {
            const auto key = token.upToFirstOccurrenceOf ("=", false, false);
            const int v = token.fromFirstOccurrenceOf ("=", false, false).getIntValue();

            if (key == "vol")   s.volume = juce::jlimit (-48, 12, v);
            if (key == "pan")   s.pan = juce::jlimit (-64, 63, v);
            if (key == "tune")  s.tune = juce::jlimit (-24, 24, v);
            if (key == "rev")   s.reverse = v != 0;
        }
    }

    /** The slices as WAVs, or an error. */
    juce::String renderSlices (const Sample& sample, const std::vector<int>& cuts, int end, std::vector<juce::MemoryBlock>& parts)
    {
        std::vector<int> edges { 0 };
        edges.insert (edges.end(), cuts.begin(), cuts.end());
        edges.push_back (end);

        for (size_t i = 0; i + 1 < edges.size(); ++i)
        {
            float reduction = 0.0f;
            parts.push_back (makeWav (render (sample, {}, edges[i], edges[i + 1], reduction)));

            if (parts.back().isEmpty())
                return "CAN'T RENDER SLICE " + juce::String (static_cast<int> (i) + 1);
        }

        return {};
    }

    /** As in Elektron's file names: 060-c3, 071-h3. */
    juce::String getNoteText (int note)
    {
        static constexpr const char* names[] { "c", "c#", "d", "d#", "e", "f", "f#", "g", "g#", "a", "a#", "h" };
        return juce::String (note).paddedLeft ('0', 3) + "-" + names[note % 12] + juce::String (note / 12 - 2);
    }
}

//==============================================================================
juce::String getNoteName (int note)
{
    return juce::MidiMessage::getMidiNoteName (note, true, true, 3);
}

//==============================================================================
Card Card::findMounted()
{
    juce::Array<juce::File> volumes;
    juce::File::findFileSystemRoots (volumes);

   #if JUCE_MAC
    volumes.addArray (juce::File ("/Volumes").findChildFiles (juce::File::findDirectories, false));
   #elif JUCE_LINUX
    for (const auto* parent : { "/media", "/run/media" })       // /media/<user>/<volume>
        for (const auto& user : juce::File (parent).findChildFiles (juce::File::findDirectories, false))
            volumes.addArray (user.findChildFiles (juce::File::findDirectories, false));
   #endif

    for (const auto& v : volumes)
        if (v.getChildFile ("Elektron").isDirectory() && v.getChildFile ("User").isDirectory())
            return { v };

    return {};
}

//==============================================================================
const RoundRobinType* findRoundRobin (const juce::String& strategy)
{
    const auto simplify = [] (const juce::String& s) { return s.toLowerCase().removeCharacters (" -_"); };

    for (const auto& t : roundRobinTypes)
        if (simplify (t.strategy) == simplify (strategy))
            return &t;

    return nullptr;
}

int getRoundRobinSlot (RoundRobin mode, int numSlots, int count, int last, juce::Random& random)
{
    if (numSlots < 2)
        return 0;

    switch (mode)
    {
        case RoundRobin::forward:   break;
        case RoundRobin::reverse:   return numSlots - 1 - count % numSlots;
        case RoundRobin::random:    return random.nextInt (numSlots);

        case RoundRobin::pingPong:
        {
            const int period = 2 * (numSlots - 1), n = count % period;     // the ends play once: 1 2 3 2 1 2..
            return juce::jmin (n, period - n);
        }

        case RoundRobin::randomNoRepeat:
            return juce::isPositiveAndBelow (last, numSlots) ? (last + 1 + random.nextInt (numSlots - 1)) % numSlots
                                                             : random.nextInt (numSlots);
    }

    return count % numSlots;
}

//==============================================================================
int Pad::getNumSlots() const
{
    int n = 0;

    for (const auto& l : layers)
        n += static_cast<int> (l.slots.size());

    return n;
}

Slot* Pad::getSlot (int index)
{
    for (auto& l : layers)
    {
        if (index >= 0 && index < static_cast<int> (l.slots.size()))
            return &l.slots[static_cast<size_t> (index)];

        index -= static_cast<int> (l.slots.size());
    }

    return nullptr;
}

void Pad::addFile (const juce::File& f)
{
    if (layers.empty())
        layers.emplace_back();

    layers.front().slots.push_back ({ f, {}, {} });
}

void Pad::removeSlot (int index)
{
    for (auto layer = layers.begin(); layer != layers.end(); ++layer)
    {
        auto& slots = layer->slots;

        if (index >= 0 && index < static_cast<int> (slots.size()))
        {
            slots.erase (slots.begin() + index);

            if (slots.empty())
                layers.erase (layer);

            return;
        }

        index -= static_cast<int> (slots.size());
    }
}

bool Pad::hasRoundRobin() const
{
    return std::any_of (layers.begin(), layers.end(), [] (const Layer& l) { return l.slots.size() > 1; });
}

juce::String Pad::getStrategy() const
{
    for (const auto& l : layers)
        if (l.slots.size() > 1)
            return l.strategy;

    return layers.empty() ? Layer().strategy : layers.front().strategy;
}

void Pad::setStrategy (const juce::String& strategy)
{
    for (auto& l : layers)
        l.strategy = strategy;
}

//==============================================================================
juce::File Kit::getTarget (const Card& card) const
{
    // Never into the factory library: only kits under User are written back in place
    const bool inPlace = file != juce::File() && card.isValid() && file.isAChildOf (card.getUser());

    if (inPlace && name == fileKitName)
        return file;

    return (inPlace ? file.getParentDirectory() : card.getKitFolder()).getChildFile (cleanStem (name) + ".eldrum");
}

juce::String Kit::load (Kit& result, const juce::File& file, const Card& card)
{
    if (! file.existsAsFile())
        return "MISSING: " + file.getFileName();

    Kit kit;
    kit.file = file;

    struct Zone
    {
        Pad pad;
        int note = -1;
        bool lostSource = false;    // the original of a rendered sample is gone
    };

    std::vector<Zone> zones;
    juce::StringArray lines, sourceKeys;
    juce::String source;
    lines.addLines (file.loadFileAsString());

    enum class Section { header, zone, layer, slot };
    auto section = Section::header;

    for (int n = 0; n < lines.size(); ++n)
    {
        const auto line = lines[n].trim();
        const auto bad = [&] (const juce::String& why) { return file.getFileName() + " LINE " + juce::String (n + 1) + ": " + why; };

        if (line.startsWith (padTag) && ! zones.empty())
            parsePadSettings (line.substring (padTag.length()), zones.back().pad.settings);
        else if (line.startsWith (sourceTag))
            source = line.substring (sourceTag.length()).trim();
        else if (line.startsWith (keyTag))
            sourceKeys.add (line.substring (keyTag.length()).trim());

        if (line.isEmpty() || line.startsWithChar ('#'))
            continue;

        if (line.startsWithChar ('['))
        {
            source.clear();
            sourceKeys.clear();

            if (line.startsWith ("[[key-zones]]"))
            {
                zones.emplace_back();
                section = Section::zone;
            }
            else if (line.startsWith ("[[key-zones.velocity-layers]]") && ! zones.empty())
            {
                zones.back().pad.layers.emplace_back();
                section = Section::layer;
            }
            else if (line.startsWith ("[[key-zones.velocity-layers.sample-slots]]") && ! zones.empty() && ! zones.back().pad.layers.empty())
            {
                zones.back().pad.layers.back().slots.emplace_back();
                section = Section::slot;
            }
            else
            {
                return bad ("UNKNOWN SECTION " + line);
            }

            continue;
        }

        if (! line.containsChar ('='))
            return bad ("NOT A KEY = VALUE LINE");

        const auto key = line.upToFirstOccurrenceOf ("=", false, false).trim();
        const auto value = parseValue (line.fromFirstOccurrenceOf ("=", false, false));

        if (section == Section::header)
        {
            if (key == "name")
                kit.name = value;
            else if (key != "version")
                kit.extra.add (line);
            else if (value != "0")
                return bad ("FORMAT VERSION " + value + " IS NOT SUPPORTED");
        }
        else if (section == Section::zone)
        {
            auto& zone = zones.back();

            if (key == "pitch")             zone.note = value.getIntValue();
            else if (key == "key-center")   zone.pad.keyCenter = value;
            else                            zone.pad.extra.add (line);
        }
        else if (section == Section::layer)
        {
            auto& layer = zones.back().pad.layers.back();

            if (key == "velocity")          layer.velocity = value;
            else if (key == "strategy")     layer.strategy = value;
            else                            layer.extra.add (line);
        }
        else
        {
            auto& slot = zones.back().pad.layers.back().slots.back();

            if (key != "sample")
            {
                slot.extra.add (line);
                continue;
            }

            slot.rawPath = value;
            slot.file = resolvePath (value, file, card);

            if (source.isNotEmpty())    // a rendered copy: go back to the original it was made from
            {
                if (const auto original = resolvePath (source, file, card); original.existsAsFile())
                {
                    slot.file = original;
                    slot.extra.addArray (sourceKeys);
                }
                else
                {
                    zones.back().lostSource = true;
                }
            }
        }
    }

    for (auto& z : zones)
    {
        const auto it = std::find (notes.begin(), notes.end(), z.note);

        if (it == notes.end())
            return file.getFileName() + ": NOTE " + juce::String (z.note) + " IS NOT ONE OF THE 8 PADS";

        // Use the rendered samples as they are: the settings are already in them
        if (z.lostSource)
        {
            z.pad.settings = {};

            for (auto& l : z.pad.layers)
                for (auto& s : l.slots)
                {
                    s.file = resolvePath (s.rawPath, file, card);
                    s.extra.clear();
                }
        }

        auto& pad = kit.pads[static_cast<size_t> (std::distance (notes.begin(), it))];

        if (! pad.layers.empty())
            return file.getFileName() + ": TWO ZONES ON NOTE " + juce::String (z.note);

        pad = std::move (z.pad);
    }

    // The Tonverk calls what it creates 'New': the file name says more
    if (kit.name.isEmpty() || kit.name == "New")
        kit.name = file.getFileNameWithoutExtension();

    kit.fileKitName = kit.name;
    result = std::move (kit);
    return {};
}

//==============================================================================
Kit::SaveResult Kit::save (const Card& card, SampleCache& cache)
{
    SaveResult result;

    const auto fail = [&result] (const juce::String& why)
    {
        result.error = why;
        return result;
    };

    if (! card.isValid())
        return fail ("NO CARD");

    if (name.trim().isEmpty())
        return fail ("THE KIT NEEDS A NAME");

    const auto target = getTarget (card);
    const auto folder = card.getSampleFolder();

    if (! folder.createDirectory().wasOk() || ! target.getParentDirectory().createDirectory().wasOk())
        return fail ("CAN'T WRITE TO " + card.root.getFullPathName());

    juce::StringArray out;
    out.add ("# ELEKTRON DRUM SET MAPPING FORMAT");
    out.add ("version = 0");
    out.add ("name = " + quote (name));
    out.addArray (extra);

    for (size_t p = 0; p < pads.size(); ++p)
    {
        auto& pad = pads[p];

        if (pad.getNumSlots() == 0)
            continue;

        const auto padName = "PAD " + juce::String (static_cast<int> (p) + 1);
        const auto& s = pad.settings;
        out.add ({});
        out.add ("[[key-zones]]");

        if (! s.isNeutral())
            out.add (padTag + "vol=" + juce::String (s.volume) + " pan=" + juce::String (s.pan)
                     + " tune=" + juce::String (s.tune) + " rev=" + juce::String (s.reverse ? 1 : 0));

        out.add ("pitch = " + juce::String (notes[p]));
        out.add ("key-center = " + (pad.keyCenter.isNotEmpty() ? pad.keyCenter : juce::String (notes[p]) + ".0"));
        out.addArray (pad.extra);

        for (auto& layer : pad.layers)
        {
            out.add ({});
            out.add ("[[key-zones.velocity-layers]]");
            out.add ("velocity = " + layer.velocity);
            out.add ("strategy = " + quote (layer.strategy));
            out.addArray (layer.extra);

            for (auto& slot : layer.slots)
            {
                out.add ({});
                out.add ("[[key-zones.velocity-layers.sample-slots]]");

                const bool onCard = card.contains (slot.file);

                if (! slot.file.existsAsFile())
                {
                    // Nothing to copy or render: keep a path on the card as it is, refuse anything else
                    if (! s.isNeutral())
                        return fail (padName + ": SAMPLE MISSING, CAN'T APPLY VOL / PAN / TUNE / REV");

                    if (! onCard && ! slot.rawPath.startsWith (devicePrefix))
                        return fail (padName + ": SAMPLE MISSING: " + slot.file.getFileName());

                    out.add ("sample = " + quote (slot.rawPath.startsWith (devicePrefix) ? slot.rawPath : makePath (slot.file, target)));
                    out.addArray (slot.extra);
                    result.messages.add (padName + " SAMPLE NOT FOUND");
                    continue;
                }

                if (s.isNeutral() && onCard && playsNatively (slot.file))
                {
                    out.add ("sample = " + quote (makePath (slot.file, target)));
                    out.addArray (slot.extra);
                    continue;
                }

                juce::String error;
                const auto sample = cache.get (slot.file, error);

                if (sample == nullptr)
                    return fail (padName + ": " + error);

                const bool copyAsIs = s.isNeutral() && playsNatively (slot.file) && juce::exactlyEqual (sample->rate, cardRate)
                                        && sample->buffer.getNumSamples() >= minCardSamples;
                juce::File stored;

                if (copyAsIs)
                {
                    stored = storeFile (folder, slot.file);
                }
                else
                {
                    float reduction = 0.0f;
                    const auto wav = makeWav (render (*sample, s, findIntKey (slot.extra, "trim-start", 0),
                                                      findIntKey (slot.extra, "trim-end", -1), reduction));
                    if (wav.isEmpty())
                        return fail (padName + ": CAN'T RENDER " + slot.file.getFileName());

                    stored = storeData (folder, slot.file.getFileNameWithoutExtension() + s.getSuffix(), wav);

                    if (reduction > 0.05f)
                        result.messages.add (padName + " TURNED DOWN " + juce::String (reduction, 1) + " dB, IT WOULD CLIP");
                }

                if (stored == juce::File())
                    return fail ("CAN'T WRITE TO " + folder.getFullPathName());

                ++(s.isNeutral() ? result.stored : result.rendered);

                if (! s.isNeutral())
                {
                    out.add (sourceTag + (onCard ? makePath (slot.file, target) : slot.file.getFullPathName()));

                    for (const auto& line : slot.extra)
                        out.add (keyTag + line);
                }

                out.add ("sample = " + quote (makePath (stored, target)));

                if (copyAsIs)
                    out.addArray (slot.extra);
            }
        }
    }

    if (! target.replaceWithText (out.joinIntoString ("\n") + "\n", false, false, "\n"))
        return fail ("CAN'T WRITE " + target.getFullPathName());

    file = target;
    fileKitName = name;
    return result;
}

//==============================================================================
juce::File storeFile (const juce::File& folder, const juce::File& source)
{
    const auto f = findFreeName (folder, cleanStem (source.getFileNameWithoutExtension()), source.getFileExtension(),
                                 [&source] (const juce::File& existing) { return existing.hasIdenticalContentTo (source); });

    if (f.existsAsFile())
        return f;

    if (source.copyFileTo (f) && f.getSize() == source.getSize())
        return f;

    f.deleteFile();     // half-written (card full): this name was free before
    return {};
}

juce::File storeData (const juce::File& folder, const juce::String& stem, const juce::MemoryBlock& data)
{
    const auto f = findFreeName (folder, cleanStem (stem), ".wav", [&data] (const juce::File& existing) { return hasContent (existing, data); });

    if (f.existsAsFile() || f.replaceWithData (data.getData(), data.getSize()))
        return f;

    return {};
}

DivideResult divideSample (const Sample& sample, const juce::String& name, const std::vector<int>& cuts, int end, const Card& card)
{
    DivideResult result;
    const auto folder = card.getSampleFolder();

    if (! card.isValid() || ! folder.createDirectory().wasOk())
    {
        result.error = "CAN'T WRITE TO THE CARD";
        return result;
    }

    std::vector<juce::MemoryBlock> parts;
    result.error = renderSlices (sample, cuts, end, parts);

    if (result.error.isNotEmpty())
        return result;

    // One free name for the whole set: name-1.. or, if other files are in the way, name_2-1..
    const auto stem = cleanStem (name);
    std::vector<juce::File> files;

    for (int n = 1; files.empty(); ++n)
    {
        for (size_t i = 0; i < parts.size(); ++i)
        {
            const auto f = folder.getChildFile (numbered (stem, n) + "-" + juce::String (static_cast<int> (i) + 1) + ".wav");

            if (f.exists() && ! hasContent (f, parts[i]))
            {
                files.clear();
                break;
            }

            files.push_back (f);
        }
    }

    for (size_t i = 0; i < parts.size(); ++i)
    {
        if (! files[i].exists() && ! files[i].replaceWithData (parts[i].getData(), parts[i].getSize()))
        {
            result.error = "CAN'T WRITE " + files[i].getFileName();
            return result;
        }
    }

    result.files = std::move (files);
    return result;
}

DivideResult makeInstrument (const Sample& sample, const juce::String& name, const std::vector<int>& cuts, int end, const Card& card)
{
    DivideResult result;
    const auto parent = card.getInstrumentFolder();

    if (! card.isValid() || ! parent.createDirectory().wasOk())
    {
        result.error = "CAN'T WRITE TO THE CARD";
        return result;
    }

    if (firstSliceNote + static_cast<int> (cuts.size()) > 127)
    {
        result.error = "TOO MANY SLICES FOR THE KEYBOARD";
        return result;
    }

    std::vector<juce::MemoryBlock> parts;
    result.error = renderSlices (sample, cuts, end, parts);

    if (result.error.isNotEmpty())
        return result;

    for (int n = 1;; ++n)
    {
        const auto stem = numbered (cleanStem (name), n);
        const auto folder = parent.getChildFile (stem);
        const auto mapping = folder.getChildFile (stem + ".elmulti");
        std::vector<juce::File> files;
        juce::StringArray out;
        out.add ("# ELEKTRON MULTI-SAMPLE MAPPING FORMAT");
        out.add ("version = 0");
        out.add ("name = " + quote (stem));

        for (size_t i = 0; i < parts.size(); ++i)
        {
            const int note = firstSliceNote + static_cast<int> (i);
            files.push_back (folder.getChildFile (stem + "-000-" + getNoteText (note) + ".wav"));

            // No loop-mode: plays once, like the factory's drum instruments
            out.add ({});
            out.add ("[[key-zones]]");
            out.add ("pitch = " + juce::String (note));
            out.add ("key-center = " + juce::String (note) + ".0");
            out.add ({});
            out.add ("[[key-zones.velocity-layers]]");
            out.add ("velocity = " + Layer().velocity);
            out.add ("strategy = " + quote (Layer().strategy));
            out.add ({});
            out.add ("[[key-zones.velocity-layers.sample-slots]]");
            out.add ("sample = " + quote (files.back().getFileName()));
        }

        const auto text = out.joinIntoString ("\n") + "\n";

        if (folder.exists())
        {
            bool same = mapping.existsAsFile() && mapping.loadFileAsString() == text;

            for (size_t i = 0; same && i < parts.size(); ++i)
                same = hasContent (files[i], parts[i]);

            if (! same)
                continue;       // another instrument: try the next name
        }
        else
        {
            bool ok = folder.createDirectory().wasOk();

            for (size_t i = 0; ok && i < parts.size(); ++i)
                ok = files[i].replaceWithData (parts[i].getData(), parts[i].getSize());

            if (! ok || ! mapping.replaceWithText (text, false, false, "\n"))
            {
                folder.deleteRecursively();     // half-written (card full): this folder was not there before
                result.error = "CAN'T WRITE " + folder.getFullPathName();
                return result;
            }
        }

        result.files = std::move (files);
        return result;
    }
}

} // namespace kw
