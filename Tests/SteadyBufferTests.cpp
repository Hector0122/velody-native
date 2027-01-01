#include <JuceHeader.h>
#include "../Source/SteadyBuffer.h"
#include "../Source/SongEdit.h"
#include "TestAudio.h"

// A sound card like JUCE's JACK one: its buffer changes while it runs, without telling anyone. It has its
// own audio thread, and its input is a ramp, so a take with a sample missing or repeated shows.
struct FakeCard : AudioIODevice, private Thread
{
    static inline FakeCard* current = nullptr;
    static constexpr int rampLength = 30000;

    FakeCard() : AudioIODevice ("Fake card", "JACK"), Thread ("fake card") { current = this; }
    ~FakeCard() override { close(); current = nullptr; }

    StringArray getOutputChannelNames() override        { return { "l", "r" }; }
    StringArray getInputChannelNames() override         { return { "in" }; }
    Array<double> getAvailableSampleRates() override    { return { 48000.0 }; }
    Array<int> getAvailableBufferSizes() override       { return { buffer.load() }; }
    int getDefaultBufferSize() override                 { return buffer; }
    int getCurrentBufferSizeSamples() override          { return buffer; }
    double getCurrentSampleRate() override              { return 48000.0; }
    int getCurrentBitDepth() override                   { return 32; }
    BigInteger getActiveOutputChannels() const override { return BigInteger (3); }
    BigInteger getActiveInputChannels() const override  { return BigInteger (1); }
    int getOutputLatencyInSamples() override            { return 0; }
    int getInputLatencyInSamples() override             { return 0; }
    String getLastError() override                      { return {}; }

    String open (const BigInteger&, const BigInteger&, double, int) override { opened = true; startThread(); return {}; }
    void close() override      { stop(); stopThread (2000); opened = false; }
    bool isOpen() override     { return opened; }
    bool isPlaying() override  { return callback != nullptr; }
    void stop() override       { start (nullptr); }

    void start (AudioIODeviceCallback* c) override // as in juce_JackAudio.cpp
    {
        if (c == callback)
            return;
        if (c != nullptr)
            c->audioDeviceAboutToStart (this);
        auto* old = callback;
        {
            const ScopedLock sl (lock);
            callback = c;
        }
        if (old != nullptr)
            old->audioDeviceStopped();
    }

    // What JUCE does when the card's connections change (the interface is unplugged).
    void reconnect() { auto* c = callback; stop(); start (c); }

    void run() override
    {
        AudioBuffer<float> in (1, 4096), out (2, 4096);
        while (! threadShouldExit())
        {
            const int n = buffer;
            for (int i = 0; i < n; ++i)
                in.setSample (0, i, (float) (ramp++ % rampLength) / 65536.0f);
            {
                const ScopedLock sl (lock);
                if (callback != nullptr)
                    callback->audioDeviceIOCallbackWithContext (in.getArrayOfReadPointers(), 1, out.getArrayOfWritePointers(), 2, n, {});
            }
            wait (jmax (1, n / 48)); // real time
        }
    }

    std::atomic<int> buffer { 1024 };
    int64 ramp = 0;
    bool opened = false;
    AudioIODeviceCallback* callback = nullptr;
    CriticalSection lock;
};

struct FakeCardType : AudioIODeviceType
{
    FakeCardType() : AudioIODeviceType ("JACK") {}
    void scanForDevices() override {}
    StringArray getDeviceNames (bool) const override                 { return { "Fake card" }; }
    int getDefaultDeviceIndex (bool) const override                  { return 0; }
    int getIndexOfDevice (AudioIODevice* d, bool) const override     { return dynamic_cast<FakeCard*> (d) != nullptr ? 0 : -1; }
    bool hasSeparateInputsAndOutputs() const override                { return true; }
    AudioIODevice* createDevice (const String&, const String&) override { return new FakeCard(); }
};

struct SteadyBufferTests : UnitTest
{
    SteadyBufferTests() : UnitTest ("Buffer changes while running") {}

    static void run (int ms) { MessageManager::getInstance()->runDispatchLoopUntil (ms); }

    // Every sample of the take follows the one before it.
    void expectWholeTake (te::AudioTrack& track, double atLeastSeconds)
    {
        expectEquals (track.getClips().size(), 1);
        auto* clip = track.getClips().isEmpty() ? nullptr : dynamic_cast<te::WaveAudioClip*> (track.getClips()[0]);
        if (clip == nullptr)
            return;
        std::unique_ptr<AudioFormatReader> r (track.edit.engine.getAudioFileFormatManager().readFormatManager.createReaderFor (clip->getOriginalFile()));
        expect (r != nullptr);
        if (r == nullptr)
            return;
        expectGreaterThan ((double) r->lengthInSamples / r->sampleRate, atLeastSeconds);
        AudioBuffer<float> b (1, (int) r->lengthInSamples);
        r->read (&b, 0, b.getNumSamples(), 0, true, false);
        int jumps = 0;
        for (int i = 1; i < b.getNumSamples(); ++i)
            jumps += (roundToInt (b.getSample (0, i) * 65536) - roundToInt (b.getSample (0, i - 1) * 65536) + FakeCard::rampLength) % FakeCard::rampLength != 1;
        expectEquals (jumps, 0, "samples missing or repeated in the take");
    }

