#pragma once
#include <JuceHeader.h>
#include "../Bars.h"
#include "../SongInfo.h"
#include "../Theme.h"

// The song's bars and chords on a strip that slides left under a fixed line, where the music is now
// (docs/COMPASES.md). Everything in song time; the position always comes from the transport.
namespace ChordStrip
{
    struct Clock { double time = 0; bool playing = false; double speed = 1; };

    // The transport moves in steps (an audio block, its own 50 Hz update): between two of them the strip goes
    // on at the song's speed, always pulled back to the transport. Paused, stalled or after a jump: exactly there.
    struct Follower
    {
        double shown = 0, last = 0, still = 1;

        double step (const Clock& c, double dt)
        {
            constexpr double tolerance = 0.15; // more than a big buffer; a loop or a jump is further than that
            still = c.time != last ? 0.0 : still + dt;
            last = c.time;
            shown += dt * c.speed;
            const double error = c.time - shown;
            if (! c.playing || still > tolerance || std::abs (error) > tolerance)
                shown = c.time;
            else
                shown += error * jmin (1.0, dt * 6.0);
            return shown;
        }
    };

    // Time ↔ pixels: four average bars across, the line at a quarter of the width.
    struct Scale
    {
        double now = 0, pixelsPerSecond = 1;
        float line = 0;
        float x (double time) const   { return line + (float) ((time - now) * pixelsPerSecond); }
        double time (float px) const  { return now + (px - line) / pixelsPerSecond; }
    };

    inline Scale scaleFor (double barLength, double now, int width)
    {
        return { now, width / (4.0 * barLength), (float) width * 0.25f };
    }

    // Seconds of the song's usual bar (the median).
    inline double barLength (const std::vector<Bars::Bar>& bars)
    {
        std::vector<double> lengths;
        for (auto& b : bars)
            lengths.push_back (b.end - b.start);
        std::sort (lengths.begin(), lengths.end());
        return lengths.empty() ? 2.0 : lengths[lengths.size() / 2];
    }

    // The widest font up to `height` where `text` fits whole.
    inline Font fitted (const String& text, float height, float width)
    {
        const float w = GlyphArrangement::getStringWidth (Theme::title (height), text);
        return Theme::title (w > width ? height * jmax (0.0f, width) / w : height);
    }

    class Strip : public Component
    {
    public:
        Strip() { setOpaque (true); } // sliding never repaints what's behind

        std::function<Clock()> clock;
        std::function<void (double)> onSeek; // a click on a bar: its start

        void setBars (std::vector<Bars::Bar> b, bool isTrimmed)
        {
            bars = std::move (b);
            trimmed = isTrimmed;
            usualBar = barLength (bars);
            hasChords = Bars::firstWithChord (bars) >= 0;
            repaint();
        }

        int idealHeight (int windowHeight) const { return bars.empty() ? 40 : jlimit (104, 160, windowHeight * 17 / 100); }

        // Once per screen frame; paints only when the music moved.
        void frame (double seconds)
        {
            const double dt = jlimit (0.0, 0.1, seconds - std::exchange (lastFrame, seconds));
            const double before = follower.shown;
            if (clock != nullptr && follower.step (clock(), dt) != before)
                repaint();
        }

        double shownTime() const { return follower.shown; }
        Scale scale() const { return scaleFor (usualBar, follower.shown, getWidth()); }

