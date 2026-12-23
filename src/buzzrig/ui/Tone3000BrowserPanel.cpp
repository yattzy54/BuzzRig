#include "Tone3000BrowserPanel.h"
#include "TipTexts.h"

namespace buzzrig {

Tone3000BrowserPanel::Tone3000BrowserPanel(BuzzRigProcessor& p)
    : processor_(p),
      toneListModel_(*this),
      modelListModel_(*this) {
    processor_.getT3KClient().addChangeListener(this);

    auto styleBtn = [&](juce::TextButton& b, juce::Colour accent) {
        b.setColour(juce::TextButton::textColourOffId, palette::kTextPrimary);
        b.setColour(juce::TextButton::textColourOnId, palette::kTextPrimary);
        b.getProperties().set("accent", accent.toString());
        addAndMakeVisible(b);
    };

    styleBtn(connectBtn_, palette::kCyan);
    styleBtn(webPickAmpBtn_, palette::kCrimson);
    styleBtn(webPickCabBtn_, palette::kTeal);
    styleBtn(localNamBtn_, palette::kAmber);
    styleBtn(localIrBtn_, palette::kTeal);

    tips::fill(webPickCabBtn_, tips::forControl("t3kWebPickCab"));
    tips::fill(localIrBtn_, tips::forControl("t3kLocalIr"));
    tips::fill(loadCabABtn_, tips::forControl("t3kLoadCabA"));
    tips::fill(loadCabBBtn_, tips::forControl("t3kLoadCabB"));

    connectBtn_.onClick = [this] {
        auto& client = processor_.getT3KClient();
        if (client.isConnected()) {
            client.disconnect();
            connectedUserName_.clear();
            tones_.clear();
            models_.clear();
            toneList_.updateContent();
            modelList_.updateContent();
            setStatus("Disconnected from TONE3000.");
            updateAuthUI();
        } else {
            setStatus("Opening TONE3000 sign-in in your browser...");
            juce::Component::SafePointer<Tone3000BrowserPanel> safeThis(this);
            client.startAuthFlow(false, {}, {}, [safeThis](bool ok, int, const juce::String& msg) {
                if (!safeThis) return;
                safeThis->setStatus(msg, !ok);
                safeThis->updateAuthUI();
                if (ok) safeThis->refreshCurrentFeed();
            });
        }
    };

    webPickAmpBtn_.onClick = [this] {
        const int activeCh = std::clamp(
            static_cast<int>(std::lround(*processor_.getAPVTS().getRawParameterValue(param::kAmpChannel))), 0, 3);
        openWebPickerForSlot(activeCh, false);
    };
    webPickCabBtn_.onClick = [this] { openWebPickerForSlot(0, true); };

    localNamBtn_.onClick = [this] {
        const int activeCh = std::clamp(
            static_cast<int>(std::lround(*processor_.getAPVTS().getRawParameterValue(param::kAmpChannel))), 0, 3);
        openLocalFileForSlot(activeCh, false);
    };
    localIrBtn_.onClick = [this] { openLocalFileForSlot(0, true); };

    authStatusLabel_.setColour(juce::Label::textColourId, palette::kTextSecondary);
    authStatusLabel_.setFont(tokens::typography::monoFont(12.0f, true));
    addAndMakeVisible(authStatusLabel_);

    // Feed tabs
    auto setupTab = [&](juce::TextButton& b, FeedTab tab) {
        b.setColour(juce::TextButton::textColourOffId, palette::kTextSecondary);
        b.setColour(juce::TextButton::textColourOnId, palette::kTextPrimary);
        b.getProperties().set("accent", palette::kCyan.toString());
        b.onClick = [this, tab] {
            currentTab_ = tab;
            refreshCurrentFeed();
        };
        addAndMakeVisible(b);
    };
    setupTab(tabTrending_, FeedTab::Trending);
    setupTab(tabSearch_, FeedTab::Search);
    setupTab(tabFavs_, FeedTab::Favorites);
    setupTab(tabCreated_, FeedTab::MyTones);
    setupTab(tabDownloaded_, FeedTab::Downloaded);

    searchBox_.setTextToShowWhenEmpty("Search TONE3000 (e.g. high gain, crunch, clean, 4x12, bass)...", palette::kTextMuted);
    searchBox_.setFont(tokens::typography::monoFont(13.0f));
    searchBox_.onReturnKey = [this] {
        currentTab_ = FeedTab::Search;
        refreshCurrentFeed();
    };
    addAndMakeVisible(searchBox_);

    gearFilterBox_.addItem("All Gear", 1);
    gearFilterBox_.addItem("Amp Heads (NAM)", 2);
    gearFilterBox_.addItem("Amp + Cab (Full Rig)", 3);
    gearFilterBox_.addItem("Cabinets / IRs (.wav)", 4);
    gearFilterBox_.addItem("Pedals (NAM)", 5);
    gearFilterBox_.setSelectedId(2, juce::dontSendNotification);
    gearFilterBox_.onChange = [this] { refreshCurrentFeed(); };
    addAndMakeVisible(gearFilterBox_);

    sortBox_.addItem("Trending", 1);
    sortBox_.addItem("Best Match", 2);
    sortBox_.addItem("Most Downloaded", 3);
    sortBox_.addItem("Newest", 4);
    sortBox_.setSelectedId(1, juce::dontSendNotification);
    sortBox_.onChange = [this] {
        currentTab_ = FeedTab::Search;
        refreshCurrentFeed();
    };
    addAndMakeVisible(sortBox_);

    styleBtn(searchGoBtn_, palette::kCyan);
    searchGoBtn_.onClick = [this] {
        currentTab_ = FeedTab::Search;
        refreshCurrentFeed();
    };

    // Let the recessed backplates show through empty rows and the search field.
    searchBox_.setColour(juce::TextEditor::backgroundColourId, juce::Colours::transparentBlack);
    toneList_.setColour(juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    modelList_.setColour(juce::ListBox::backgroundColourId, juce::Colours::transparentBlack);
    toneList_.setModel(&toneListModel_);
    toneList_.setRowHeight(46);
    addAndMakeVisible(toneList_);

    modelList_.setModel(&modelListModel_);
    modelList_.setRowHeight(34);
    addAndMakeVisible(modelList_);

    // Target Load Buttons
    auto styleChannelBtn = [&](juce::TextButton& b, int chIdx) {
        b.getProperties().set("btnStyle", "channelPlate");
        b.getProperties().set("channelIdx", chIdx);
        b.setToggleState(chIdx == 3, juce::dontSendNotification);
        addAndMakeVisible(b);
    };
    styleChannelBtn(loadCleanBtn_, 0);
    styleChannelBtn(loadRustBtn_,  1);
    styleChannelBtn(loadHotBtn_,   2);
    styleChannelBtn(loadBuzzBtn_,  3);
    styleBtn(loadCabABtn_, tokens::accent::neonCyanBright);
    styleBtn(loadCabBBtn_, tokens::accent::neonCyanBright);
    styleBtn(favToggleBtn_, tokens::accent::neonCyanBright);

    loadCleanBtn_.onClick = [this] { loadSelectedModelInto(0, false); };
    loadRustBtn_.onClick  = [this] { loadSelectedModelInto(1, false); };
    loadHotBtn_.onClick   = [this] { loadSelectedModelInto(2, false); };
    loadBuzzBtn_.onClick  = [this] { loadSelectedModelInto(3, false); };
    loadCabABtn_.onClick  = [this] { loadSelectedModelInto(0, true); };
    loadCabBBtn_.onClick  = [this] { loadSelectedModelInto(1, true); };

    favToggleBtn_.onClick = [this] {
        if (selectedToneIdx_ < 0 || selectedToneIdx_ >= tones_.size())
            return;
        auto& tone = tones_.getReference(selectedToneIdx_);
        const bool nextFav = !tone.isFavorite;
        juce::Component::SafePointer<Tone3000BrowserPanel> safeThis(this);
        processor_.getT3KClient().setFavorite(tone.id, nextFav, [safeThis, id = tone.id, nextFav](t3k::Result<t3k::Nothing> r) {
            if (!safeThis) return;
            if (!r.ok()) {
                safeThis->setStatus(r.error.describe("Favorite"), true);
                return;
            }
            for (auto& t : safeThis->tones_) {
                if (t.id == id) t.isFavorite = nextFav;
            }
            safeThis->favToggleBtn_.setToggleState(nextFav, juce::dontSendNotification);
            safeThis->toneList_.repaint();
        });
    };

    statusLabel_.setFont(tokens::typography::monoFont(12.0f));
    statusLabel_.setColour(juce::Label::textColourId, palette::kTextSecondary);
    addAndMakeVisible(statusLabel_);

    updateAuthUI();
    if (processor_.getT3KClient().isConnected())
        refreshCurrentFeed();
}

Tone3000BrowserPanel::~Tone3000BrowserPanel() {
    processor_.getT3KClient().removeChangeListener(this);
}

void Tone3000BrowserPanel::changeListenerCallback(juce::ChangeBroadcaster*) {
    updateAuthUI();
}

void Tone3000BrowserPanel::setStatus(const juce::String& text, bool isError) {
    statusIsError_ = isError;
    statusLabel_.setColour(juce::Label::textColourId, isError ? palette::kCrimson : palette::kCyan);
    statusLabel_.setText(text, juce::dontSendNotification);
}

void Tone3000BrowserPanel::updateAuthUI() {
    const bool connected = processor_.getT3KClient().isConnected();
    connectBtn_.setButtonText(connected ? "DISCONNECT" : "CONNECT TONE3000");
    connectBtn_.setToggleState(connected, juce::dontSendNotification);

    if (connected) {
        if (connectedUserName_.isEmpty()) {
            authStatusLabel_.setText("TONE3000 Connected", juce::dontSendNotification);
            juce::Component::SafePointer<Tone3000BrowserPanel> safeThis(this);
            processor_.getT3KClient().getUser([safeThis](t3k::Result<t3k::UserInfo> res) {
                if (!safeThis) return;
                if (res.ok()) {
                    safeThis->connectedUserName_ = res->creatorName();
                    safeThis->authStatusLabel_.setText("Signed in as @" + safeThis->connectedUserName_, juce::dontSendNotification);
                }
            });
        } else {
            authStatusLabel_.setText("Signed in as @" + connectedUserName_, juce::dontSendNotification);
        }
    } else {
        authStatusLabel_.setText("Sign in to browse 100,000+ free TONE3000 Amps & IRs (or load local files)", juce::dontSendNotification);
    }

    tabTrending_.setToggleState(currentTab_ == FeedTab::Trending, juce::dontSendNotification);
    tabSearch_.setToggleState(currentTab_ == FeedTab::Search, juce::dontSendNotification);
    tabFavs_.setToggleState(currentTab_ == FeedTab::Favorites, juce::dontSendNotification);
    tabCreated_.setToggleState(currentTab_ == FeedTab::MyTones, juce::dontSendNotification);
    tabDownloaded_.setToggleState(currentTab_ == FeedTab::Downloaded, juce::dontSendNotification);
}

void Tone3000BrowserPanel::focusFilter(const juce::String& gearFilter) {
    if (gearFilter == t3k::gear::kCab)
        gearFilterBox_.setSelectedId(4, juce::dontSendNotification);
    else if (gearFilter == t3k::gear::kAmp)
        gearFilterBox_.setSelectedId(2, juce::dontSendNotification);
    else if (gearFilter == t3k::gear::kAmpCab)
        gearFilterBox_.setSelectedId(3, juce::dontSendNotification);
    else if (gearFilter == t3k::gear::kPedal)
        gearFilterBox_.setSelectedId(5, juce::dontSendNotification);
    else
        gearFilterBox_.setSelectedId(1, juce::dontSendNotification);

    if (processor_.getT3KClient().isConnected())
        refreshCurrentFeed();
}

void Tone3000BrowserPanel::openWebPickerForSlot(int targetSlot, bool isCab) {
    const juce::String gears = isCab ? "cab" : "amp_amp-cab";
    const juce::String fmt   = isCab ? "ir" : "nam";
    setStatus("Opening TONE3000 web tone picker (" + juce::String(isCab ? "Cabinet IR" : "NAM Amp") + ")...");

    juce::Component::SafePointer<Tone3000BrowserPanel> safeThis(this);
    processor_.getT3KClient().startAuthFlow(true, gears, fmt, [safeThis, targetSlot, isCab](bool ok, int toneId, const juce::String& msg) {
        if (!safeThis) return;
        if (!ok) {
            safeThis->setStatus(msg, true);
            return;
        }
        safeThis->updateAuthUI();
        if (toneId <= 0) {
            safeThis->setStatus(msg, false);
            return;
        }

        safeThis->setStatus("Fetching selected TONE3000 tone #" + juce::String(toneId) + "...");
        safeThis->processor_.getT3KClient().getToneWithModels(toneId, [safeThis, targetSlot, isCab](t3k::Result<t3k::ToneWithModels> res) {
            if (!safeThis) return;
            if (!res.ok()) {
                safeThis->setStatus(res.error.describe("Fetch selected tone"), true);
                return;
            }
            safeThis->tones_.clear();
            safeThis->tones_.add(res->tone);
            safeThis->selectedToneIdx_ = 0;
            safeThis->models_ = res->models;
            safeThis->toneList_.updateContent();
            safeThis->modelList_.updateContent();
            safeThis->toneList_.selectRow(0);
            if (!safeThis->models_.isEmpty()) {
                safeThis->modelList_.selectRow(0);
                safeThis->processor_.downloadAndLoadT3KModel(res->tone, safeThis->models_[0], targetSlot, isCab,
                    [safeThis](const juce::String& s, bool err) {
                        if (safeThis) safeThis->setStatus(s, err);
                    });
            } else {
                safeThis->setStatus("Selected tone has no compatible NAM/IR models.", true);
            }
        });
    });
}

void Tone3000BrowserPanel::openLocalFileForSlot(int targetSlot, bool isCab) {
    const juce::String pattern = isCab ? "*.wav;*.aif;*.aiff;*.flac" : "*.nam";
    const juce::String title = isCab ? "Select Cabinet Impulse Response (.wav)" : "Select Neural Amp Modeler Capture (.nam)";

    fileChooser_ = std::make_unique<juce::FileChooser>(title, juce::File(), pattern);
    juce::Component::SafePointer<Tone3000BrowserPanel> safeThis(this);
    fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safeThis, targetSlot, isCab](const juce::FileChooser& fc) {
            if (!safeThis) return;
            const auto file = fc.getResult();
            if (!file.existsAsFile())
                return;
            if (isCab) {
                safeThis->processor_.loadCabIrFileAsync(targetSlot, file, {}, 0, 0, [safeThis, file](const juce::String& err) {
                    if (safeThis)
                        safeThis->setStatus(err.isEmpty() ? ("Loaded local IR: " + file.getFileName()) : err, err.isNotEmpty());
                });
            } else {
                safeThis->processor_.loadNamFileAsync(targetSlot, file, {}, 0, 0, "amp", [safeThis, file](const juce::String& err) {
                    if (safeThis)
                        safeThis->setStatus(err.isEmpty() ? ("Loaded local NAM: " + file.getFileName()) : err, err.isNotEmpty());
                });
            }
        });
}

