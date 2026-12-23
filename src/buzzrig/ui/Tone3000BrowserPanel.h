#pragma once

#include <juce_gui_extra/juce_gui_extra.h>

#include "../BuzzRigProcessor.h"
#include "BuzzRigLookAndFeel.h"

namespace buzzrig {

/**
 * In-Plugin TONE3000 Cloud Browser & Account Manager!
 *
 * Lets the user:
 *  - Connect / Disconnect TONE3000 (1-click OAuth 2.0 PKCE via system browser)
 *  - Open TONE3000's official visual Select Tone picker (with audio previews!) for Amps or Cabs
 *  - Search & filter TONE3000 directly inside the plugin (Trending, Search, Favorites, My Tones, Downloaded)
 *  - Inspect a tone's NAM models / IR files and load any of them straight into CLEAN / RUST / HOT or CAB A / CAB B
 *  - Load local .nam or .wav IR files directly from disk
 */
class Tone3000BrowserPanel : public juce::Component,
                             public juce::ChangeListener {
public:
    explicit Tone3000BrowserPanel(BuzzRigProcessor& processor);
    ~Tone3000BrowserPanel() override;

    void paint(juce::Graphics& g) override;
    void resized() override;
    void changeListenerCallback(juce::ChangeBroadcaster* source) override;

    // Trigger TONE3000 native web Select Tone flow for a specific Amp or Cab slot
    void openWebPickerForSlot(int targetSlot, bool isCab);
    // Open native file chooser to load local .nam or .wav IR
    void openLocalFileForSlot(int targetSlot, bool isCab);
    // Focus search for Amps or Cabs
    void focusFilter(const juce::String& gearFilter);

private:
    enum class FeedTab { Trending, Search, Favorites, MyTones, Downloaded };

    class ToneListModel : public juce::ListBoxModel {
    public:
        explicit ToneListModel(Tone3000BrowserPanel& o) : owner_(o) {}
        int getNumRows() override { return owner_.tones_.size(); }
        void paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool selected) override;
        void selectedRowsChanged(int lastRowSelected) override;
    private:
        Tone3000BrowserPanel& owner_;
    };

    class ModelListModel : public juce::ListBoxModel {
    public:
        explicit ModelListModel(Tone3000BrowserPanel& o) : owner_(o) {}
        int getNumRows() override { return owner_.models_.size(); }
        void paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool selected) override;
        void listBoxItemDoubleClicked(int row, const juce::MouseEvent&) override;
    private:
        Tone3000BrowserPanel& owner_;
    };

    void updateAuthUI();
    void refreshCurrentFeed();
    void selectToneRow(int row);
    void loadSelectedModelInto(int slotIndex, bool isCab);
    void setStatus(const juce::String& text, bool isError = false);

    BuzzRigProcessor& processor_;
    std::unique_ptr<juce::FileChooser> fileChooser_;

    // Auth / Top strip
    juce::TextButton connectBtn_{"CONNECT TONE3000"};
    juce::TextButton webPickAmpBtn_{"WEB PICK AMP"};
    juce::TextButton webPickCabBtn_{"WEB PICK CAB IR"};
    juce::TextButton localNamBtn_{"LOCAL .NAM"};
    juce::TextButton localIrBtn_{"LOCAL .WAV IR"};
    juce::Label authStatusLabel_;

    // Feed tabs + search controls
    FeedTab currentTab_ = FeedTab::Trending;
    juce::TextButton tabTrending_{"TRENDING"};
    juce::TextButton tabSearch_{"SEARCH"};
    juce::TextButton tabFavs_{"FAVORITES"};
    juce::TextButton tabCreated_{"MY TONES"};
    juce::TextButton tabDownloaded_{"DOWNLOADED"};

    juce::TextEditor searchBox_;
    juce::ComboBox gearFilterBox_;
    juce::ComboBox sortBox_;
    juce::TextButton searchGoBtn_{"SEARCH"};

    // Lists
    juce::Array<t3k::Tone> tones_;
    juce::Array<t3k::Model> models_;
    int selectedToneIdx_ = -1;

    ToneListModel toneListModel_;
    ModelListModel modelListModel_;
    juce::ListBox toneList_;
    juce::ListBox modelList_;

    // Load target buttons (right pane bottom)
    juce::TextButton loadCleanBtn_{"-> CLEAN"};
    juce::TextButton loadRustBtn_{"-> RHYTHM"};
    juce::TextButton loadHotBtn_{"-> LEAD"};
    juce::TextButton loadBuzzBtn_{"-> BUZZ"};
    juce::TextButton loadCabABtn_{"LOAD -> CAB A"};
    juce::TextButton loadCabBBtn_{"LOAD -> CAB B"};
    juce::TextButton favToggleBtn_{"FAVORITE"};

    // Status line
    juce::Label statusLabel_;
    bool statusIsError_ = false;
    juce::String connectedUserName_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(Tone3000BrowserPanel)
};

} // namespace buzzrig
