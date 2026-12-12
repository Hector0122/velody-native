#pragma once
#include <JuceHeader.h>
#include "CloudUi.h"
#include "SongMatch.h"

// «Buscar canción» (Ctrl+F): the library in one window. Each song as «title / artist» with where it is;
// type to filter (accents, case and a typo don't matter; best matches first), Todas / En esta laptop /
// Solo en la nube, Enter or double-click opens (a cloud-only song downloads first). Several can be
// picked (Ctrl/Shift+click) to download together, and «Nombre y artista…» renames songs or files several
// under one artist. Esc closes.
namespace SongSearch
{
    // Best match first, then like a record shelf. Searches the shown names and the folder name.
    inline std::vector<Cloud::Entry> filter (const std::vector<Cloud::Entry>& songs, const String& query)
    {
        std::vector<std::pair<int, size_t>> hits;
        std::vector<String> keys (songs.size());
        for (size_t i = 0; i < songs.size(); ++i)
        {
            const auto d = CloudUi::songDisplay (songs[i]);
            if (const int s = score (d.artist + " " + d.title + " " + songs[i].name, query); s > 0)
            {
                hits.push_back ({ s, i });
                keys[i] = CloudUi::shelfKey (songs[i]);
            }
        }
        std::stable_sort (hits.begin(), hits.end(), [&] (auto& a, auto& b)
        {
            return a.first != b.first ? a.first > b.first : keys[a.second].compareNatural (keys[b.second]) < 0;
        });
        std::vector<Cloud::Entry> out;
        for (auto& h : hits)
            out.push_back (songs[h.second]);
        return out;
    }

    enum class Show { all, here, cloud };

    inline bool shows (Show s, const Cloud::Entry& e)
    {
        return s == Show::all || (s == Show::cloud) == (e.state == Cloud::State::cloud);
    }

    inline String songsText (int n) { return n == 1 ? String (u8"1 canción") : String (n) + String (u8" canciones"); }

    // «Nombre y artista…»: one song gets artist + title; several get just the artist. The artist box
    // offers the library's artists (or type a new one).
    class EditNames : public Component
    {
    public:
        using Save = std::function<void (std::optional<String> artist, std::optional<String> title)>;

        EditNames (const std::vector<Cloud::Entry>& songs, const StringArray& knownArtists, Save saved, std::function<void()> cancel)
            : several (songs.size() > 1), onSave (std::move (saved)), onCancel (std::move (cancel))
        {
            heading.setText (several ? String (u8"Artista para ") + songsText ((int) songs.size())
                                     : String (u8"Nombre y artista"), dontSendNotification);
            heading.setFont (FontOptions (16.0f, Font::bold));
            artistLabel.setText ("Artista", dontSendNotification);
            titleLabel.setText (String (u8"Título"), dontSendNotification);
            artist.setEditableText (true);
            artist.addItemList (knownArtists, 1);
            artist.setTextWhenNothingSelected (String (u8"Escribe o elige un artista"));
            const auto d = CloudUi::songDisplay (songs.front());
            artist.setText (several ? String() : d.artist, dontSendNotification);
            title.setText (d.title, false);
            note.setText (several ? String (u8"Se cambia solo el artista; cada canción conserva su título.")
                                  : String (u8"Cambia cómo se ve en Velody, aquí y en tus otras compus (va con la nube). La carpeta no se renombra."), dontSendNotification);
            note.setColour (Label::textColourId, Colours::grey);
            saveButton.onClick = [this] { commit(); };
            saveButton.setColour (TextButton::buttonColourId, Colour (0xff3b82f6));
            cancelButton.onClick = [this] { if (onCancel) onCancel(); };
            title.onReturnKey = [this] { commit(); };
            for (auto* c : std::initializer_list<Component*> { &heading, &artistLabel, &artist, &note, &saveButton, &cancelButton })
                addAndMakeVisible (c);
            addChildComponent (titleLabel);
            addChildComponent (title);
            titleLabel.setVisible (! several);
            title.setVisible (! several);
        }

        void paint (Graphics& g) override
        {
            g.fillAll (Colours::black.withAlpha (0.55f));
            g.setColour (getLookAndFeel().findColour (ResizableWindow::backgroundColourId).brighter (0.08f));
            g.fillRoundedRectangle (box().toFloat(), 8.0f);
        }