void Tone3000BrowserPanel::refreshCurrentFeed() {
    updateAuthUI();
    auto& client = processor_.getT3KClient();
    if (!client.isConnected()) {
        setStatus("Connect your TONE3000 account above to browse cloud amps & IRs.", false);
        return;
    }

    juce::String gearWire;
    juce::String formatWire;
    switch (gearFilterBox_.getSelectedId()) {
        case 2: gearWire = t3k::gear::kAmp;    formatWire = t3k::format::kNam; break;
        case 3: gearWire = t3k::gear::kAmpCab; formatWire = t3k::format::kNam; break;
        case 4: gearWire = t3k::gear::kCab;    formatWire = t3k::format::kIr;  break;
        case 5: gearWire = t3k::gear::kPedal;  formatWire = t3k::format::kNam; break;
        default: break;
    }

    const auto q = searchBox_.getText().trim();
    setStatus("Loading tones from TONE3000...");

    juce::Component::SafePointer<Tone3000BrowserPanel> safeThis(this);
    auto handleTones = [safeThis](const juce::Array<t3k::Tone>& list) {
        if (!safeThis) return;
        safeThis->tones_ = list;
        safeThis->models_.clear();
        safeThis->selectedToneIdx_ = -1;
        safeThis->toneList_.updateContent();
        safeThis->modelList_.updateContent();
        safeThis->setStatus("Found " + juce::String(safeThis->tones_.size()) + " tones. Select one to view its models / IRs.");
        if (!safeThis->tones_.isEmpty()) {
            safeThis->toneList_.selectRow(0);
            safeThis->selectToneRow(0);
        }
    };

    if (currentTab_ == FeedTab::Trending && q.isEmpty()) {
        client.listTrendingTones(gearWire, [safeThis, handleTones](t3k::Result<juce::Array<t3k::Tone>> res) {
            if (!safeThis) return;
            if (!res.ok()) { safeThis->setStatus(res.error.describe("Trending"), true); return; }
            handleTones(*res);
        });
    } else if (currentTab_ == FeedTab::Favorites) {
        client.listFavoritedTones(1, gearWire, q, [safeThis, handleTones](t3k::Result<t3k::Page<t3k::Tone>> res) {
            if (!safeThis) return;
            if (!res.ok()) { safeThis->setStatus(res.error.describe("Favorites"), true); return; }
            handleTones(res->data);
        });
    } else if (currentTab_ == FeedTab::MyTones) {
        client.listCreatedTones(1, gearWire, q, [safeThis, handleTones](t3k::Result<t3k::Page<t3k::Tone>> res) {
            if (!safeThis) return;
            if (!res.ok()) { safeThis->setStatus(res.error.describe("My Tones"), true); return; }
            handleTones(res->data);
        });
    } else if (currentTab_ == FeedTab::Downloaded) {
        client.listDownloadedTones(1, gearWire, q, [safeThis, handleTones](t3k::Result<t3k::Page<t3k::Tone>> res) {
            if (!safeThis) return;
            if (!res.ok()) { safeThis->setStatus(res.error.describe("Downloaded"), true); return; }
            handleTones(res->data);
        });
    } else {
        t3k::SearchParams sp;
        sp.query = q;
        sp.page = 1;
        sp.pageSize = 30;
        if (gearWire.isNotEmpty()) sp.gears.add(gearWire);
        if (formatWire.isNotEmpty()) sp.format = formatWire;
        switch (sortBox_.getSelectedId()) {
            case 2: sp.sort = "best-match"; break;
            case 3: sp.sort = "downloads-all-time"; break;
            case 4: sp.sort = "newest"; break;
            default: sp.sort = "trending"; break;
        }
        client.searchTones(sp, [safeThis, handleTones](t3k::Result<t3k::Page<t3k::Tone>> res) {
            if (!safeThis) return;
            if (!res.ok()) { safeThis->setStatus(res.error.describe("Search"), true); return; }
            handleTones(res->data);
        });
    }
}

