#pragma once
#include <JuceHeader.h>
#include "Metronome.h"

// The song as numbered 4/4 bars with their chords (docs/COMPASES.md), from the analysis already in
// .velody: same grid and same "1" as the metronome. No UI here; times are song time in seconds.
namespace Bars
{
    struct Bar
    {
        int number = 0; // 0 = the music comes in halfway through a bar (pickup); the first whole bar is 1
        double start = 0, end = 0;
        std::vector<Metronome::Chord> chords; // the one sounding at the start, then the changes inside; empty: song without chords
        std::vector<double> beats;            // the beats after the 1
    };

    // The bars heard in [from, to]: the trim's range, or from where the music starts to the song's end.
    inline std::vector<Bar> build (const Metronome::SongMeta& meta, double from, double to)
    {
        using namespace Metronome;
        std::vector<Bar> out;
        if (! (meta.bpm > 0) || ! std::isfinite (from) || ! std::isfinite (to) || to <= from)
            return out;

        // Beat i of the metronome's grid, extrapolated on both sides; without a grid, constant tempo.
        const double interval = 60.0 / meta.bpm;
        const auto& raw = meta.beatTimes;
        const auto grid = smoothBeatGrid (raw);
        const double median = medianBeatGap (grid, interval), gap = median > 0 ? median : interval;
        const int last = (int) grid.size() - 1;
        const double origin = raw.empty() ? meta.firstBeatOffset + interval : grid.front();
        auto beatAt = [&] (int i) { return i < 0 || last < 0 ? origin + i * gap : i > last ? grid.back() + (i - last) * gap : grid[(size_t) i]; };

        // The analysis puts chord changes on the raw beats, which the smoothing moves a little: matching by
        // beat (not by time) keeps a change on the 1 in its own bar. Two changes on one beat: the last stays.
        auto beatOf = [&] (double t)
        {
            const double first = raw.empty() ? origin : raw.front();
            if (raw.empty() || t <= first) return roundToInt ((t - first) / gap);
            if (t >= raw.back())           return last + roundToInt ((t - raw.back()) / gap);
            const int i = (int) (std::lower_bound (raw.begin(), raw.end(), t) - raw.begin());
            return t - raw[(size_t) i - 1] < raw[(size_t) i] - t ? i - 1 : i;
        };
        std::map<int, String> changes;
        for (auto& c : meta.chords)
            changes[beatOf (c.time)] = c.chord;

        int first = -(int) std::ceil (origin / gap); // a beat at or before 0…
        first -= mod (first - meta.downbeatShift, beatsPerBar); // …back to its bar's 1
        int number = 1;
        for (int i = first; beatAt (i) < to; i += beatsPerBar)
        {
            const double start = beatAt (i), end = beatAt (i + beatsPerBar), half = (end - start) / beatsPerBar / 2;
            if (end - from < half) continue; // before the music, or just its pre-roll
            if (to - start < half) break;    // a sliver at the end

            Bar b;
            const bool pickup = from - start >= half;
            b.number = pickup ? 0 : number++;
            b.start = pickup ? from : jmax (0.0, start);
            b.end = jmin (end, to);
            for (int k = 1; k < beatsPerBar; ++k)
                if (beatAt (i + k) > b.start && beatAt (i + k) < b.end)
                    b.beats.push_back (beatAt (i + k));

            if (! changes.empty())
            {
                const int firstBeat = pickup ? i + jmin (beatsPerBar - 1, roundToInt ((from - start) / (half * 2))) : i;
                auto next = changes.upper_bound (firstBeat);
                b.chords.push_back ({ b.start, next == changes.begin() ? String ("N") : std::prev (next)->second });
                for (; next != changes.end() && next->first < i + beatsPerBar && beatAt (next->first) < b.end; ++next)
                    if (next->second != b.chords.back().chord)
                        b.chords.push_back ({ beatAt (next->first), next->second });
            }
            out.push_back (std::move (b));
        }
        return out;
    }

    // The bar sounding at `time`; -1 before the first and after the last.
    inline int indexAt (const std::vector<Bar>& bars, double time)
    {
        auto it = std::upper_bound (bars.begin(), bars.end(), time, [] (double t, auto& b) { return t < b.start; });
        return it == bars.begin() || time >= bars.back().end ? -1 : (int) (it - bars.begin()) - 1;
    }

    // The bar where the harmony comes in: its first chord is the one the song starts on. -1 without chords.
    inline int firstWithChord (const std::vector<Bar>& bars)
    {
        for (size_t i = 0; i < bars.size(); ++i)
            for (auto& c : bars[i].chords)
                if (c.chord != "N")
                    return (int) i;
        return -1;
    }
}