        void resized() override
        {
            auto r = box().reduced (16);
            heading.setBounds (r.removeFromTop (26));
            r.removeFromTop (8);
            artistLabel.setBounds (r.removeFromTop (20));
            artist.setBounds (r.removeFromTop (30));
            if (! several)
            {
                r.removeFromTop (8);
                titleLabel.setBounds (r.removeFromTop (20));
                title.setBounds (r.removeFromTop (30));
            }
            r.removeFromTop (6);
            note.setBounds (r.removeFromTop (36));
            auto buttons = r.removeFromBottom (32);
            saveButton.setBounds (buttons.removeFromRight (110));
            buttons.removeFromRight (8);
            cancelButton.setBounds (buttons.removeFromRight (100));
        }

        void commit()
        {
            if (! onSave)
                return;
            if (several)
                onSave (artist.getText().trim(), std::nullopt);
            else
                onSave (artist.getText().trim(), title.getText().trim());
        }

        const bool several;
        ComboBox artist;
        TextEditor title;
        TextButton saveButton { "Guardar" }, cancelButton { "Cancelar" };

    private:
        Save onSave;
        std::function<void()> onCancel;
        Label heading, artistLabel, titleLabel, note;

        Rectangle<int> box() const { return getLocalBounds().withSizeKeepingCentre (jmin (420, getWidth() - 24), several ? 230 : 290); }
    };

    class Panel : public Component, private ListBoxModel, private TextEditor::Listener, private KeyListener
    {
    public:
        using Many = std::function<void (const std::vector<Cloud::Entry>&)>;
        using Rename = std::function<void (const std::vector<Cloud::Entry>&, std::optional<String> artist, std::optional<String> title)>;

        Panel (std::function<void (const Cloud::Entry&)> choose, Many download = {}, Rename rename = {})
            : onChoose (std::move (choose)), onDownload (std::move (download)), onRename (std::move (rename))
        {
            query.setTextToShowWhenEmpty (String (u8"Busca por canción o artista (ej. caifanes, soda temblor)"), Colours::grey);
            query.addListener (this);
            query.addKeyListener (this);
            addAndMakeVisible (query);

            int i = 0;
            for (auto* t : { &allTab, &hereTab, &cloudTab })
            {
                t->setClickingTogglesState (true);
                t->setRadioGroupId (1);
                t->setColour (TextButton::buttonOnColourId, Colour (0xff3b82f6).withAlpha (0.35f));
                const auto which = (Show) i++;
                t->onClick = [this, t, which] { if (t->getToggleState()) setShow (which); };
                addChildComponent (t);
            }
            allTab.setToggleState (true, dontSendNotification);

            list.setModel (this);
            list.setRowHeight (50);
            list.setMultipleSelectionEnabled (true);
            addAndMakeVisible (list);
            count.setJustificationType (Justification::centredRight);
            count.setColour (Label::textColourId, Colours::grey.brighter (0.2f));
            addAndMakeVisible (count);

            downloadButton.setColour (TextButton::buttonColourId, Colour (0xff3b82f6));
            downloadButton.onClick = [this] { downloadShown(); };
            editButton.onClick = [this] { showEditor(); };
            openButton.onClick = [this] { chooseSelected(); };
            addChildComponent (downloadButton);
            addChildComponent (editButton);
            addAndMakeVisible (openButton);

            hint.setText (String (u8"Enter abre  ·  Ctrl+clic o Shift+clic elige varias  ·  clic derecho: nombre y artista  ·  Esc cierra"),
                          dontSendNotification);
            hint.setColour (Label::textColourId, Colours::grey);
            hint.setFont (FontOptions (12.0f));
            addAndMakeVisible (hint);
            setSize (620, 660);
        }

        ~Panel() override { query.removeKeyListener (this); }

        void paint (Graphics& g) override { g.fillAll (getLookAndFeel().findColour (ResizableWindow::backgroundColourId)); }

        // The library (local songs at once; the cloud's list replaces it when it arrives).
        void setSongs (std::vector<Cloud::Entry> s)
        {
            songs = std::move (s);
            const bool anyCloud = std::any_of (songs.begin(), songs.end(), [] (auto& e) { return e.state != Cloud::State::local; });
            const int inCloud = (int) std::count_if (songs.begin(), songs.end(), [] (auto& e) { return e.state == Cloud::State::cloud; });
            allTab.setButtonText ("Todas  " + String ((int) songs.size()));
            hereTab.setButtonText ("En esta laptop  " + String ((int) songs.size() - inCloud));
            cloudTab.setButtonText ("Solo en la nube  " + String (inCloud));
            for (auto* t : { &allTab, &hereTab, &cloudTab })
                t->setVisible (anyCloud);
            badgeLocal = anyCloud;
            refilter();
            resized();
        }

        // While the cloud is busy (a download, saving names): no new cloud actions, and it says so.
        void setBusy (bool b)
        {
            busy = b;
            updateButtons();
        }