void Tone3000BrowserPanel::selectToneRow(int row) {
    if (row < 0 || row >= tones_.size())
        return;

    selectedToneIdx_ = row;
    const auto tone = tones_[row];
    favToggleBtn_.setToggleState(tone.isFavorite, juce::dontSendNotification);
    models_.clear();
    modelList_.updateContent();
    setStatus("Loading models for \"" + tone.title + "\"...");

    juce::Component::SafePointer<Tone3000BrowserPanel> safeThis(this);
    processor_.getT3KClient().listModels(tone.id, [safeThis, toneId = tone.id, title = tone.title](t3k::Result<juce::Array<t3k::Model>> res) {
        if (!safeThis) return;
        if (safeThis->selectedToneIdx_ < 0 || safeThis->selectedToneIdx_ >= safeThis->tones_.size() || safeThis->tones_[safeThis->selectedToneIdx_].id != toneId)
            return;
        if (!res.ok()) {
            safeThis->setStatus(res.error.describe("Load models"), true);
            return;
        }
        safeThis->models_ = *res;
        safeThis->modelList_.updateContent();
        if (!safeThis->models_.isEmpty())
            safeThis->modelList_.selectRow(0);
        safeThis->setStatus("\"" + title + "\" — " + juce::String(safeThis->models_.size()) + " downloadable files ready. Double-click or choose a target slot.");
    });
}

