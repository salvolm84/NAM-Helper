#include "SweepFile.h"

namespace audiofiles
{
    juce::Result loadSweep (const juce::File& file, SweepData& out)
    {
        if (! file.existsAsFile())
            return juce::Result::fail ("File not found: " + file.getFullPathName());

        juce::AudioFormatManager formats;
        formats.registerBasicFormats();

        std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

        if (reader == nullptr)
            return juce::Result::fail ("Unsupported or unreadable audio file: " + file.getFileName());

        if (std::abs (reader->sampleRate - kRequiredSampleRate) > 0.5)
            return juce::Result::fail ("The sweep must be 48 kHz (this file is "
                                       + juce::String (reader->sampleRate / 1000.0, 1) + " kHz).");

        if (reader->lengthInSamples <= 0 || reader->lengthInSamples > (juce::int64) kRequiredSampleRate * 60 * 20)
            return juce::Result::fail ("Unexpected sweep length (" + juce::String (reader->lengthInSamples) + " samples).");

        const int numSamples = (int) reader->lengthInSamples;

        SweepData data;
        data.file = file;
        data.sampleRate = reader->sampleRate;
        data.sourceChannels = (int) reader->numChannels;
        data.sourceBitDepth = (int) reader->bitsPerSample;
        data.samples.setSize (1, numSamples);

        if (! reader->read (&data.samples, 0, numSamples, 0, true, false))
            return juce::Result::fail ("Failed to read audio data from " + file.getFileName());

        const float peak = data.samples.getMagnitude (0, 0, numSamples);
        data.peakDbfs = juce::Decibels::gainToDecibels (peak, -100.0f);

        if (data.sourceChannels > 1)
            data.note = juce::String (data.sourceChannels) + "-channel file: using channel 1.";

        out = std::move (data);
        return juce::Result::ok();
    }

    juce::Result writeMonoWav (const juce::File& file, const juce::AudioBuffer<float>& buffer,
                               int numSamples, double sampleRate)
    {
        if (numSamples <= 0 || buffer.getNumChannels() < 1 || buffer.getNumSamples() < numSamples)
            return juce::Result::fail ("Nothing to write");

        if (auto parent = file.getParentDirectory(); ! parent.isDirectory())
            if (auto r = parent.createDirectory(); r.failed())
                return juce::Result::fail ("Cannot create folder " + parent.getFullPathName() + ": " + r.getErrorMessage());

        auto temp = file.getSiblingFile (file.getFileNameWithoutExtension() + ".partial.wav");
        temp.deleteFile();

        {
            std::unique_ptr<juce::OutputStream> stream = std::make_unique<juce::FileOutputStream> (temp);

            if (! static_cast<juce::FileOutputStream*> (stream.get())->openedOk())
                return juce::Result::fail ("Cannot write to " + temp.getFullPathName());

            juce::WavAudioFormat wav;
            const auto options = juce::AudioFormatWriterOptions{}
                                     .withSampleRate (sampleRate)
                                     .withNumChannels (1)
                                     .withBitsPerSample (kCaptureBitDepth);

            auto writer = wav.createWriterFor (stream, options);

            if (writer == nullptr)
                return juce::Result::fail ("Could not create a 24-bit WAV writer");

            if (! writer->writeFromAudioSampleBuffer (buffer, 0, numSamples))
                return juce::Result::fail ("Error while writing audio data");
        }

        if (file.exists() && ! file.deleteFile())
            return juce::Result::fail ("Cannot replace existing file " + file.getFullPathName());

        if (! temp.moveFileTo (file))
            return juce::Result::fail ("Cannot move recording into place: " + file.getFullPathName());

        return juce::Result::ok();
    }

    juce::String makeWavFileName (const juce::String& userText)
    {
        auto name = userText.trim();

        if (name.endsWithIgnoreCase (".wav"))
            name = name.dropLastCharacters (4).trimEnd();

        name = juce::File::createLegalFileName (name).trim();

        if (name.isEmpty())
            return {};

        return name + ".wav";
    }
}
