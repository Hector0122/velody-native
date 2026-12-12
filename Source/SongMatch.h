#pragma once
#include <JuceHeader.h>

// Song names come from YouTube titles: "DLD -  Arsénico ｜｜ LETRA ｜｜ Una canción perfecta 👀",
// "Fleetwood Mac - Go Your Own Way (Official Audio)". Here: a clean «artist / title» to show, and the
// search (accents, case and punctuation don't matter, a typo is forgiven, the best matches come first).
// Kept apart from SongSearch.h's window so the Canciones menu (CloudUi) can use it too.
namespace SongSearch
{
    // Lower case without accents, for comparing.
    inline String fold (const String& s)
    {
        static const String from = String::fromUTF8 (u8"áàäâãåéèëêíìïîóòöôõúùüûñçÁÀÄÂÃÅÉÈËÊÍÌÏÎÓÒÖÔÕÚÙÜÛÑÇ");
        static const String to   = "aaaaaaeeeeiiiiooooouuuuncaaaaaaeeeeiiiiooooouuuunc";
        return s.toLowerCase().replaceCharacters (from, to);
    }

    // Folded words; anything that isn't a letter or digit separates them ("tacvba-ingrata" is two words).
    inline StringArray words (const String& s)
    {
        String spaced;
        for (auto c : fold (s))
            spaced += CharacterFunctions::isLetterOrDigit (c) ? c : (juce_wchar) ' ';
        auto out = StringArray::fromTokens (spaced, " ", "");
        out.removeEmptyStrings();
        return out;
    }

    inline bool isEmoji (juce_wchar c)
    {
        return c >= 0x1F000 || (c >= 0x2600 && c <= 0x27BF) || c == 0xFE0F || c == 0x200D;
    }

    // "(Official Video)", "[HD]", "(letra)": brackets that only describe the upload, not the song.
    inline bool isNoise (const String& inside)
    {
        static const StringArray noise { "official", "oficial", "video", "videoclip", "audio", "letra", "lyrics", "lyric",
                                         "hd", "hq", "4k", "visualizer", "visualiser", "mv", "clip", "remastered", "remasterizado" };
        for (auto& w : words (inside))
            if (noise.contains (w) || w.startsWith ("remaster"))
                return true;
        return false;
    }

    inline String clean (const String& name)
    {
        // After a "|" (also the full-width "｜") YouTube titles only add noise.
        auto s = name.upToFirstOccurrenceOf ("|", false, false).upToFirstOccurrenceOf (String::fromUTF8 (u8"｜"), false, false);

        String out;
        for (int i = 0; i < s.length(); ++i)
        {
            const auto c = s[i];
            const juce_wchar close = c == '(' ? ')' : c == '[' ? ']' : c == 0x300C ? (juce_wchar) 0x300D : 0; // 「letra」
            if (close != 0)
            {
                const int end = s.indexOfChar (i + 1, close);
                if (end > i && isNoise (s.substring (i + 1, end)))
                {
                    i = end;
                    continue;
                }
            }
            if (! isEmoji (c))
                out += CharacterFunctions::isWhitespace (c) ? (juce_wchar) ' ' : c; // a no-break space too
        }
        // "Mi Vida— DLD": an em/en dash separates like " - ".
        out = out.replace (String::fromUTF8 (u8"—"), " - ").replace (String::fromUTF8 (u8"–"), " - ");
        auto spaced = StringArray::fromTokens (out, " ", "");
        spaced.removeEmptyStrings();
        out = spaced.joinIntoString (" ");
        // "Soda Stereo - HQ - Entre Caníbales": a part between dashes that's only noise goes.
        StringArray parts;
        for (auto rest = out;;)
        {
            const int at = rest.indexOf (" - ");
            parts.add (at < 0 ? rest : rest.substring (0, at));
            if (at < 0)
                break;
            rest = rest.substring (at + 3);
        }
        parts.trim();
        parts.removeEmptyStrings();
        for (int i = parts.size(); --i >= 0;)
            if (parts.size() > 1 && isNoise (parts[i]) && words (parts[i]).size() <= 2)
                parts.remove (i);
        out = parts.joinIntoString (" - ");
        return out.isNotEmpty() ? out : name.trim();
    }

    struct Display { String artist, title; };

    // "Artist - Title" (or "Artist-Title" when there's no spaced dash); no dash: all title.
    inline Display display (const String& name)
    {
        const auto c = clean (name);
        int dash = c.indexOf (" - ");
        int skip = 3;
        if (dash < 0)
        {
            dash = c.indexOfChar ('-');
            skip = 1;
        }
        if (dash > 0)
        {
            Display d { c.substring (0, dash).trim(), c.substring (dash + skip).trim() };
            if (d.artist.isNotEmpty() && d.title.isNotEmpty())
                return d;
        }
        return { {}, c };
    }

    // Typos: at most one letter wrong, missing, extra or two swapped (Damerau, optimal string alignment).
    inline bool withinOneEdit (const String& a, const String& b)
    {
        const int n = a.length(), m = b.length();
        if (std::abs (n - m) > 1)
            return false;
        std::vector<std::vector<int>> d ((size_t) n + 1, std::vector<int> ((size_t) m + 1));
        for (int i = 0; i <= n; ++i) d[(size_t) i][0] = i;
        for (int j = 0; j <= m; ++j) d[0][(size_t) j] = j;
        for (int i = 1; i <= n; ++i)
            for (int j = 1; j <= m; ++j)
            {
                const int cost = a[i - 1] == b[j - 1] ? 0 : 1;
                auto& v = d[(size_t) i][(size_t) j];
                v = jmin (d[(size_t) i - 1][(size_t) j] + 1, d[(size_t) i][(size_t) j - 1] + 1, d[(size_t) i - 1][(size_t) j - 1] + cost);
                if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1])
                    v = jmin (v, d[(size_t) i - 2][(size_t) j - 2] + 1);
            }
        return d[(size_t) n][(size_t) m] <= 1;
    }

    // 0 = not a match. Every word of the query must be in the name, in any order: a whole word scores 4,
    // the start of one 3, inside one 2, a word with one typo (4+ letters) 1. An empty query matches all.
    inline int score (const String& name, const String& query)
    {
        const auto q = words (query);
        if (q.isEmpty())
            return 1;
        const auto n = words (name);
        int total = 0;
        for (auto& w : q)
        {
            int best = 0;
            for (auto& t : n)
            {
                best = jmax (best, t == w ? 4 : t.startsWith (w) ? 3 : t.contains (w) ? 2
                                 : w.length() >= 4 && t.length() >= 4 && withinOneEdit (t, w) ? 1 : 0);
                if (best == 4)
                    break;
            }
            if (best == 0)
                return 0;
            total += best;
        }
        return total;
    }

    inline bool matches (const String& name, const String& query) { return score (name, query) > 0; }
}