void Tone3000BrowserPanel::loadSelectedModelInto(int slotIndex, bool isCab) {
    if (selectedToneIdx_ < 0 || selectedToneIdx_ >= tones_.size()) {
        setStatus("Select a tone first.", true);
        return;
    }
    int modelRow = modelList_.getSelectedRow();
    if (modelRow < 0 && !models_.isEmpty()) modelRow = 0;
    if (modelRow < 0 || modelRow >= models_.size()) {
        setStatus("No downloadable model available for this tone.", true);
        return;
    }

    const auto tone = tones_[selectedToneIdx_];
    const auto model = models_[modelRow];
    juce::Component::SafePointer<Tone3000BrowserPanel> safeThis(this);
    processor_.downloadAndLoadT3KModel(tone, model, slotIndex, isCab,
        [safeThis](const juce::String& msg, bool err) {
            if (safeThis) safeThis->setStatus(msg, err);
        });
}

void Tone3000BrowserPanel::ToneListModel::paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool selected) {
    if (row < 0 || row >= owner_.tones_.size()) return;
    const auto& t = owner_.tones_[row];

    const auto rowBounds = juce::Rectangle<int>(0,0,w,h).toFloat();
    const auto base = selected ? juce::Colour{0xff232730} : (row % 2 == 0 ? palette::kBgObsidian : juce::Colour{0xff12141a});
    g.setGradientFill(finish::light(rowBounds,base.brighter(0.08f),base.darker(0.2f)));
    g.fillRect(rowBounds);
    finish::tile(g,rowBounds,0.f,finish::textures().noiseTile,0.5f);
    if (selected) {
        g.setColour(palette::kCyan);
        g.fillRect(0, 0, 3, h);
    }

    // Gear badge
    const juce::Colour badgeCol = (t.gear == t3k::gear::kCab || t.format == t3k::format::kIr)
                                      ? palette::kTeal
                                      : (t.gear == t3k::gear::kAmpCab ? palette::kAmber : palette::kCrimson);
    const auto badge = juce::Rectangle<float>(10.0f, 8.0f, 66.0f, 16.0f);
    finish::face(g, badge, 3.0f, badgeCol.withAlpha(0.18f));
    g.setColour(badgeCol);
    g.setFont(tokens::typography::displayFont(9.5f));
    g.drawText(t.gearLabel(), badge, juce::Justification::centred);

    // Title
    g.setColour(palette::kTextPrimary);
    g.setFont(tokens::typography::monoFont(13.0f, true));
    g.drawText(t.title, 84, 5, w - 96, 20, juce::Justification::centredLeft, true);

    // Subtitle: Creator + downloads + counts
    g.setColour(palette::kTextMuted);
    g.setFont(tokens::typography::monoFont(11.0f));
    juce::String sub = "by @" + t.user.creatorName() + "  •  " + t.countLabel()
                       + "  •  " + juce::String(t.downloadsCount) + " dl"
                       + (t.isFavorite ? "  ★" : "");
    g.drawText(sub, 84, 24, w - 96, 16, juce::Justification::centredLeft, true);
}

