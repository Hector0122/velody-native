#pragma once
#include <JuceHeader.h>
#include "CloudClient.h"

// When a take is kept (Grabar → Detener), Velody tells Vital: it shows up there as music practice
// ("Grabé en Velody: <canción>", with its minutes). The notice goes to the same cloud Worker
// (velody-cloud, POST /v1/vital), which hands it to Vital's buzón by service binding.
//
// It never gets in the way of the recording: the take is saved first, the notice goes after, on
// its own thread, and nothing waits for it. If it can't go now (offline, or the cloud doesn't have
// /v1/vital yet) it waits in ~/.config/Velody/vital-pendientes.json and goes the next time Velody
// starts or keeps another take. Each take has its own ref, so a retry never logs it twice in Vital.
namespace VitalNotice
{
    constexpr int maxPending = 100;

    // Wall-clock seconds of the take → whole minutes for Vital. A few seconds (a slip) isn't sent.
    inline int minutesFor (double seconds)
    {
        if (! (seconds >= 10.0))
            return 0;
        return jlimit (1, 1440, roundToInt (seconds / 60.0));
    }

    inline String newRef() { return "toma-" + Uuid().toDashedString(); }

    // The local date (Tijuana for Hector), as Vital wants it.
    inline String dateOf (Time t) { return t.formatted ("%Y-%m-%d"); }

    inline var notice (const String& ref, int minutes, const String& song, const String& date)
    {
        DynamicObject::Ptr o = new DynamicObject();
        o->setProperty ("ref", ref);
        o->setProperty ("minutos", minutes);
        if (song.trim().isNotEmpty())
            o->setProperty ("cancion", song.trim().substring (0, 200));
        o->setProperty ("fecha", date);
        return var (o.get());
    }

    // Worth another try later: no connection, the route isn't deployed yet, or the cloud had a bad moment.
    // A 400/401/422 won't change by itself, so that notice is dropped.
    inline bool keepForRetry (int status) { return status == 0 || status == 404 || status == 408 || status == 429 || status >= 500; }

    inline File pendingFile() { return File::getSpecialLocation (File::userApplicationDataDirectory).getChildFile ("Velody/vital-pendientes.json"); }

    inline CriticalSection& lock()
    {
        static CriticalSection l;
        return l;
    }

    inline Array<var> loadPending (const File& f)
    {
        Array<var> out;
        const auto parsed = JSON::parse (f); // kept alive: getArray() points into it
        if (auto* a = parsed.getArray())
            for (auto& n : *a)
                if (n["ref"].isString())
                    out.add (n);
        return out;
    }

    inline void savePending (const File& f, const Array<var>& pending)
    {
        if (pending.isEmpty())
        {
            f.deleteFile();
            return;
        }
        f.getParentDirectory().createDirectory();
        f.replaceWithText (JSON::toString (var (pending), true));
    }

    // Adds `n` (if any) to the pending ones and sends them all, oldest first. `post` returns the HTTP
    // status (0 = no connection). What fails and is worth retrying stays in the file.
    inline void flush (const File& f, const var& n, const std::function<int (const var&)>& post)
    {
        const ScopedLock sl (lock());
        auto pending = loadPending (f);
        if (n.isObject())
            pending.add (n);
        while (pending.size() > maxPending)
            pending.remove (0);

        Array<var> keep;
        bool offline = false;
        for (auto& p : pending)
        {
            if (offline) // no connection: don't knock again for each one
            {
                keep.add (p);
                continue;
            }
            const int status = post (p);
            if (status >= 200 && status < 300)
                continue;
            if (keepForRetry (status))
                keep.add (p);
            offline = status == 0;
        }
        savePending (f, keep);
    }

    // POST /v1/vital with the cloud settings; the status, never an exception.
    inline int postToCloud (const Cloud::Settings& s, const var& n)
    {
        try
        {
            Cloud::Client (s.url, s.token, 10000, 1).api ("POST", "/vital", n);
            return 200;
        }
        catch (const Cloud::Error& e) { return e.status; }
        catch (...) { return 0; }
    }

    // From the app: off the message thread, fire and forget. Without the cloud on, nothing is sent
    // or kept (Vital only hears of takes while the cloud is on).
    inline void sendAsync (const var& n = {}, const File& f = pendingFile())
    {
        const auto s = Cloud::Settings::load();
        if (! s.active())
            return;
        std::thread ([s, n, f]
        {
            flush (f, n, [&s] (const var& p) { return postToCloud (s, p); });
        }).detach();
    }
}
