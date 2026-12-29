#include "Audio.h"

namespace kw
{

juce::String PadSettings::getPanText() const
{
    return pan == 0 ? "C" : (pan < 0 ? "L" + juce::String (-pan) : "R" + juce::String (pan));
}

juce::String PadSettings::getSuffix() const
{
    auto withSign = [] (int v) { return (v > 0 ? "+" : "") + juce::String (v); };
    juce::String s;

    if (volume != 0)  s << " v" << withSign (volume);
    if (pan != 0)     s << " " << getPanText();
    if (tune != 0)    s << " t" << withSign (tune);
    if (reverse)      s << " r";

    return s;
}

std::array<float, 2> PadSettings::getGains() const
{
    // Balance: only the far side is turned down, so panning never clips
    const float p = pan < 0 ? static_cast<float> (pan) / 64.0f : static_cast<float> (pan) / 63.0f;
    const float g = juce::Decibels::decibelsToGain (static_cast<float> (volume));
    const float farSide = std::abs (p) >= 1.0f ? 0.0f : std::cos (std::abs (p) * juce::MathConstants<float>::halfPi);
    return { p > 0.0f ? g * farSide : g, p < 0.0f ? g * farSide : g };
}

//==============================================================================
SamplePtr loadSample (juce::AudioFormatManager& formats, const juce::File& file, juce::String& error)
{
    if (! file.existsAsFile())
    {
        error = "MISSING: " + file.getFileName();
        return {};
    }

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

    if (reader == nullptr || reader->lengthInSamples < 1 || reader->sampleRate <= 0.0 || reader->numChannels < 1)
    {
        error = "CAN'T READ " + file.getFileName();
        return {};
    }

    if (static_cast<double> (reader->lengthInSamples) > maxLoadSeconds * reader->sampleRate)
    {
        error = "LONGER THAN 10 MINUTES: " + file.getFileName();
        return {};
    }

    auto s = std::make_shared<Sample>();
    s->rate = reader->sampleRate;
    s->buffer.setSize (juce::jmin (2, static_cast<int> (reader->numChannels)), static_cast<int> (reader->lengthInSamples));

    if (! reader->read (&s->buffer, 0, s->buffer.getNumSamples(), 0, true, true))
    {
        error = "CAN'T READ " + file.getFileName();
        return {};
    }

    return s;
}

juce::AudioBuffer<float> resample (const juce::AudioBuffer<float>& in, double step)
{
    if (std::abs (step - 1.0) < 1.0e-9)
        return in;

    constexpr int zeroCrossings = 32, resolution = 512;
    static const auto kernel = []
    {
        std::vector<float> k (static_cast<size_t> (zeroCrossings * resolution + 2), 0.0f);

        for (int i = 0; i < zeroCrossings * resolution; ++i)
        {
            const double x = static_cast<double> (i) / resolution, px = juce::MathConstants<double>::pi * x;
            const double w = x / zeroCrossings;
            const double window = 0.42 + 0.5 * std::cos (juce::MathConstants<double>::pi * w)
                                       + 0.08 * std::cos (juce::MathConstants<double>::twoPi * w);
            k[static_cast<size_t> (i)] = static_cast<float> ((i == 0 ? 1.0 : std::sin (px) / px) * window);
        }

        return k;
    }();

    const int inLength = in.getNumSamples();
    const int outLength = juce::jmax (1, juce::roundToInt (inLength / step));
    const double cutoff = juce::jmin (1.0, 1.0 / step);
    const double reach = zeroCrossings / cutoff;
    juce::AudioBuffer<float> out (in.getNumChannels(), outLength);

    for (int ch = 0; ch < in.getNumChannels(); ++ch)
    {
        const auto* src = in.getReadPointer (ch);
        auto* dst = out.getWritePointer (ch);

        for (int i = 0; i < outLength; ++i)
        {
            const double centre = i * step;
            const int from = juce::jmax (0, static_cast<int> (std::ceil (centre - reach)));
            const int to = juce::jmin (inLength - 1, static_cast<int> (std::floor (centre + reach)));
            double sum = 0.0;

            for (int n = from; n <= to; ++n)
            {
                const double k = std::abs (n - centre) * cutoff * resolution;
                const auto index = static_cast<size_t> (k);

                if (index + 1 < kernel.size())
                {
                    const float frac = static_cast<float> (k - static_cast<double> (index));
                    sum += static_cast<double> (src[n] * (kernel[index] + frac * (kernel[index + 1] - kernel[index])));
                }
            }

            dst[i] = static_cast<float> (sum * cutoff);
        }
    }

    return out;
}

juce::AudioBuffer<float> render (const Sample& s, const PadSettings& settings, int start, int end, float& reduction)
{
    reduction = 0.0f;
    const int length = s.buffer.getNumSamples();
    start = juce::jlimit (0, length - 1, start);
    end = end < 0 ? length : juce::jlimit (start + 1, length, end);

    juce::AudioBuffer<float> part (s.buffer.getNumChannels(), end - start);

    for (int ch = 0; ch < part.getNumChannels(); ++ch)
        part.copyFrom (ch, 0, s.buffer, ch, start, end - start);

    if (settings.reverse)
        part.reverse (0, part.getNumSamples());

    const auto shifted = resample (part, s.rate / cardRate * std::pow (2.0, settings.tune / 12.0));

    // Panned mono becomes stereo; anything too short for the Tonverk gets silence at the end
    const int channels = settings.pan != 0 ? 2 : shifted.getNumChannels();
    juce::AudioBuffer<float> out (channels, juce::jmax (minCardSamples, shifted.getNumSamples()));
    out.clear();
    const auto gains = settings.getGains();

    for (int ch = 0; ch < channels; ++ch)
        out.copyFrom (ch, 0, shifted.getReadPointer (juce::jmin (ch, shifted.getNumChannels() - 1)),
                      shifted.getNumSamples(), gains[static_cast<size_t> (ch)]);

    constexpr float ceiling = 0.9999f;

    if (const float peak = out.getMagnitude (0, out.getNumSamples()); peak > ceiling)
    {
        out.applyGain (ceiling / peak);
        reduction = juce::Decibels::gainToDecibels (peak / ceiling);
    }

    return out;
}

juce::MemoryBlock makeWav (const juce::AudioBuffer<float>& buffer)
{
    juce::MemoryBlock block;
    std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::MemoryOutputStream> (block, false);
    auto writer = juce::WavAudioFormat().createWriterFor (stream, juce::AudioFormatWriterOptions{}
                                                                       .withSampleRate (cardRate)
                                                                       .withNumChannels (buffer.getNumChannels())
                                                                       .withBitsPerSample (24));

    if (writer == nullptr || ! writer->writeFromAudioSampleBuffer (buffer, 0, buffer.getNumSamples()))
        return {};

    writer.reset();     // finishes the header
    return block;
}

//==============================================================================
bool SampleCache::canRead (const juce::File& f)
{
    return formats.findFormatForFileExtension (f.getFileExtension()) != nullptr;
}

SamplePtr SampleCache::get (const juce::File& file, juce::String& error)
{
    const auto time = file.getLastModificationTime();

    if (auto it = entries.find (file.getFullPathName()); it != entries.end() && it->second.time == time && file.existsAsFile())
        return it->second.sample;

    auto s = loadSample (formats, file, error);

    if (s != nullptr)
    {
        if (entries.size() > 64)    // browsing a big folder must not eat the memory
            entries.clear();

        entries[file.getFullPathName()] = { s, time };
    }

    return s;
}

//==============================================================================
Player::~Player()
{
    devices.removeAudioCallback (this);
    devices.closeAudioDevice();
}

void Player::open()
{
    devices.initialiseWithDefaultDevices (0, 2);
    devices.addAudioCallback (this);
}

void Player::play (int voice, SamplePtr sample, const PadSettings& settings, int start, int end)
{
    if (sample == nullptr)
        return;

    const int length = sample->buffer.getNumSamples();
    Voice v;
    v.start = juce::jlimit (0, length - 1, start);
    v.end = end < 0 ? length : juce::jlimit (v.start + 1, length, end);
    v.step = sample->rate * std::pow (2.0, settings.tune / 12.0) * (settings.reverse ? -1.0 : 1.0);
    v.position = settings.reverse ? v.end - 1 : v.start;
    v.gains = settings.getGains();
    v.sample = std::move (sample);
    v.active = true;
    ++playCounts[static_cast<size_t> (voice)];
    const int position = devices.getCurrentAudioDevice() != nullptr ? static_cast<int> (v.position) : -1;

    {
        const juce::SpinLock::ScopedLockType sl (lock);
        positions[static_cast<size_t> (voice)] = position;      // playing from now on, not from the next audio block
        std::swap (voices[static_cast<size_t> (voice)], v);
    }
    // the old sample is released here, never on the audio thread
}

void Player::stop (int voice)
{
    const juce::SpinLock::ScopedLockType sl (lock);
    voices[static_cast<size_t> (voice)].releasing = true;
}

void Player::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    deviceRate = device->getCurrentSampleRate();
}

