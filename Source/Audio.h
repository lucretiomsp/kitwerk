#pragma once

#include <JuceHeader.h>
#include <array>
#include <atomic>
#include <map>
#include <memory>

namespace kw
{

constexpr double cardRate = 48000.0;       // what the Tonverk plays natively
constexpr int minCardSamples = 96;         // shortest sample it accepts
constexpr double maxLoadSeconds = 600.0;

struct Sample
{
    juce::AudioBuffer<float> buffer;
    double rate = cardRate;
};

using SamplePtr = std::shared_ptr<const Sample>;

/** What .eldrum has no fields for: rendered into the sample when the kit is saved. */
struct PadSettings
{
    int volume = 0;         // dB
    int pan = 0;            // -64 (left) .. 63 (right)
    int tune = 0;           // semitones
    bool reverse = false;

    bool isNeutral() const noexcept     { return volume == 0 && pan == 0 && tune == 0 && ! reverse; }
    juce::String getSuffix() const;     // " v-6 L20 t+3 r"
    juce::String getPanText() const;
    std::array<float, 2> getGains() const;
};

/** Null + an error text when it can't be read. */
SamplePtr loadSample (juce::AudioFormatManager&, const juce::File&, juce::String& error);

/** Band-limited (windowed sinc). step = source samples per output sample. */
juce::AudioBuffer<float> resample (const juce::AudioBuffer<float>&, double step);

/** Range + settings -> 48 kHz audio. Turned down if it would clip; reduction (dB) says by how much. */
juce::AudioBuffer<float> render (const Sample&, const PadSettings&, int start, int end, float& reduction);

/** 24-bit 48 kHz WAV; empty on failure. */
juce::MemoryBlock makeWav (const juce::AudioBuffer<float>&);

//==============================================================================
/** Loaded samples by path, reloaded when the file changes. */
class SampleCache
{
public:
    SampleCache()                               { formats.registerBasicFormats(); }

    SamplePtr get (const juce::File&, juce::String& error);
    bool canRead (const juce::File&);

private:
    struct Entry { SamplePtr sample; juce::Time time; };
    juce::AudioFormatManager formats;
    std::map<juce::String, Entry> entries;
};

//==============================================================================
/** One voice per pad plus one for the browser / slicer. */
class Player  : private juce::AudioIODeviceCallback
{
public:
    static constexpr int previewVoice = 8, numVoices = 9;

    ~Player() override;
    void open();

    void play (int voice, SamplePtr, const PadSettings& = {}, int start = 0, int end = -1);
    void stop (int voice);

    /** Source sample being played, or -1. */
    int getPosition (int voice) const           { return positions[static_cast<size_t> (voice)].load(); }
    /** Goes up with every play(): tells whether the voice still plays what you started. */
    int getPlayCount (int voice) const          { return playCounts[static_cast<size_t> (voice)]; }

private:
    struct Voice
    {
        SamplePtr sample;
        double position = 0.0, step = 1.0;
        int start = 0, end = 0;
        std::array<float, 2> gains { 1.0f, 1.0f };
        float fade = 1.0f;
        bool active = false, releasing = false;
    };

    juce::AudioDeviceManager devices;
    juce::SpinLock lock;
    std::array<Voice, numVoices> voices;
    std::array<std::atomic<int>, numVoices> positions { -1, -1, -1, -1, -1, -1, -1, -1, -1 };
    std::array<int, numVoices> playCounts {};       // message thread only
    std::atomic<double> deviceRate { cardRate };

    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const*, int, int,
                                           const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped() override {}
};

} // namespace kw
