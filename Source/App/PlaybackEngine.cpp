#include "PlaybackEngine.h"
#include <cmath>

void PlaybackEngine::setBuffer (const juce::AudioBuffer<float>& src, double gainDb)
{
    const juce::ScopedLock sl (lock);
    stop();
    buffer = src;
    gain = juce::Decibels::decibelsToGain (gainDb);
    position = 0;
}

void PlaybackEngine::play()
{
    if (buffer.getNumSamples() > 0) playing = true;
}

void PlaybackEngine::stop()
{
    playing = false;
    position = 0;
}

void PlaybackEngine::prepareToPlay (int, double sampleRate)
{
    deviceRate = sampleRate;
}

void PlaybackEngine::getNextAudioBlock (const juce::AudioSourceChannelInfo& info)
{
    info.clearActiveBufferRegion();
    if (! playing.load()) return;
    const juce::ScopedLock sl (lock);
    if (buffer.getNumSamples() == 0) { playing = false; return; }

    // Playback assumes the device runs at the buffer's rate for the
    // common case; when rates differ we still play sample-for-sample
    // (pitch shifts) rather than fail — the app sets the device rate
    // from the first loaded track where the OS allows it.
    const int numOut = info.numSamples;
    int pos = position.load();
    const int remain = buffer.getNumSamples() - pos;
    const int toCopy = juce::jmin (numOut, remain);
    for (int ch = 0; ch < info.buffer->getNumChannels(); ++ch)
    {
        const int srcCh = juce::jmin (ch, buffer.getNumChannels() - 1);
        info.buffer->copyFrom (ch, info.startSample, buffer, srcCh, pos, toCopy);
    }
    info.buffer->applyGain (info.startSample, toCopy, (float) gain);
    pos += toCopy;
    position = pos;
    if (pos >= buffer.getNumSamples()) playing = false;
}
