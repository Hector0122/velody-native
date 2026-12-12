#include <JuceHeader.h>
#include "../Source/SongSearch.h"

// Song search: YouTube names shown clean as «artist / title», the user's own names winning; the search
// forgives accents, case, punctuation and one typo, best match first. The window: filters as you type,
// Todas / En esta laptop / Solo en la nube, Enter opens, «Descargar» gets the cloud-only ones (the picked
// ones when several are picked), «Nombre y artista…» renames one or files several under an artist.
// The Canciones menu groups an artist's songs.
struct SongSearchTests : UnitTest
{
    SongSearchTests() : UnitTest ("Song search") {}

    static std::optional<PopupMenu::Item> item (const PopupMenu& m, const String& prefix)
    {
        for (PopupMenu::MenuItemIterator it (m, true); it.next();)
            if (it.getItem().text.startsWith (prefix))
                return it.getItem();
        return {};
    }

    static Cloud::Entry song (const String& name, Cloud::State state = Cloud::State::local, int64 size = 0)
    {
        static int n = 0;
        const auto id = String::formatted ("%08d-1111-4111-8111-111111111111", ++n);
        if (state == Cloud::State::cloud)
            return { name, state, id, std::nullopt, size };
        return { name, state, state == Cloud::State::synced ? id : String(), Library::Song { name, {}, {} }, 0 };
    }

    void expectDisplay (const String& name, const String& artist, const String& title)
    {
        const auto d = SongSearch::display (name);
        expectEquals (d.artist, artist, name);
        expectEquals (d.title, title, name);
    }