        void setShow (Show s)
        {
            show = s;
            (s == Show::all ? allTab : s == Show::here ? hereTab : cloudTab).setToggleState (true, dontSendNotification);
            refilter();
        }

        void visibilityChanged() override
        {
            if (isShowing())
                query.grabKeyboardFocus();
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (12);
            query.setBounds (r.removeFromTop (34));
            r.removeFromTop (8);
            auto tabs = r.removeFromTop (28);
            if (allTab.isVisible())
                for (auto* t : { &allTab, &hereTab, &cloudTab })
                {
                    t->setBounds (tabs.removeFromLeft (t->getBestWidthForHeight (28) + 18));
                    tabs.removeFromLeft (6);
                }
            count.setBounds (tabs);
            hint.setBounds (r.removeFromBottom (20));
            r.removeFromBottom (6);
            auto bar = r.removeFromBottom (32);
            openButton.setBounds (bar.removeFromRight (jmax (80, openButton.getBestWidthForHeight (32) + 20)));
            for (auto* b : { &editButton, &downloadButton })
                if (b->isVisible())
                {
                    bar.removeFromRight (8);
                    b->setBounds (bar.removeFromRight (b->getBestWidthForHeight (32) + 24));
                }
            r.removeFromBottom (8);
            list.setBounds (r.withTrimmedTop (8));
            if (editor)
                editor->setBounds (getLocalBounds());
        }

        std::vector<Cloud::Entry> selected() const
        {
            std::vector<Cloud::Entry> out;
            for (int row = 0; row < (int) shown.size(); ++row)
                if (list.isRowSelected (row))
                    out.push_back (shown[(size_t) row]);
            return out;
        }

        // What «Descargar» gets: the cloud-only songs among the picked ones (several picked), else all shown.
        std::vector<Cloud::Entry> toDownload() const
        {
            const auto pool = list.getNumSelectedRows() > 1 ? selected() : shown;
            std::vector<Cloud::Entry> out;
            for (auto& e : pool)
                if (e.state == Cloud::State::cloud)
                    out.push_back (e);
            return out;
        }

        void downloadShown()
        {
            const auto songsToGet = toDownload();
            if (! songsToGet.empty() && onDownload && ! busy)
                onDownload (songsToGet);
        }

        // Opens the selected result (Enter, double-click).
        void chooseSelected()
        {
            const int row = list.getSelectedRow();
            if (row >= 0 && row < (int) shown.size() && onChoose)
                onChoose (shown[(size_t) row]);
        }

        void showEditor()
        {
            auto picked = selected();
            if (picked.empty() || ! onRename || busy)
                return;
            editor = std::make_unique<EditNames> (picked, CloudUi::artists (songs),
                [this, picked] (std::optional<String> artist, std::optional<String> title)
                {
                    onRename (picked, artist, title);
                    closeEditor();
                },
                [this] { closeEditor(); });
            addAndMakeVisible (*editor);
            editor->setBounds (getLocalBounds());
            editor->artist.grabKeyboardFocus();
        }

        void closeEditor()
        {
            // Called from the editor's own button: delete it once that click is over.
            MessageManager::callAsync ([sp = SafePointer<Panel> (this), closing = editor.get()]
                                       { if (sp != nullptr && sp->editor.get() == closing) sp->editor.reset(); });
            if (editor)
                editor->setVisible (false);
            query.grabKeyboardFocus();
        }

        // ↑/↓ in the search box move through the results.
        bool navigate (const KeyPress& k)
        {
            const int row = list.getSelectedRow();
            if (k == KeyPress::downKey) { list.selectRow (jmin (row + 1, (int) shown.size() - 1)); return true; }
            if (k == KeyPress::upKey)   { list.selectRow (jmax (row - 1, 0)); return true; }
            return false;
        }

        TextEditor query;
        TextButton allTab, hereTab, cloudTab;
        ListBox list;
        Label count, hint;
        TextButton downloadButton, editButton { String (u8"Nombre y artista…") }, openButton { "Abrir" };
        std::unique_ptr<EditNames> editor;
        std::vector<Cloud::Entry> shown;

    private:
        std::vector<Cloud::Entry> songs;
        std::function<void (const Cloud::Entry&)> onChoose;
        Many onDownload;
        Rename onRename;
        Show show = Show::all;
        bool busy = false, badgeLocal = false;

        void refilter()
        {
            shown.clear();
            for (auto& e : filter (songs, query.getText()))
                if (shows (show, e))
                    shown.push_back (e);
            list.updateContent();
            list.selectRow (shown.empty() ? -1 : 0);
            list.repaint();
            updateButtons();
        }