void Tone3000BrowserPanel::ToneListModel::selectedRowsChanged(int lastRowSelected) {
    owner_.selectToneRow(lastRowSelected);
}

void Tone3000BrowserPanel::ModelListModel::paintListBoxItem(int row, juce::Graphics& g, int w, int h, bool selected) {
    if (row < 0 || row >= owner_.models_.size()) return;
    const auto& m = owner_.models_[row];

    const auto rowBounds = juce::Rectangle<int>(0,0,w,h).toFloat();
    const auto base = selected ? juce::Colour{0xff232730} : (row % 2 == 0 ? palette::kBgObsidian : juce::Colour{0xff12141a});
    g.setGradientFill(finish::light(rowBounds,base.brighter(0.08f),base.darker(0.2f)));
    g.fillRect(rowBounds);
    finish::tile(g,rowBounds,0.f,finish::textures().noiseTile,0.5f);
    if (selected) {
        g.setColour(m.isIR() ? palette::kTeal : palette::kCrimson);
        g.fillRect(0, 0, 3, h);
    }

    const juce::String tag = m.isIR() ? "IR .WAV"
                                      : (m.architectureVersion == "2" ? "NAM A2" : "NAM A1");
    const juce::Colour tagCol = m.isIR() ? palette::kTeal : (m.architectureVersion == "2" ? palette::kCyan : palette::kAmber);

    const auto badge = juce::Rectangle<float>(8.0f, 8.0f, 52.0f, 18.0f);
    finish::face(g, badge, 3.0f, tagCol.withAlpha(0.18f));
    g.setColour(tagCol);
    g.setFont(tokens::typography::displayFont(9.5f));
    g.drawText(tag, badge, juce::Justification::centred);

    g.setColour(palette::kTextPrimary);
    g.setFont(tokens::typography::monoFont(12.5f));
    g.drawText(m.name, 68, 0, w - 125, h, juce::Justification::centredLeft, true);

    if (m.size.isNotEmpty()) {
        g.setColour(palette::kTextMuted);
        g.setFont(tokens::typography::monoFont(10.5f));
        g.drawText(m.size.toUpperCase(), w - 54, 0, 48, h, juce::Justification::centredRight);
    }
}