    void runTest() override
    {
        auto dir = File::createTempFile ("velody-buffer");
        TestAudio::writeSine (dir.getChildFile ("drums.wav"), 20.0, 440.0);
        {
            te::Engine engine { "VelodyTestsBuffer", nullptr, std::make_unique<SteadyBuffer::EngineBehaviour>() };
            auto& dm = engine.getDeviceManager();
            dm.deviceManager.addAudioDeviceType (std::make_unique<SteadyBuffer::DeviceType> (std::make_unique<FakeCardType>()));
            dm.initialise();
            run (100);
            expect (FakeCard::current != nullptr && dm.getNumWaveInDevices() == 1);
            if (FakeCard::current == nullptr || dm.getNumWaveInDevices() != 1)
                return;
            auto& card = *FakeCard::current;

            auto edit = SongEdit::openOrCreate (engine, dir.getChildFile ("song.tracktionedit"));
            SongEdit::CursorKeeper keeper (*edit);
            SongEdit::addStemTracks (*edit, { dir.getChildFile ("drums.wav") });
            edit->ensureNumberOfAudioTracks (2);
            auto* takes = te::getAudioTracks (*edit)[1];
            takes->pluginList.insertPlugin (edit->getPluginCache().createNewPlugin (te::ReverbPlugin::xmlTypeName, {}), 0, nullptr);
            edit->playInStopEnabled = true;
            auto& t = edit->getTransport();
            dm.getWaveInDevice (0)->setEnabled (true);
            t.ensureContextAllocated();
            auto arm = [&]
            {
                for (auto in : edit->getAllInputDevices())
                    if (in->getInputDevice().getDeviceType() == te::InputDevice::waveDevice)
                    {
                        [[maybe_unused]] auto r = in->setTarget (takes->itemID, true, nullptr, 0);
                        in->setRecordingEnabled (takes->itemID, true);
                    }
                edit->restartPlayback();
                run (100);
            };
            arm();

            // The graph is remade after each change (adding an effect, a new take…): that's what crashed.
            auto changeBuffers = [&]
            {
                for (int b : { 128, 256, 64, 512, 1024, 128, 1024, 2048, 64, 1024 })
                {
                    card.buffer = b;
                    edit->restartPlayback();
                    run (60);
                    expectEquals (dm.getBlockSize(), 1024); // what every graph is made for
                    expectEquals (SteadyBuffer::currentSize (*dm.deviceManager.getCurrentAudioDevice()), b); // what's shown
                }
            };

            beginTest ("the buffer goes down and up, paused");
            changeBuffers();
            expect (! t.isPlaying());

            beginTest ("… playing: it goes on");
            t.play (false);
            changeBuffers();
            expect (t.isPlaying() && t.getPosition().inSeconds() > 0.3);
            t.stop (false, false);

            beginTest ("… recording: the take is whole");
            t.record (false);
            run (100);
            expect (t.isRecording());
            changeBuffers();
            expect (t.isRecording());
            t.stop (false, false);
            expectWholeTake (*takes, 0.5);

            beginTest ("the card stops while recording (unplugged, another one chosen): the take is kept");
            takes->getClips()[0]->removeFromParent();
            SteadyBuffer::onDeviceStopped = [&] { if (t.isRecording()) t.stop (false, false); };
            t.record (false);
            run (500);
            expect (t.isRecording());
            card.reconnect();
            run (200);
            expect (! t.isRecording());
            expectWholeTake (*takes, 0.3);
            SteadyBuffer::onDeviceStopped = nullptr;

            beginTest ("… and it can play again");
            t.setPosition ({});
            t.play (false);
            run (500);
            expect (t.isPlaying() && t.getPosition().inSeconds() > 0.05);
            t.stop (false, false);
        }

        beginTest ("MIDI devices are looked for at once, not 4 s later (that stopped the song)");
        {
            te::Engine engine { "VelodyTestsBuffer", nullptr, std::make_unique<SteadyBuffer::EngineBehaviour>() };
            auto& dm = engine.getDeviceManager();
            SteadyBuffer::openDevices (dm);
            run (500);
            expectGreaterThan (dm.getNumMidiInDevices(), 0); // at least "All MIDI Ins"

            beginTest ("… and not while playing or recording");
            SteadyBuffer::scanMidiOnlyWhenStopped (dm, true);
            expectEquals (dm.getMidiDeviceScanIntervalSeconds(), 0);
            SteadyBuffer::scanMidiOnlyWhenStopped (dm, false);
            expectEquals (dm.getMidiDeviceScanIntervalSeconds(), SteadyBuffer::midiScanSeconds);
        }
        dir.deleteRecursively();
    }
};

static SteadyBufferTests steadyBufferTests;