        void updateButtons()
        {
            const int inCloud = (int) std::count_if (shown.begin(), shown.end(), [] (auto& e) { return e.state == Cloud::State::cloud; });
            count.setText (busy ? String (u8"Sincronizando con la nube…")
                                : songsText ((int) shown.size()) + (inCloud > 0 ? String (u8" · ") + String (inCloud) + String (u8" en la nube") : String()),
                           dontSendNotification);

            const int nDown = (int) toDownload().size();
            const int picked = list.getNumSelectedRows();
            downloadButton.setButtonText (picked > 1 ? "Descargar " + String (nDown) + (nDown == 1 ? " seleccionada" : " seleccionadas")
                                          : nDown == 1 ? String ("Descargar la de la nube")
                                                       : "Descargar las " + String (nDown) + " de la nube");
            downloadButton.setVisible (onDownload != nullptr && nDown > 0);
            downloadButton.setEnabled (! busy);
            editButton.setButtonText (picked > 1 ? String (u8"Asignar artista…") : String (u8"Nombre y artista…"));
            editButton.setVisible (onRename != nullptr && picked > 0);
            editButton.setEnabled (! busy);

            const auto one = picked == 1 ? list.getSelectedRow() : -1;
            const bool cloudOne = one >= 0 && one < (int) shown.size() && shown[(size_t) one].state == Cloud::State::cloud;
            openButton.setButtonText (cloudOne ? String ("Descargar y abrir") : String ("Abrir"));
            openButton.setEnabled (one >= 0 && ! (cloudOne && busy));
            resized();
        }

        void textEditorTextChanged (TextEditor&) override { refilter(); }
        void textEditorReturnKeyPressed (TextEditor&) override { chooseSelected(); }
        void textEditorEscapeKeyPressed (TextEditor&) override
        {
            if (auto* w = findParentComponentOfClass<DialogWindow>())
                w->exitModalState (0);
        }

        bool keyPressed (const KeyPress& k, Component*) override { return navigate (k); }

        int getNumRows() override { return (int) shown.size(); }

        void selectedRowsChanged (int) override { updateButtons(); }

        void paintListBoxItem (int row, Graphics& g, int w, int h, bool selected) override
        {
            if (row < 0 || row >= (int) shown.size())
                return;
            const auto& e = shown[(size_t) row];
            const auto d = CloudUi::songDisplay (e);
            if (selected)
                g.fillAll (Colour (0xff3b82f6).withAlpha (0.3f));
            g.setColour (Colours::white.withAlpha (0.05f));
            g.fillRect (0, h - 1, w, 1);

            String badge;
            Colour badgeColour = Colours::grey;
            if (e.state == Cloud::State::cloud)
            {
                badge = String (u8"☁  en la nube") + (e.sizeBytes > 0 ? String (u8" · ") + CloudUi::formatBytes (e.sizeBytes) : String());
                badgeColour = Colour (0xff7fb0ff);
            }
            else if (e.state == Cloud::State::synced)
            {
                badge = String (u8"✓  aquí y en la nube");
                badgeColour = Colour (0xff4ade80);
            }
            else if (badgeLocal)
                badge = String (u8"solo aquí");

            const Font font { FontOptions (12.5f) };
            const int badgeW = badge.isEmpty() ? 0 : GlyphArrangement::getStringWidthInt (font, badge) + 16;
            g.setFont (font);
            g.setColour (badgeColour);
            g.drawText (badge, w - badgeW - 4, 0, badgeW, h, Justification::centredRight, false);

            const int textW = w - badgeW - 24;
            g.setColour (getLookAndFeel().findColour (Label::textColourId));
            g.setFont (FontOptions (15.0f, Font::bold));
            g.drawText (d.title, 12, 6, textW, h / 2 - 4, Justification::bottomLeft, true);
            g.setColour (Colours::grey.brighter (0.2f));
            g.setFont (FontOptions (12.5f));
            g.drawText (d.artist.isNotEmpty() ? d.artist : String ("Sin artista"), 12, h / 2 + 2, textW, h / 2 - 8, Justification::topLeft, true);
        }

        void listBoxItemClicked (int row, const MouseEvent& m) override
        {
            if (! m.mods.isPopupMenu())
                return;
            if (! list.isRowSelected (row))
                list.selectRow (row);
            showEditor();
        }

        void listBoxItemDoubleClicked (int row, const MouseEvent&) override
        {
            list.selectRow (row);
            chooseSelected();
        }

        void returnKeyPressed (int) override { chooseSelected(); }
    };
}