void Tone3000BrowserPanel::ModelListModel::listBoxItemDoubleClicked(int row, const juce::MouseEvent&) {
    if (row < 0 || row >= owner_.models_.size()) return;
    const auto& m = owner_.models_[row];
    if (m.isIR()) {
        owner_.loadSelectedModelInto(0, true);
    } else {
        const int activeCh = std::clamp(
            static_cast<int>(std::lround(*owner_.processor_.getAPVTS().getRawParameterValue(param::kAmpChannel))), 0, 3);
        owner_.loadSelectedModelInto(activeCh, false);
    }
}

void Tone3000BrowserPanel::paint(juce::Graphics& g) {
    const auto r = getLocalBounds().toFloat();
    finish::face(g, r, tokens::radii::lg, tokens::surface::bgPanel);
    g.setColour(tokens::border::subtle);
    g.drawRoundedRectangle(r.reduced(0.5f), tokens::radii::lg, 1.0f);

    drawInsetPanel(g, searchBox_.getBounds().toFloat(), 3.f);
    drawInsetPanel(g, toneList_.getBounds().toFloat().expanded(2.f), 4.f);
    drawInsetPanel(g, modelList_.getBounds().toFloat().expanded(2.f), 4.f);

    // Pane headers
    g.setColour(tokens::text::muted);
    g.setFont(tokens::typography::displayFont(10.5f, true, tokens::typography::labelTracking));
    g.drawText("TONE3000 CATALOG", toneList_.getX(), toneList_.getY() - 18, 200, 16, juce::Justification::centredLeft);
    g.drawText("MODELS & IMPULSE RESPONSES (DOUBLE-CLICK TO LOAD)",
               modelList_.getX(), modelList_.getY() - 18, modelList_.getWidth(), 16, juce::Justification::centredLeft);
}

