#pragma once

#include "Audio.h"
#include <vector>

namespace kw
{

//==============================================================================
/** The Tonverk's SD card, or a local folder laid out like it. */
struct Card
{
    juce::File root;

    bool isValid() const                        { return root != juce::File() && root.isDirectory(); }
    bool contains (const juce::File& f) const   { return isValid() && f.isAChildOf (root); }
    juce::File getUser() const                  { return root.getChildFile ("User"); }
    juce::File getSampleFolder() const          { return getUser().getChildFile ("Single Samples").getChildFile ("kitwerk"); }
    juce::File getKitFolder() const             { return getUser().getChildFile ("Drum Sets"); }
    juce::File getInstrumentFolder() const      { return getUser().getChildFile ("Multi-sampled Instruments"); }

    /** A mounted volume with the Tonverk's folders; invalid if there's none. */
    static Card findMounted();
};

//==============================================================================
struct Slot
{
    juce::File file;            // what the user picked (the original, not the rendered copy)
    juce::String rawPath;       // as written in the kit it came from
    juce::StringArray extra;    // other keys (trim, loop...), kept as they are
};

/** The order in which the samples of a layer play, as on the Tonverk. */
enum class RoundRobin { forward, pingPong, reverse, random, randomNoRepeat };

struct RoundRobinType
{
    RoundRobin mode;
    const char* label;
    const char* strategy;       // in the kit file
};

/** Only 'Forward' has been seen in files from a Tonverk: the other spellings are assumed. */
inline constexpr std::array<RoundRobinType, 5> roundRobinTypes { {
    { RoundRobin::forward,        "FORWARD",          "Forward" },
    { RoundRobin::pingPong,       "PING-PONG",        "PingPong" },
    { RoundRobin::reverse,        "REVERSE",          "Reverse" },
    { RoundRobin::random,         "RANDOM",           "Random" },
    { RoundRobin::randomNoRepeat, "RANDOM NO REPEAT", "RandomNoRepeat" }
} };

/** The type a kit file's strategy means, however its words are joined; null if it's none of them. */
const RoundRobinType* findRoundRobin (const juce::String& strategy);

/** The sample to play: count = how many have played before, last = the previous one (-1 = none). */
int getRoundRobinSlot (RoundRobin, int numSlots, int count, int last, juce::Random&);

struct Layer
{
    juce::String velocity { "0.49411765" }, strategy { "Forward" };
    juce::StringArray extra;
    std::vector<Slot> slots;    // more than one = round robin
};

struct Pad
{
    juce::String keyCenter;
    juce::StringArray extra;
    PadSettings settings;
    std::vector<Layer> layers;

    int getNumSlots() const;
    Slot* getSlot (int flatIndex);              // over all layers
    void addFile (const juce::File&);           // to the first layer
    void removeSlot (int flatIndex);
    bool hasRoundRobin() const;                 // a layer with more than one sample
    juce::String getStrategy() const;           // of the first such layer
    void setStrategy (const juce::String&);     // of all layers
};

/** One .eldrum: eight pads on the Subtracks machine's fixed notes. */
struct Kit
{
    static constexpr int numPads = 8;
    static constexpr std::array<int, numPads> notes { 60, 62, 64, 65, 67, 69, 71, 72 };

    juce::String name;
    juce::StringArray extra;
    std::array<Pad, numPads> pads;

    juce::File file;            // where it was loaded from / saved to
    juce::String fileKitName;   // its name at that point

    /** Where SAVE would put it. */
    juce::File getTarget (const Card&) const;

    /** Error text, or empty. The kit is only changed on success. */
    static juce::String load (Kit&, const juce::File&, const Card&);

    struct SaveResult
    {
        juce::String error;
        juce::StringArray messages;
        int stored = 0, rendered = 0;
    };

    /** Brings the samples onto the card, then writes the .eldrum. */
    SaveResult save (const Card&, SampleCache&);
};

//==============================================================================
/** Copies / writes into folder as name.wav, name_2.wav...: never overwrites, reuses an identical file. */
juce::File storeFile (const juce::File& folder, const juce::File& source);
juce::File storeData (const juce::File& folder, const juce::String& stem, const juce::MemoryBlock&);

struct DivideResult
{
    std::vector<juce::File> files;
    juce::String error;
};

/** Writes name-1.wav, name-2.wav... cuts = sorted inner cut positions in source samples, end = where the last slice ends. */
DivideResult divideSample (const Sample&, const juce::String& name, const std::vector<int>& cuts, int end, const Card&);

/** The note of an instrument's first slice, c3 in Elektron's file names. The others follow in semitones. */
static constexpr int firstSliceNote = 60;

/** C3 for 60. */
juce::String getNoteName (int note);

/** Writes the slices as a Multi Player instrument: User/Multi-sampled Instruments/name/name.elmulti and its samples.
    Never overwrites: name_2... if there's another instrument of that name. The result's files are the samples. */
DivideResult makeInstrument (const Sample&, const juce::String& name, const std::vector<int>& cuts, int end, const Card&);

} // namespace kw
