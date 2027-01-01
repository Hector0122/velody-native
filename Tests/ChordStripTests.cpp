#include <JuceHeader.h>
#include "../Source/ui/ChordStrip.h"

struct ChordStripTests : UnitTest
{
    ChordStripTests() : UnitTest ("Chord strip") {}

    static std::vector<Bars::Bar> bars (std::vector<Metronome::Chord> chords, int beats = 32)
    {
        Metronome::SongMeta m;
        m.bpm = 120;
        for (int i = 0; i < beats; ++i)
            m.beatTimes.push_back (i * 0.5);
        m.chords = std::move (chords);
        return Bars::build (m, 0, beats * 0.5);
    }

    static MouseEvent click (Component& c, float x)
    {
        const Point<float> p { x, 20 };
        return { Desktop::getInstance().getMainMouseSource(), p, ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, &c, &c, Time(), p, Time(), 1, false };
    }

    void runTest() override
    {
        using namespace ChordStrip;

        beginTest ("playing: slides evenly although the transport moves in steps, and stays next to it");
        Follower f;
        double worst = 0, smallest = 1, largest = 0, before = 0;
        for (int i = 1; i <= 600; ++i) // 10 s at 60 fps; the transport moves every 46 ms (2048 samples)
        {
            const double t = i / 60.0, transport = std::floor (t / 0.046) * 0.046;
            const double shown = f.step ({ transport, true, 1 }, 1 / 60.0);
            if (i > 60)
            {
                worst = jmax (worst, std::abs (shown - t));
                smallest = jmin (smallest, shown - before);
                largest = jmax (largest, shown - before);
            }
            before = shown;
        }
        expect (worst < 0.045, String (worst));
        expect (smallest > 0.011 && largest < 0.022, String (smallest) + " " + String (largest)); // a frame is 0.0167

        beginTest ("at another speed it moves at that speed");
        f = {};
        for (int i = 1; i <= 240; ++i)
            f.step ({ i / 60.0 * 0.5, true, 0.5 }, 1 / 60.0);
        expectWithinAbsoluteError (f.shown, 2.0, 0.01);

        beginTest ("paused: exactly the transport's place, still, and dragging the cursor moves it");
        expectEquals (f.step ({ 1.9, false, 1 }, 1 / 60.0), 1.9);
        expectEquals (f.step ({ 1.9, false, 1 }, 1 / 60.0), 1.9);
        expectEquals (f.step ({ 7.5, false, 1 }, 1 / 60.0), 7.5);

        beginTest ("a jump or the loop coming back: there at once, both ways");
        f.step ({ 7.51, true, 1 }, 1 / 60.0);
        expectEquals (f.step ({ 30, true, 1 }, 1 / 60.0), 30.0);
        expectEquals (f.step ({ 4, true, 1 }, 1 / 60.0), 4.0);

        beginTest ("playing but the audio stalled: it waits for it");
        for (int i = 0; i < 120; ++i)
            f.step ({ 4, true, 1 }, 1 / 60.0);
        expectEquals (f.shown, 4.0);

        beginTest ("scale: the line at a quarter of the width, four bars across, three to come");
        auto song = bars ({ { 0, "Bm" }, { 1, "G" }, { 2, "D" } });
        const auto s = scaleFor (barLength (song), 4, 1200);
        expectWithinAbsoluteError (s.x (4), 300.0f, 0.01f);
        expectWithinAbsoluteError (s.x (6) - s.x (4), 300.0f, 0.01f);
        expectWithinAbsoluteError (s.x (10), 1200.0f, 0.01f);
        expectWithinAbsoluteError (s.time (s.x (7.3)), 7.3, 1e-4);

        beginTest ("names always fit their block: the font shrinks, the text is never cut");
        for (auto* name : { "G", "Bm", "A#m", "F#m" })
            for (float width : { 20.0f, 55.0f, 300.0f })
                expect (GlyphArrangement::getStringWidth (fitted (name, 46, width), name) <= width + 1.0f, String (name) + " in " + String (width));
        expectEquals (fitted ("Bm", 46, 300).getHeight(), 46.0f);

        beginTest ("the strip: a frame follows the transport; paused, nothing new to paint");
        Clock now { 4, false, 1 };
        Strip strip;
        strip.setBounds (0, 0, 1200, 136);
        strip.clock = [&] { return now; };
        strip.setBars (song, false);
        strip.frame (1.0);
        expectEquals (strip.shownTime(), 4.0);
        now = { 4.02, true, 1 };
        strip.frame (1.0 + 1 / 60.0);
        expect (strip.shownTime() > 4.0 && strip.shownTime() < 4.03);

        beginTest ("a click on a bar goes to its start; where there's no bar, nothing");
        now = { 4, false, 1 };
        strip.frame (2.0);
        double sought = -1;
        strip.onSeek = [&] (double t) { sought = t; };
        strip.mouseUp (click (strip, 300 + 300 + 120)); // well inside the next bar
        expectWithinAbsoluteError (sought, 6.0, 1e-9);
        now.time = 0;
        strip.frame (2.1);
        sought = -1;
        strip.mouseUp (click (strip, 100)); // before the song
        expectEquals (sought, -1.0);

        beginTest ("the chord sounding is blue, the past ones dimmed");
        now.time = 5; // bars are D from 2 s on
        strip.frame (2.2);
        auto image = strip.createComponentSnapshot (strip.getLocalBounds());
        auto colourAt = [&] (double t) { return image.getPixelAt (roundToInt (strip.scale().x (t)), 105); };
        expect (colourAt (5.8).getBlue() > colourAt (5.8).getRed() + 60, colourAt (5.8).toString());
        expect (std::abs (colourAt (7.8).getBlue() - colourAt (7.8).getRed()) < 20, colourAt (7.8).toString());
        expect (colourAt (3.9).getBrightness() < colourAt (7.8).getBrightness());

        beginTest ("clear states: no analysis (and a low strip), no chords, outside the trim");
        expect (strip.note (true).isEmpty());
        strip.setBars (bars ({}), false);
        expectEquals (strip.note (true), String (u8"Sin acordes detectados en esta canción"));
        expectEquals (strip.idealHeight (800), 136);
        strip.setBars (song, true);
        expectEquals (strip.note (false), String (u8"Fuera del tramo"));
        strip.setBars ({}, false);
        expect (strip.note (false).contains (String (u8"análisis")));
        expectEquals (strip.idealHeight (800), 40);
        strip.createComponentSnapshot (strip.getLocalBounds()); // paints without bars

        beginTest ("a long song paints quickly: only the bars in view");
        std::vector<Metronome::Chord> many;
        for (int i = 0; i < 20000; ++i)
            many.push_back ({ i * 0.5, i % 2 == 0 ? "F#m" : "A" });
        strip.setBars (bars (many, 20000), false);
        now.time = 5000;
        strip.frame (3.0);
        const auto start = Time::getMillisecondCounterHiRes();
        for (int i = 0; i < 20; ++i)
            strip.createComponentSnapshot (strip.getLocalBounds());
        const double ms = (Time::getMillisecondCounterHiRes() - start) / 20;
        logMessage ("one frame of a 5000-bar song: " + String (ms, 2) + " ms");
        expect (ms < 50, String (ms));
    }
};

static ChordStripTests chordStripTests;