    void runTest() override
    {
        using namespace SongSearch;

        beginTest ("names: YouTube's noise goes, artist and title split");
        expectDisplay ("Caifanes - Afuera", "Caifanes", "Afuera");
        expectDisplay ("Fleetwood Mac - Go Your Own Way (Official Audio)", "Fleetwood Mac", "Go Your Own Way");
        expectDisplay (String (u8"DLD -  Arsénico ｜｜ LETRA ｜｜ Una canción perfecta para tu ex 👀"), "DLD", String (u8"Arsénico"));
        expectDisplay ("Café tacvba-Ingrata (letra)", "Café tacvba", "Ingrata");
        expectDisplay ("Simple Minds - Don't You (Forget About Me) (Lyrics)", "Simple Minds", "Don't You (Forget About Me)");
        expectDisplay ("Soda Stereo - Cuando Pase el Temblor (Official Video)", "Soda Stereo", "Cuando Pase el Temblor");
        expectDisplay (String (u8"Mi Vida— DLD 「Letra」"), "Mi Vida", "DLD");
        expectDisplay ("Soda Stereo [Versión inedita audio sin retocar] MTV Unplugged - HQ - Entre Canibales",
                       "Soda Stereo MTV Unplugged", "Entre Canibales");
        expectDisplay ("Leo Dan - Te He Prometido (Official Audio)", "Leo Dan", "Te He Prometido");
        expectDisplay ("Copper Jaguar", "", "Copper Jaguar");
        expectDisplay ("Jay-Z - 99 Problems", "Jay-Z", "99 Problems"); // a spaced dash wins over the one in the name
        expectDisplay ("(Official Video)", "", "(Official Video)");   // nothing left: the name as it is

        beginTest ("search: accents, case, punctuation don't matter; every word, in any order");
        expectEquals (fold (String (u8"Canción Ñandú ÁRBOL")), String ("cancion nandu arbol"));
        expect (matches (String (u8"Caifanes - Afuera"), "afuera caifanes"));
        expect (matches (String (u8"Café Tacvba - Eres"), "cafe"));
        expect (matches (String (u8"Maná - Rayando el sol"), String (u8"MANÁ sol")));
        expect (matches ("Café tacvba-Ingrata", "tacvba ingrata"));
        expect (! matches ("Caifanes - Afuera", "caifanes viento"));
        expect (matches ("Lo que sea", "   "));

        beginTest ("search: one typo is forgiven (4+ letters), more isn't; whole words score highest");
        expect (matches ("Caifanes - Afuera", "cafianes"));      // two letters swapped
        expect (matches ("Soda Stereo - Cuando Pase el Temblor", "soda temblr")); // one missing
        expect (matches ("Caifanes - Viento", "vientoo"));        // one extra
        expect (! matches ("Caifanes - Viento", "vitno"));        // two off
        expect (! matches ("Muse - Hysteria", "mse"));            // 3 letters: too short to guess a typo
        expect (matches ("Muse - Hysteria", "mose"));             // 4 is enough
        expect (score ("Caifanes - Afuera", "afuera") > score ("Caifanes - Afueras", "afuera"));
        expect (score ("Caifanes - Afueras", "afuera") > score ("Caifanes - La afuera", "fuera"));
        expect (score ("Caifanes - Afuera", "afuerra") > 0);
        expect (score ("Caifanes - Afuera", "afuerra") < score ("Caifanes - Afuera", "afuer"));

        beginTest ("filter: best match first, then by artist and title");
        std::vector<Cloud::Entry> songs {
            song ("Soda Stereo - Persiana Americana", Cloud::State::synced),
            song ("Caifanes - Viento", Cloud::State::cloud, 24 * 1024 * 1024),
            song ("Caifanes - Afuera", Cloud::State::synced),
            song ("Fobia - Veneno vil"),
            song ("Caifanes - La Negra Tomasa", Cloud::State::cloud, 2048),
        };
        auto names = [] (const std::vector<Cloud::Entry>& v) { StringArray s; for (auto& e : v) s.add (e.name); return s.joinIntoString ("|"); };
        expectEquals (names (filter (songs, "")),
                      String ("Caifanes - Afuera|Caifanes - La Negra Tomasa|Caifanes - Viento|Fobia - Veneno vil|Soda Stereo - Persiana Americana"));
        expectEquals (names (filter (songs, "caifanes")), String ("Caifanes - Afuera|Caifanes - La Negra Tomasa|Caifanes - Viento"));
        expectEquals (names (filter (songs, "vi")), String ("Caifanes - Viento|Fobia - Veneno vil")); // same score: shelf order
        expectEquals (names (filter (songs, "vil")), String ("Fobia - Veneno vil")); // 3 letters: no typo guessing
        expectEquals (filter (songs, "tomasa").size(), (size_t) 1);

        beginTest ("the user's names win over the folder name, in what's shown, searched and sorted");
        auto mil = song ("Mil Horas - Enanitos Verdes");
        expectEquals (CloudUi::songDisplay (mil).artist, String ("Mil Horas"));
        mil.artist = "Enanitos Verdes";
        mil.title = "Mil Horas";
        expectEquals (CloudUi::cleanName (mil), String ("Enanitos Verdes - Mil Horas"));
        auto onlyArtist = song ("Copper Jaguar");
        onlyArtist.artist = "Los Jaguares";
        expectEquals (CloudUi::cleanName (onlyArtist), String ("Los Jaguares - Copper Jaguar"));
        std::vector<Cloud::Entry> renamed { mil, song ("Enanitos Verdes - Cordillera"), onlyArtist };
        expectEquals (names (filter (renamed, "enanitos")), String ("Enanitos Verdes - Cordillera|Mil Horas - Enanitos Verdes"));
        expectEquals (CloudUi::artists (renamed).joinIntoString ("|"), String ("Enanitos Verdes|Los Jaguares"));

        beginTest ("the window: typing filters, the count follows, ↑/↓ move, Enter opens the selected song");
        std::vector<Cloud::Entry> chosen, downloaded;
        struct Renamed { std::vector<Cloud::Entry> songs; std::optional<String> artist, title; };
        std::vector<Renamed> renames;
        Panel panel ([&] (const Cloud::Entry& e) { chosen.push_back (e); },
                     [&] (const std::vector<Cloud::Entry>& s) { downloaded = s; },
                     [&] (const std::vector<Cloud::Entry>& s, std::optional<String> a, std::optional<String> t) { renames.push_back ({ s, a, t }); });
        panel.setSongs (songs);
        // Like typing: TextEditor tells its listeners asynchronously.
        auto type = [&] (const String& t) { panel.query.setText (t, true); MessageManager::getInstance()->runDispatchLoopUntil (50); };
        // Button::triggerClick() clicks on the next message loop turn.
        auto press = [] (Button& b) { b.triggerClick(); MessageManager::getInstance()->runDispatchLoopUntil (50); };
        expectEquals ((int) panel.shown.size(), 5);
        expectEquals (panel.count.getText(), String (u8"5 canciones · 2 en la nube"));
        expect (panel.allTab.isVisible() && panel.cloudTab.getButtonText() == "Solo en la nube  2");

        type ("caifanes");
        expectEquals ((int) panel.shown.size(), 3);
        expectEquals (panel.list.getSelectedRow(), 0);
        expect (panel.navigate (KeyPress (KeyPress::downKey)));
        expectEquals (panel.list.getSelectedRow(), 1);
        panel.navigate (KeyPress (KeyPress::downKey));
        panel.navigate (KeyPress (KeyPress::downKey)); // already the last one
        expectEquals (panel.list.getSelectedRow(), 2);
        panel.navigate (KeyPress (KeyPress::upKey));
        expectEquals (panel.list.getSelectedRow(), 1);

        type ("tomasa");
        expectEquals (panel.count.getText(), String (u8"1 canción · 1 en la nube"));
        expectEquals (panel.openButton.getButtonText(), String ("Descargar y abrir"));
        panel.chooseSelected();
        expect (chosen.size() == 1 && chosen[0].state == Cloud::State::cloud && chosen[0].name.contains ("Tomasa"));

        type ("nada que coincida");
        expect (panel.shown.empty() && panel.list.getSelectedRow() < 0);
        panel.chooseSelected(); // nothing selected: nothing happens
        expectEquals ((int) chosen.size(), 1);

        beginTest ("the window: Todas / En esta laptop / Solo en la nube");
        type ("");
        press (panel.cloudTab);
        expectEquals ((int) panel.shown.size(), 2);
        press (panel.hereTab);
        expectEquals ((int) panel.shown.size(), 3);
        expect (std::none_of (panel.shown.begin(), panel.shown.end(), [] (auto& e) { return e.state == Cloud::State::cloud; }));
        press (panel.allTab);
        expectEquals ((int) panel.shown.size(), 5);

        beginTest ("the window: Descargar gets every cloud-only song shown, or just the picked ones");
        expect (panel.downloadButton.isVisible());
        expectEquals (panel.downloadButton.getButtonText(), String ("Descargar las 2 de la nube"));
        press (panel.downloadButton);
        expectEquals (names (downloaded), String ("Caifanes - La Negra Tomasa|Caifanes - Viento"));

        panel.list.selectRow (0);                 // Afuera (synced)
        panel.list.selectRow (2, false, false);   // + Viento (cloud)
        expectEquals (panel.downloadButton.getButtonText(), String ("Descargar 1 seleccionada"));
        press (panel.downloadButton);
        expectEquals (names (downloaded), String ("Caifanes - Viento"));

        panel.setBusy (true); // a transfer running: no second one
        downloaded.clear();
        press (panel.downloadButton);
        expect (downloaded.empty() && ! panel.downloadButton.isEnabled());
        expectEquals (panel.count.getText(), String (u8"Sincronizando con la nube…"));
        panel.setBusy (false);

        press (panel.hereTab); // nothing in the cloud shown: no button
        expect (! panel.downloadButton.isVisible());
        press (panel.allTab);

        beginTest ("the window: Nombre y artista… for one song, Asignar artista… for several");
        type ("persiana");
        expectEquals (panel.editButton.getButtonText(), String (u8"Nombre y artista…"));
        press (panel.editButton);
        expect (panel.editor != nullptr && ! panel.editor->several && panel.editor->title.isVisible());
        expectEquals (panel.editor->artist.getText(), String ("Soda Stereo"));
        expectEquals (panel.editor->title.getText(), String ("Persiana Americana"));
        expect (panel.editor->artist.getNumItems() == 3); // the library's artists to pick from
        panel.editor->title.setText ("Persiana Americana (en vivo)", false);
        press (panel.editor->saveButton);
        expect (panel.editor == nullptr);
        expect (renames.size() == 1 && renames[0].songs.size() == 1 && renames[0].songs[0].name == "Soda Stereo - Persiana Americana");
        expect (renames[0].artist == String ("Soda Stereo") && renames[0].title == String ("Persiana Americana (en vivo)"));

        type ("");
        panel.list.selectRow (3);               // Fobia
        panel.list.selectRow (4, false, false); // + Soda
        expectEquals (panel.editButton.getButtonText(), String (u8"Asignar artista…"));
        press (panel.editButton);
        expect (panel.editor != nullptr && panel.editor->several && ! panel.editor->title.isVisible());
        panel.editor->artist.setText ("Rock en tu idioma", dontSendNotification);
        press (panel.editor->saveButton);
        expect (renames.size() == 2 && renames[1].songs.size() == 2);
        expect (renames[1].artist == String ("Rock en tu idioma") && ! renames[1].title.has_value());

        press (panel.editButton); // Cancelar: nothing saved
        press (panel.editor->cancelButton);
        expect (panel.editor == nullptr && renames.size() == 2);

        beginTest ("Canciones menu: Buscar first; an artist's songs grouped; download all the cloud-only ones");
        CloudUi::Listing l;
        l.enabled = true;
        l.songs = songs;
        std::vector<CloudUi::Action> fired;
        auto m = CloudUi::songsMenu (l, {}, false, false, File(), [&] (const CloudUi::Action& a) { fired.push_back (a); });
        PopupMenu::MenuItemIterator it (m, false);
        expect (it.next() && it.getItem().text.startsWith (String (u8"Buscar canción…")));
        item (m, String (u8"Buscar canción"))->action();
        expect (fired.size() == 1 && fired[0].kind == CloudUi::Action::search);

        auto caifanes = item (m, "Caifanes  (3)");
        expect (caifanes.has_value() && caifanes->subMenu != nullptr);
        expect (item (*caifanes->subMenu, String (u8"☁ Viento  (24 MB)")).has_value());
        expect (item (*caifanes->subMenu, String (u8"✓ Afuera")).has_value());
        expect (item (m, "Fobia - Veneno vil").has_value()); // alone: "artist - title" at the top level
        expect (item (m, String (u8"✓ Soda Stereo - Persiana Americana")).has_value());

        item (*caifanes->subMenu, String (u8"☁ Viento"))->action();
        expect (fired.back().kind == CloudUi::Action::download && fired.back().entry.name == "Caifanes - Viento");
        item (m, String (u8"Descargar las 2 canciones que solo están en la nube"))->action();
        expect (fired.back().kind == CloudUi::Action::downloadAll);
        expect (! item (CloudUi::songsMenu (l, {}, true, false, File(), {}), "Descargar las")->isEnabled); // busy
    }
};

static SongSearchTests songSearchTests;
