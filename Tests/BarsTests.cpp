#include <JuceHeader.h>
#include "../Source/Bars.h"

struct BarsTests : UnitTest
{
    BarsTests() : UnitTest ("Bars (chords per bar)") {}

    // `beats` beats, one per `gap` seconds from `first`.
    static Metronome::SongMeta song (double first, int beats, int shift, std::vector<Metronome::Chord> chords, double gap = 0.5)
    {
        Metronome::SongMeta m;
        m.bpm = 60.0 / gap;
        for (int i = 0; i < beats; ++i)
            m.beatTimes.push_back (first + i * gap);
        m.downbeatShift = shift;
        m.chords = std::move (chords);
        return m;
    }

    // "1:Em 2:G/D" — every bar's number and chords.
    static String text (const std::vector<Bars::Bar>& bars)
    {
        StringArray out;
        for (auto& b : bars)
        {
            StringArray names;
            for (auto& c : b.chords)
                names.add (c.chord);
            out.add (String (b.number) + ":" + names.joinIntoString ("/"));
        }
        return out.joinIntoString (" ");
    }

    void runTest() override
    {
        using namespace Bars;

        beginTest ("a normal song: whole bars, numbered from 1, each with the chord it starts on");
        auto meta = song (0, 16, 0, { { 0, "Em" }, { 2, "C" }, { 6, "G" } });
        auto bars = build (meta, 0, 8);
        expectEquals (text (bars), String ("1:Em 2:C 3:C 4:G"));
        for (size_t i = 0; i < bars.size(); ++i)
        {
            expectWithinAbsoluteError (bars[i].start, 2.0 * (double) i, 1e-9);
            expectWithinAbsoluteError (bars[i].end, 2.0 * (double) i + 2, 1e-9);
            expectEquals ((int) bars[i].beats.size(), 3);
            expectWithinAbsoluteError (bars[i].beats[1], 2.0 * (double) i + 1, 1e-9);
        }

        beginTest ("a change halfway through the bar: second chord, at its beat; it carries over to the next bar");
        bars = build (song (0, 12, 0, { { 0, "Em" }, { 3, "D" } }), 0, 6);
        expectEquals (text (bars), String ("1:Em 2:Em/D 3:D"));
        expectWithinAbsoluteError (bars[1].chords[1].time, 3.0, 1e-9);

        beginTest ("changes less than a beat apart count as one: the last one stays");
        expectEquals (text (build (song (0, 8, 0, { { 0, "Em" }, { 0.9, "A" }, { 1.1, "D" } }), 0, 4)), String ("1:Em/D 2:D"));
        expectEquals (text (build (song (0, 8, 0, { { 0, "Em" }, { 0.9, "A" }, { 1.1, "Em" } }), 0, 4)), String ("1:Em 2:Em"));

        beginTest ("no chords: the bars are still there, empty");
        bars = build (song (0, 8, 0, {}), 0, 4);
        expectEquals (text (bars), String ("1: 2:"));
        expectEquals (firstWithChord (bars), -1);

        beginTest ("not analysed, or nothing to show: no bars");
        expect (build ({}, 0, 100).empty());
        expect (build (meta, 5, 5).empty());
        expect (build (meta, 0, std::numeric_limits<double>::infinity()).empty());

        beginTest ("the 1 shifted: the beats before it are a pickup, bar 0, and the count starts at the 1");
        bars = build (song (0, 11, 3, { { 0, "A" }, { 1.5, "D" } }), 0, 5.5);
        expectEquals (text (bars), String ("0:A 1:D 2:D"));
        expectWithinAbsoluteError (bars[0].start, 0.0, 1e-9);
        expectEquals ((int) bars[0].beats.size(), 2);
        expectWithinAbsoluteError (bars[1].start, 1.5, 1e-9);

        beginTest ("the 1 is the metronome's accent, in every bar and for every shift");
        for (int shift = 0; shift < 4; ++shift)
        {
            auto m = song (0.7, 40, shift, { { 0.7, "A" } });
            std::vector<double> accents;
            for (auto& c : Metronome::clicks (m, 30))
                if (c.accent)
                    accents.push_back (c.time);
            bars = build (m, 0, 30);
            if (bars[0].number == 0)
                bars.erase (bars.begin());
            expectEquals ((int) bars.size(), (int) accents.size());
            for (size_t i = 0; i < jmin (bars.size(), accents.size()); ++i)
                expectWithinAbsoluteError (bars[i].start, accents[i], 1e-9);
        }

        beginTest ("intro before the first beat: bars counted back from the grid, without a chord yet");
        bars = build (song (4, 8, 0, { { 4, "Am" } }), 0, 8);
        expectEquals (text (bars), String ("1:N 2:N 3:Am 4:Am"));
        expectEquals (firstWithChord (bars), 2);

        beginTest ("the music start leaves out the silence; its pre-roll doesn't make a bar of its own");
        expectEquals (text (build (song (4, 8, 0, { { 4, "Am" } }), 3.97, 8)), String ("1:Am 2:Am"));
        expectEquals (text (build (song (4, 8, 0, { { 4, "Am" } }), 4.1, 8)), String ("1:Am 2:Am")); // comes in a hair late

        beginTest ("the trim: only its bars, counted from 1, cut at both ends");
        bars = build (song (0, 32, 0, { { 0, "Em" }, { 4, "C" }, { 9, "G" } }), 5, 11);
        expectEquals (text (bars), String ("0:C 1:C 2:C/G 3:G"));
        expectWithinAbsoluteError (bars.front().start, 5.0, 1e-9);
        expectWithinAbsoluteError (bars.back().end, 11.0, 1e-9);

        beginTest ("incomplete end: the last bar stops with the song, without changes after it; a sliver is left out");
        bars = build (song (0, 11, 0, { { 0, "Em" }, { 5.5, "B" } }), 0, 5.2);
        expectEquals (text (bars), String ("1:Em 2:Em 3:Em"));
        expectWithinAbsoluteError (bars.back().end, 5.2, 1e-9);
        expectEquals ((int) build (meta, 0, 8.1).size(), 4);

        beginTest ("past the last detected beat the bars go on with the song's tempo");
        expectEquals ((int) build (meta, 0, 12).size(), 6);

        beginTest ("uneven beats: a change on the 1 stays in its bar although the smoothing moves the beat");
        auto uneven = song (0, 16, 0, {});
        uneven.beatTimes[0] = 0.1; // the first beat detected, then a hole before the next ones
        for (size_t i = 1; i < 16; ++i)
            uneven.beatTimes[i] = 1.5 + 0.5 * (double) i;
        uneven.chords = { { uneven.beatTimes[0], "Em" }, { uneven.beatTimes[4], "C" }, { uneven.beatTimes[8], "G" }, { uneven.beatTimes[10], "D" } };
        bars = build (uneven, 0, uneven.beatTimes[15] + 0.4);
        if (bars[0].chords[0].chord == "N")
            bars.erase (bars.begin());
        StringArray firsts;
        for (auto& b : bars)
            firsts.add (b.chords[0].chord);
        expectEquals (firsts.joinIntoString (" "), String ("Em C G D"));

        beginTest ("no grid, only the tempo: same bars as the metronome's constant clicks");
        Metronome::SongMeta constant;
        constant.bpm = 120;
        constant.firstBeatOffset = 0.5;
        constant.chords = { { 1, "Em" }, { 4, "G" } };
        expectEquals (text (build (constant, 1, 5)), String ("1:Em 2:Em/G"));
        expectWithinAbsoluteError (build (constant, 1, 5)[1].start, Metronome::clicks (constant, 5)[4].time, 1e-9);

        beginTest ("indexAt: the bar sounding, including exactly on its 1");
        bars = build (meta, 0, 8);
        expectEquals (indexAt (bars, 0), 0);
        expectEquals (indexAt (bars, 1.99), 0);
        expectEquals (indexAt (bars, 2), 1);
        expectEquals (indexAt (bars, 8), -1);
        expectEquals (indexAt (bars, -0.1), -1);
        expectEquals (indexAt ({}, 1), -1);
    }
};

static BarsTests barsTests;