void Tone3000BrowserPanel::resized() {
    auto area = getLocalBounds().reduced(14);

    // Top row: Account & quick actions
    auto topRow = area.removeFromTop(32);
    connectBtn_.setBounds(topRow.removeFromLeft(142));
    topRow.removeFromLeft(8);
    webPickAmpBtn_.setBounds(topRow.removeFromLeft(112));
    topRow.removeFromLeft(6);
    webPickCabBtn_.setBounds(topRow.removeFromLeft(118));
    topRow.removeFromLeft(6);
    localNamBtn_.setBounds(topRow.removeFromLeft(94));
    topRow.removeFromLeft(6);
    localIrBtn_.setBounds(topRow.removeFromLeft(102));
    topRow.removeFromLeft(10);
    authStatusLabel_.setBounds(topRow);

    area.removeFromTop(10);

    // Second row: Feed tabs + Search bar + filters
    auto filterRow = area.removeFromTop(30);
    tabTrending_.setBounds(filterRow.removeFromLeft(82));
    filterRow.removeFromLeft(4);
    tabSearch_.setBounds(filterRow.removeFromLeft(68));
    filterRow.removeFromLeft(4);
    tabFavs_.setBounds(filterRow.removeFromLeft(82));
    filterRow.removeFromLeft(4);
    tabCreated_.setBounds(filterRow.removeFromLeft(78));
    filterRow.removeFromLeft(4);
    tabDownloaded_.setBounds(filterRow.removeFromLeft(94));
    filterRow.removeFromLeft(10);

    searchGoBtn_.setBounds(filterRow.removeFromRight(72));
    filterRow.removeFromRight(6);
    sortBox_.setBounds(filterRow.removeFromRight(122));
    filterRow.removeFromRight(6);
    gearFilterBox_.setBounds(filterRow.removeFromRight(155));
    filterRow.removeFromRight(6);
    searchBox_.setBounds(filterRow);

    area.removeFromTop(24); // Space for pane titles

    // Bottom status bar
    auto bottomStatus = area.removeFromBottom(22);
    statusLabel_.setBounds(bottomStatus);
    area.removeFromBottom(6);

    // Split left (Tones) and right (Models + Load Targets)
    const int leftW = static_cast<int>(static_cast<float>(area.getWidth()) * 0.56f);
    toneList_.setBounds(area.removeFromLeft(leftW));
    area.removeFromLeft(12);

    auto targetRow2 = area.removeFromBottom(32);
    area.removeFromBottom(6);
    auto targetRow1 = area.removeFromBottom(32);
    area.removeFromBottom(8);

    modelList_.setBounds(area);

    const int bw4 = (targetRow1.getWidth() - 18) / 4;
    loadCleanBtn_.setBounds(targetRow1.removeFromLeft(bw4));
    targetRow1.removeFromLeft(6);
    loadRustBtn_.setBounds(targetRow1.removeFromLeft(bw4));
    targetRow1.removeFromLeft(6);
    loadBuzzBtn_.setBounds(targetRow1.removeFromLeft(bw4)); // the order of the amp selector (R39)
    targetRow1.removeFromLeft(6);
    loadHotBtn_.setBounds(targetRow1);

    const int bw = (targetRow2.getWidth() - 12) / 3;
    loadCabABtn_.setBounds(targetRow2.removeFromLeft(bw));
    targetRow2.removeFromLeft(6);
    loadCabBBtn_.setBounds(targetRow2.removeFromLeft(bw));
    targetRow2.removeFromLeft(6);
    favToggleBtn_.setBounds(targetRow2);
}

} // namespace buzzrig