        void paint (Graphics& g) override
        {
            const auto r = getLocalBounds().toFloat();
            const float w = r.getWidth(), h = r.getHeight();
            g.fillAll (Theme::lane);

            const auto s = scale();
            const double from = s.time (0), to = s.time (w);
            auto it = std::upper_bound (bars.begin(), bars.end(), from, [] (double t, auto& b) { return t < b.end; });
            const bool any = it != bars.end() && it->start < to;
            for (; it != bars.end() && it->start < to; ++it)
                paintBar (g, *it, s, h);

            if (const auto text = note (any); text.isNotEmpty())
            {
                g.setColour (Theme::muted);
                g.setFont (Theme::body (14.0f));
                g.drawText (text, any ? r.withTrimmedLeft (s.line + 16) : r, Justification::centred);
            }
            if (! bars.empty())
            {
                g.setColour (Theme::primary.withAlpha (0.35f));
                g.fillRect (s.line - 4.5f, 0.0f, 9.0f, h);
                g.setColour (Colours::white);
                g.fillRect (s.line - 1.5f, 0.0f, 3.0f, h);
            }
            g.setColour (Theme::outline);
            g.fillRect (0.0f, h - 1, w, 1.0f);
        }

        // What the strip says when there's nothing (or only bars) to show.
        String note (bool anyBarInView) const
        {
            if (bars.empty())      return String (u8"Aquí van los compases con sus acordes (cuando la canción tenga su análisis)");
            if (! anyBarInView)    return trimmed ? String (u8"Fuera del tramo") : String();
            return hasChords ? String() : String (u8"Sin acordes detectados en esta canción");
        }

        void mouseUp (const MouseEvent& e) override
        {
            if (const int i = Bars::indexAt (bars, scale().time (e.position.x)); i >= 0 && onSeek != nullptr && ! e.mouseWasDraggedSinceMouseDown())
                onSeek (bars[(size_t) i].start);
        }

    private:
        std::vector<Bars::Bar> bars;
        bool trimmed = false, hasChords = false;
        double usualBar = 2;
        Follower follower;
        double lastFrame = 0;
        VBlankAttachment vblank { this, [this] (double seconds) { frame (seconds); } };

        void paintBar (Graphics& g, const Bars::Bar& b, const Scale& s, float h)
        {
            const float top = h * 0.26f, bottom = h * 0.86f, x = s.x (b.start);
            g.setColour (Theme::muted.darker (0.25f));
            g.fillRect (x - 1, 0.0f, 2.0f, h);
            g.setColour (Theme::muted.darker (0.5f));
            for (auto t : b.beats)
                g.fillRect (s.x (t) - 0.5f, h * 0.9f, 1.0f, h * 0.1f);
            g.setColour (Theme::muted);
            g.setFont (Theme::mono (jmin (18.0f, h * 0.15f)));
            g.drawText (String (b.number), Rectangle<float> (x + 7, 0, 60, top), Justification::centredLeft, false);

            if (! hasChords)
                return;
            for (size_t i = 0; i < b.chords.size(); ++i)
            {
                const double start = b.chords[i].time, end = i + 1 < b.chords.size() ? b.chords[i + 1].time : b.end;
                const bool now = s.now >= start && s.now < end;
                const float alpha = s.now >= end ? 0.4f : 1.0f;
                const auto box = Rectangle<float>::leftTopRightBottom (s.x (start) + 4, top, s.x (end) - 4, bottom);
                if (box.getWidth() <= 0)
                    continue;
                g.setColour ((now ? Theme::primary.darker (0.9f) : Theme::raised).withMultipliedAlpha (alpha));
                g.fillRoundedRectangle (box, Theme::radius);
                g.setColour ((now ? Theme::primary.brighter (0.2f) : Theme::outline.brighter (0.1f)).withMultipliedAlpha (alpha));
                g.drawRoundedRectangle (box.reduced (0.5f), Theme::radius, now ? 2.0f : 1.0f);

                const auto name = SongInfo::chordLabel (b.chords, (int) i);
                const float pad = jmin (14.0f, box.getWidth() * 0.1f);
                g.setColour ((now ? Colours::white : Theme::text).withMultipliedAlpha (alpha));
                g.setFont (fitted (name, jmin (46.0f, h * 0.36f), box.getWidth() - 2 * pad));
                g.drawText (name, box.withTrimmedLeft (pad), Justification::centredLeft, false);
            }
        }

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Strip)
    };
}
