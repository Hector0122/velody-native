#pragma once
#include <JuceHeader.h>

namespace te = tracktion;

// With JACK (PipeWire) the buffer changes while the device is open: from Velody's latency menu, or because
// another app asks for a different one. JUCE reports the new size at once, but Tracktion only reads it when
// the device starts: a playback graph rebuilt while the buffer was small got small memory, and when the
// buffer grew again the next block was written past its end (Velody crashed).
// These wrap JUCE's device so that, while it runs, its size is the one it started with: graphs are always
// made for that, smaller blocks fit, and JUCE splits bigger ones. The audio never has to stop.
namespace SteadyBuffer
{
    // Called when a device stops (unplugged, another one chosen, its connections changed), on the message
    // thread and before Tracktion remakes its inputs: that throws away a take being recorded.
    inline std::function<void()> onDeviceStopped;

    class Device : public AudioIODevice, private AudioIODeviceCallback
    {
    public:
        explicit Device (std::unique_ptr<AudioIODevice> d) : AudioIODevice (d->getName(), d->getTypeName()), inner (std::move (d)) {}
        ~Device() override { close(); }

        int getCurrentBufferSizeSamples() override     { return size; }
        Array<int> getAvailableBufferSizes() override  { auto sizes = inner->getAvailableBufferSizes(); sizes.addIfNotAlreadyThere (size); return sizes; }
        int getDefaultBufferSize() override            { return inner->getDefaultBufferSize(); }

        String open (const BigInteger& ins, const BigInteger& outs, double rate, int buffer) override
        {
            auto error = inner->open (ins, outs, rate, buffer);
            size = inner->getCurrentBufferSizeSamples();
            return error;
        }

        void start (AudioIODeviceCallback* c) override
        {
            if (c == nullptr)
                return stop();
            callback = c;
            inner->start (this);
        }

        void stop() override   { inner->stop(); callback = nullptr; }
        void close() override  { inner->close(); callback = nullptr; }

        StringArray getOutputChannelNames() override          { return inner->getOutputChannelNames(); }
        StringArray getInputChannelNames() override           { return inner->getInputChannelNames(); }
        Array<double> getAvailableSampleRates() override      { return inner->getAvailableSampleRates(); }
        bool isOpen() override                                { return inner->isOpen(); }
        bool isPlaying() override                             { return inner->isPlaying(); }
        String getLastError() override                        { return inner->getLastError(); }
        double getCurrentSampleRate() override                { return inner->getCurrentSampleRate(); }
        int getCurrentBitDepth() override                     { return inner->getCurrentBitDepth(); }
        BigInteger getActiveOutputChannels() const override   { return inner->getActiveOutputChannels(); }
        BigInteger getActiveInputChannels() const override    { return inner->getActiveInputChannels(); }
        int getOutputLatencyInSamples() override              { return inner->getOutputLatencyInSamples(); }
        int getInputLatencyInSamples() override               { return inner->getInputLatencyInSamples(); }
        int getXRunCount() const noexcept override            { return inner->getXRunCount(); }

        const std::unique_ptr<AudioIODevice> inner;

    private:
        // JUCE restarts the device by itself when its connections change: the only other time the size is read.
        void audioDeviceAboutToStart (AudioIODevice*) override
        {
            size = inner->getCurrentBufferSizeSamples();
            callback->audioDeviceAboutToStart (this);
        }

        void audioDeviceIOCallbackWithContext (const float* const* ins, int numIns, float* const* outs, int numOuts,
                                               int numSamples, const AudioIODeviceCallbackContext& context) override
        {
            callback->audioDeviceIOCallbackWithContext (ins, numIns, outs, numOuts, numSamples, context);
        }

        void audioDeviceStopped() override
        {
            auto notify = [] { if (onDeviceStopped) onDeviceStopped(); };
            if (MessageManager::existsAndIsCurrentThread())
                notify();
            else
                MessageManager::callAsync (notify); // the JACK server went away: it tells from its own thread
            callback->audioDeviceStopped();
        }

        void audioDeviceError (const String& error) override  { callback->audioDeviceError (error); }

        AudioIODeviceCallback* callback = nullptr;
        int size = 0;
    };

    class DeviceType : public AudioIODeviceType, private AudioIODeviceType::Listener
    {
    public:
        explicit DeviceType (std::unique_ptr<AudioIODeviceType> t) : AudioIODeviceType (t->getTypeName()), inner (std::move (t)) { inner->addListener (this); }
        ~DeviceType() override { inner->removeListener (this); }

        void scanForDevices() override                             { inner->scanForDevices(); }
        StringArray getDeviceNames (bool inputs) const override    { return inner->getDeviceNames (inputs); }
        int getDefaultDeviceIndex (bool forInput) const override   { return inner->getDefaultDeviceIndex (forInput); }
        bool hasSeparateInputsAndOutputs() const override          { return inner->hasSeparateInputsAndOutputs(); }

        int getIndexOfDevice (AudioIODevice* d, bool asInput) const override
        {
            auto* steady = dynamic_cast<Device*> (d);
            return steady != nullptr ? inner->getIndexOfDevice (steady->inner.get(), asInput) : -1;
        }

        AudioIODevice* createDevice (const String& output, const String& input) override
        {
            std::unique_ptr<AudioIODevice> d (inner->createDevice (output, input));
            return d != nullptr ? new Device (std::move (d)) : nullptr;
        }

    private:
        void audioDeviceListChanged() override { callDeviceChangeListeners(); }

        const std::unique_ptr<AudioIODeviceType> inner;
    };

    // The engine doesn't open the devices by itself: openDevices() does, with the wrapped types.
    struct EngineBehaviour : te::EngineBehaviour
    {
        bool autoInitialiseDeviceManager() override    { return false; }
        bool addSystemAudioIODeviceTypes() override    { return false; }
    };

    constexpr int midiScanSeconds = 4; // Tracktion's default

    inline void openDevices (te::DeviceManager& dm)
    {
        OwnedArray<AudioIODeviceType> types;
        AudioDeviceManager().createAudioDeviceTypes (types);
        while (! types.isEmpty())
            dm.deviceManager.addAudioDeviceType (std::make_unique<DeviceType> (std::unique_ptr<AudioIODeviceType> (types.removeAndReturn (0))));
        dm.initialise();
        // Tracktion's first look for MIDI devices comes 4 s later, always counts as a change, and a change
        // stops what's playing. Look right away instead, before anyone can press Play.
        dm.setMidiDeviceScanIntervalSeconds (midiScanSeconds);
        dm.rescanMidiDeviceList();
    }

    // No looking for MIDI devices while playing or recording: finding a change stops the song and throws
    // the take away. A keyboard plugged in meanwhile appears after stopping.
    inline void scanMidiOnlyWhenStopped (te::DeviceManager& dm, bool playing)
    {
        const int seconds = playing ? 0 : midiScanSeconds;
        if (dm.getMidiDeviceScanIntervalSeconds() != seconds)
            dm.setMidiDeviceScanIntervalSeconds (seconds);
    }

    // The buffer in use right now, to show it.
    inline int currentSize (AudioIODevice& d)
    {
        auto* steady = dynamic_cast<Device*> (&d);
        return (steady != nullptr ? *steady->inner : d).getCurrentBufferSizeSamples();
    }
}