void Player::audioDeviceIOCallbackWithContext (const float* const*, int, float* const* outputs, int numOutputs, int numSamples,
                                               const juce::AudioIODeviceCallbackContext&)
{
    for (int ch = 0; ch < numOutputs; ++ch)
        if (outputs[ch] != nullptr)
            juce::FloatVectorOperations::clear (outputs[ch], numSamples);

    const juce::SpinLock::ScopedTryLockType sl (lock);

    if (! sl.isLocked())
        return;

    const float fadeStep = static_cast<float> (1.0 / (0.004 * deviceRate));

    for (size_t n = 0; n < voices.size(); ++n)
    {
        auto& v = voices[n];

        if (v.active)
        {
            const auto& b = v.sample->buffer;
            const double step = v.step / deviceRate;

            for (int i = 0; i < numSamples; ++i)
            {
                if (v.position < v.start || v.position > v.end - 1 || v.fade <= 0.0f)
                {
                    v.active = false;
                    break;
                }

                const int i0 = static_cast<int> (v.position), i1 = juce::jmin (i0 + 1, v.end - 1);
                const float frac = static_cast<float> (v.position - i0);

                for (int ch = 0; ch < juce::jmin (2, numOutputs); ++ch)
                {
                    if (outputs[ch] == nullptr)
                        continue;

                    const auto* src = b.getReadPointer (juce::jmin (ch, b.getNumChannels() - 1));
                    outputs[ch][i] += (src[i0] + frac * (src[i1] - src[i0])) * v.gains[static_cast<size_t> (ch)] * v.fade;
                }

                if (v.releasing)
                    v.fade -= fadeStep;

                v.position += step;
            }
        }

        positions[n] = v.active ? static_cast<int> (v.position) : -1;
    }

    for (int ch = 0; ch < numOutputs; ++ch)
        if (outputs[ch] != nullptr)
            juce::FloatVectorOperations::clip (outputs[ch], outputs[ch], -1.0f, 1.0f, numSamples);
}

} // namespace kw
