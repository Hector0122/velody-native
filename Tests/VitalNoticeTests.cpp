#include <JuceHeader.h>
#include "../Source/VitalNotice.h"

// A kept take → a notice for Vital: minutes, what goes in it, and the pending file that keeps
// what couldn't go (offline, or before the cloud has /v1/vital) without ever sending one twice.
struct VitalNoticeTests : UnitTest
{
    VitalNoticeTests() : UnitTest ("VitalNotice") {}

    void runTest() override
    {
        using namespace VitalNotice;

        beginTest ("minutes of a take: a slip isn't sent, the rest rounds to at least 1");
        expectEquals (minutesFor (3.0), 0);
        expectEquals (minutesFor (9.9), 0);
        expectEquals (minutesFor (12.0), 1);
        expectEquals (minutesFor (89.0), 1);
        expectEquals (minutesFor (12 * 60.0 + 20), 12);
        expectEquals (minutesFor (99999.0), 1440);

        beginTest ("the notice: ref, minutes, song and date");
        auto n = notice ("toma-1", 12, "  Persiana americana ", dateOf (Time (2026, 11, 29, 23, 50))); // month is 0-based: Dec 29
        expectEquals (n["ref"].toString(), String ("toma-1"));
        expectEquals ((int) n["minutos"], 12);
        expectEquals (n["cancion"].toString(), String ("Persiana americana"));
        expectEquals (n["fecha"].toString(), String ("2026-12-29"));
        expect (! notice ("toma-2", 3, "", "2026-12-29").hasProperty ("cancion"));
        expect (newRef() != newRef() && newRef().startsWith ("toma-"));

        auto f = File::getSpecialLocation (File::tempDirectory).getChildFile ("velody-vital-test.json");
        f.deleteFile();
        StringArray sent;
        int answer = 200;
        auto post = [&] (const var& p) { sent.add (p["ref"].toString()); return answer; };

        beginTest ("sent fine: nothing waits");
        flush (f, notice ("a", 5, "x", "2026-12-29"), post);
        expect (sent == StringArray ("a") && ! f.existsAsFile());

        beginTest ("offline: it waits, and the next take sends both, oldest first");
        sent.clear();
        answer = 0;
        flush (f, notice ("b", 5, "x", "2026-12-29"), post);
        expect (sent == StringArray ("b") && loadPending (f).size() == 1);
        flush (f, notice ("c", 5, "x", "2026-12-29"), post); // still offline: only one knock
        expect (sent == StringArray ("b", "b") && loadPending (f).size() == 2);
        answer = 200;
        sent.clear();
        flush (f, {}, post); // Velody starting again
        expect (sent == StringArray ("b", "c") && ! f.existsAsFile());

        beginTest ("the cloud without /v1/vital yet (404) keeps it; a 400 is dropped");
        answer = 404;
        flush (f, notice ("d", 5, "x", "2026-12-29"), post);
        expectEquals (loadPending (f).size(), 1);
        answer = 400;
        flush (f, {}, post);
        expect (! f.existsAsFile());
        expect (keepForRetry (503) && keepForRetry (0) && ! keepForRetry (401) && ! keepForRetry (422));

        beginTest ("never more than maxPending waiting");
        answer = 0;
        for (int i = 0; i < maxPending + 5; ++i)
            savePending (f, [&] { auto p = loadPending (f); p.add (notice ("r" + String (i), 1, "", "2026-12-29")); return p; }());
        flush (f, {}, post);
        expect (loadPending (f).size() <= maxPending);
        expectEquals (loadPending (f).getLast()["ref"].toString(), "r" + String (maxPending + 4));
        f.deleteFile();
    }
};

static VitalNoticeTests vitalNoticeTests;
