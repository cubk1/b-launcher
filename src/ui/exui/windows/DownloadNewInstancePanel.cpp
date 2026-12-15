#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/DownloadPanels.h"
#include "app/instances/Installer.h"
#include "app/instances/InstanceSettings.h"
#include "app/instances/Instances.h"
#include "app/instances/LoaderSelection.h"
#include "app/system/Catalog.h"
#include "app/system/Notices.h"
#include "app/system/Platform.h"
#include "ui/exui/Layout.h"
#include "ui/exui/Window.h"
#include "ui/exui/widgets/Button.h"
#include "ui/exui/widgets/CheckRadio.h"
#include "ui/exui/widgets/ComboBox.h"
#include "ui/exui/widgets/EditBox.h"
#include "ui/exui/widgets/Label.h"
#include "ui/exui/widgets/ListView.h"
#include "ui/exui/widgets/ProgressBar.h"
#include "ui/exui/widgets/ScrollPanel.h"

#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>
#include <core/installer/loader.hpp>
#include <core/modpack/modpack.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace ForgottenMelody {

    namespace {
        namespace blb = b_launcher_base;
        using blb::install::loader_type;

        constexpr Gdiplus::ARGB MUTED = 0x96000000;
        constexpr Gdiplus::ARGB DANGER = 0xFFB02020;
        constexpr int MAX_LOADER_ROWS = 10;

        bool gShowReleases = true;
        bool gShowSnapshots = false;
        bool gShowAprilFools = false;
        bool gShowOld = false;

        std::wstring gameKindLabel(const blb::meta::manifest_version& version) {
            switch (Catalog::kindOf(version)) {
                case Catalog::Kind::Release: return I18n::trw("ui.instances.new.kind_release");
                case Catalog::Kind::AprilFools: return I18n::trw("ui.instances.new.kind_april_fools");
                case Catalog::Kind::Old: return I18n::trw("instances.covers.stage_old");
                default: return I18n::trw("ui.instances.new.kind_snapshot");
            }
        }

        bool matchesGameKind(const blb::meta::manifest_version& version) {
            switch (Catalog::kindOf(version)) {
                case Catalog::Kind::Release: return gShowReleases;
                case Catalog::Kind::AprilFools: return gShowAprilFools;
                case Catalog::Kind::Old: return gShowOld;
                default: return gShowSnapshots;
            }
        }

        std::wstring partStatusText(Installer::Part::Status status) {
            switch (status) {
                case Installer::Part::Status::Waiting: return I18n::trw("instances.installer.detail_waiting");
                case Installer::Part::Status::Running: return I18n::trw("instances.installer.detail_running");
                case Installer::Part::Status::Done: return I18n::trw("instances.installer.detail_done");
                case Installer::Part::Status::Failed: return I18n::trw("instances.installer.detail_failed");
            }
            return {};
        }

        class DownloadNewInstancePanelImpl : public NewInstanceDownloadPanel {
        public:
            DownloadNewInstancePanelImpl() {
                m_paints = false;
                buildPickView();
                buildSetupView();
                buildProgressView();
                ApplyLanguage();
            }

            void OpenModpack(const ModpackSetup& setup) override {
                modpack = setup;
                minecraft = setup.minecraft;
                autoFabricApi = false;
                fabricApiRequested = false;
                automaticFabricApi.clear();
                settingUp = true;
                nameShown = Platform::widen(generatedName());
                nameEdit->SetText(nameShown);
                Refresh();
            }

            void Refresh() override {
                refreshProgressState();
                const bool installing = progressActive();
                pickPanel->SetVisible(!installing && !settingUp);
                setupPanel->SetVisible(!installing && settingUp);
                progressPanel->SetVisible(installing);

                if (installing) {
                    refreshProgressView();
                } else if (settingUp) {
                    attachFabricApi();
                    refreshSetupView();
                } else {
                    refreshPickView();
                }
            }

            void ApplyLanguage() override {
                gameSearch->SetPlaceholder(I18n::trw("ui.exui.downloads.tooltip.game_search"));
                gameSearch->SetTooltipText(I18n::trw("ui.exui.downloads.tooltip.game_search"));
                relCheck->SetCaption(I18n::trw("ui.instances.new.kind_release"));
                snapCheck->SetCaption(I18n::trw("ui.instances.new.kind_snapshot"));
                aprilCheck->SetCaption(I18n::trw("ui.instances.new.kind_april_fools"));
                oldCheck->SetCaption(I18n::trw("instances.covers.stage_old"));
                importBtn->SetCaption(I18n::trw("ui.home.quick.import_modpack"));
                gameRefreshBtn->SetCaption(I18n::trw("common.refresh"));
                gamesRetryBtn->SetCaption(I18n::trw("common.retry"));
                folderBtn->SetCaption(I18n::trw("ui.instances.new.import_folder"));
                nextBtn->SetCaption(I18n::trw("ui.onboarding.next"));

                gamesList->SetColumnTitle(0, I18n::trw("common.version"));
                gamesList->SetColumnTitle(1, I18n::trw("common.type"));
                gamesList->SetColumnTitle(2, I18n::trw("ui.exui.downloads.col_release_date"));

                setupBackBtn->SetCaption(I18n::trw("common.back"));
                loadersRefreshBtn->SetCaption(I18n::trw("ui.exui.downloads.refresh_loaders"));
                nameLabel->SetCaption(I18n::trw("common.name"));
                nameEdit->SetTooltipText(I18n::trw("ui.exui.downloads.tooltip.instance_name"));
                placeLabel->SetCaption(I18n::trw("ui.instances.new.install_location"));
                placeCombo->SetTooltipText(I18n::trw("ui.exui.downloads.tooltip.install_location"));
                installBtn->SetCaption(I18n::trw("common.install"));

                partsList->SetColumnTitle(0, I18n::trw("ui.exui.downloads.progress.col_item"));
                partsList->SetColumnTitle(1, I18n::trw("common.status"));
                partsList->SetColumnTitle(2, I18n::trw("ui.exui.downloads.progress.col_progress"));

                shownGames.clear();
                shownParts.clear();
                for (auto& row : loaderRows) row.shownOptions.clear();
                layoutAll();
            }

            bool HandleMessage(UINT msg, WPARAM wp, LPARAM, LRESULT& result) override {
                if (msg != WM_KEYDOWN) return false;
                auto* win = GetWindow();
                auto* focused = win ? win->GetFocusedWidget() : nullptr;
                const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;

                if (!progressActive() && !settingUp) {
                    if (ctrl && (wp == 'F' || wp == 'f')) {
                        gameSearch->Focus();
                        result = 0;
                        return true;
                    }
                    if (wp == VK_ESCAPE && focused == gameSearch && !gameSearch->GetText().empty()) {
                        gameSearch->SetText(L"");
                        Refresh();
                        result = 0;
                        return true;
                    }
                    if (wp == VK_RETURN && (focused == gamesList || focused == gameSearch)) {
                        chooseGame();
                        result = 0;
                        return true;
                    }
                } else if (!progressActive() && settingUp) {
                    if (wp == VK_ESCAPE && (!focused || focused->As<exui::EditBox>() == nullptr)) {
                        leaveSetup();
                        Refresh();
                        result = 0;
                        return true;
                    }
                }
                return false;
            }

        protected:
            void OnBoundsChanged() override { layoutAll(); }

        private:
            struct LoaderRowWidgets {
                exui::Label* name = nullptr;
                exui::ComboBox* combo = nullptr;
                exui::Label* note = nullptr;
                std::vector<std::wstring> shownOptions;
            };

            exui::Panel *pickPanel = nullptr, *setupPanel = nullptr, *progressPanel = nullptr;

            // Pick view
            exui::EditBox* gameSearch = nullptr;
            exui::CheckBox *relCheck = nullptr, *snapCheck = nullptr, *aprilCheck = nullptr, *oldCheck = nullptr;
            exui::Button *importBtn = nullptr, *gameRefreshBtn = nullptr;
            exui::Button *gamesRetryBtn = nullptr, *folderBtn = nullptr, *nextBtn = nullptr;
            exui::ListView* gamesList = nullptr;
            exui::Label* pickStatus = nullptr;
            LiveForm::Rows shownGames;
            std::vector<std::string> gameKeys;

            // Setup view
            exui::Button *setupBackBtn = nullptr, *loadersRefreshBtn = nullptr, *installBtn = nullptr;
            exui::Label *setupTitle = nullptr, *setupStatus = nullptr;
            exui::ScrollPanel* setupScroll = nullptr;
            exui::Label *nameLabel = nullptr, *placeLabel = nullptr;
            exui::EditBox* nameEdit = nullptr;
            exui::ComboBox* placeCombo = nullptr;
            std::array<exui::Label*, 4> infoKeys{};
            std::array<exui::Label*, 4> infoVals{};
            std::array<LoaderRowWidgets, MAX_LOADER_ROWS> loaderRows{};

            bool settingUp = false;
            std::string minecraft;
            std::optional<ModpackSetup> modpack;
            LoaderSelection selection;
            std::vector<loader_type> rowTypes;
            std::vector<std::vector<std::string>> rowVersions;
            bool suppressLoaderEvent = false;
            bool autoFabricApi = false;
            bool fabricApiRequested = false;
            std::string automaticFabricApi;

            std::vector<std::string> placeKeys;
            std::vector<std::wstring> shownPlaces;
            std::string placeKey;
            std::wstring nameShown;
            int lastSetupRows = -1;
            bool lastSetupPack = false;
            bool lastChoosePlace = true;

            // Progress view
            exui::Label *activityLabel = nullptr, *elapsedLabel = nullptr;
            exui::ProgressBar* progressBar = nullptr;
            exui::ListView* partsList = nullptr;
            exui::Button* finishBtn = nullptr;
            bool watching = false, ended = false, cancelled = false;
            std::string savedActivity, savedError;
            double savedElapsed = 0.0;
            std::vector<Installer::Part> savedParts;
            LiveForm::Rows shownParts;

            void buildPickView() {
                pickPanel = &Add<exui::Panel>();
                gameSearch = &pickPanel->Add<exui::EditBox>();
                gameSearch->OnTextChanged = [this](const std::wstring&) { Refresh(); };

                relCheck = &pickPanel->Add<exui::CheckBox>();
                snapCheck = &pickPanel->Add<exui::CheckBox>();
                aprilCheck = &pickPanel->Add<exui::CheckBox>();
                oldCheck = &pickPanel->Add<exui::CheckBox>();
                relCheck->SetChecked(gShowReleases);
                snapCheck->SetChecked(gShowSnapshots);
                aprilCheck->SetChecked(gShowAprilFools);
                oldCheck->SetChecked(gShowOld);
                relCheck->OnClick = [this] { gShowReleases = relCheck->IsChecked(); Refresh(); };
                snapCheck->OnClick = [this] { gShowSnapshots = snapCheck->IsChecked(); Refresh(); };
                aprilCheck->OnClick = [this] { gShowAprilFools = aprilCheck->IsChecked(); Refresh(); };
                oldCheck->OnClick = [this] { gShowOld = oldCheck->IsChecked(); Refresh(); };

                importBtn = &pickPanel->Add<exui::Button>();
                importBtn->OnClick = [this] { importPack(); };
                gameRefreshBtn = &pickPanel->Add<exui::Button>();
                gameRefreshBtn->OnClick = [this] { Catalog::refreshMinecraft(); Refresh(); };

                gamesList = &pickPanel->Add<exui::ListView>();
                gamesList->InsertColumn(L"", 240);
                gamesList->InsertColumn(L"", 140);
                gamesList->InsertColumn(L"", 140);
                gamesList->SetRowHeight(26);
                gamesList->OnSelectionChanged = [this](int) {
                    nextBtn->SetEnabled(!selectedGameKey().empty());
                };
                gamesList->OnDoubleClick = [this](int) { chooseGame(); };

                pickStatus = &pickPanel->Add<exui::Label>();
                pickStatus->SetTextColor(MUTED);
                pickStatus->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                gamesRetryBtn = &pickPanel->Add<exui::Button>();
                gamesRetryBtn->SetVisible(false);
                gamesRetryBtn->OnClick = [this] { Catalog::refreshMinecraft(); Refresh(); };
                folderBtn = &pickPanel->Add<exui::Button>();
                folderBtn->OnClick = [this] {
                    if (Instances::importing()) return;
                    auto title = I18n::trw("ui.instances.new.import_folder");
                    if (auto picked = Platform::pickFolder(Platform::userDirectory(), title.c_str())) {
                        Instances::importFolder(*picked);
                        Refresh();
                    }
                };
                nextBtn = &pickPanel->Add<exui::Button>();
                nextBtn->OnClick = [this] { chooseGame(); };
            }

            void buildSetupView() {
                setupPanel = &Add<exui::Panel>();
                setupPanel->SetVisible(false);

                setupBackBtn = &setupPanel->Add<exui::Button>();
                setupBackBtn->OnClick = [this] { leaveSetup(); Refresh(); };

                setupTitle = &setupPanel->Add<exui::Label>();
                setupTitle->SetFont(exui::DisplayFontFamily(), 14.0f, Gdiplus::FontStyleBold);
                setupTitle->SetTextColor(0xE6000000);
                setupTitle->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

                loadersRefreshBtn = &setupPanel->Add<exui::Button>();
                loadersRefreshBtn->OnClick = [this] {
                    for (loader_type t : rowTypes) Catalog::refreshLoader(t, minecraft);
                    if (selection.chosen().count(loader_type::fabric)) {
                        Catalog::refreshLoader(loader_type::fabric_api, minecraft);
                    }
                    Refresh();
                };

                setupScroll = &setupPanel->Add<exui::ScrollPanel>(0, 0, 200, 200);
                auto& content = setupScroll->GetContent();

                nameLabel = &content.Add<exui::Label>();
                nameEdit = &content.Add<exui::EditBox>();
                nameEdit->OnTextChanged = [this](const std::wstring&) { updateSetupValidation(); };

                placeLabel = &content.Add<exui::Label>();
                placeCombo = &content.Add<exui::ComboBox>();
                placeCombo->OnSelectionChanged = [this](int idx) {
                    if (idx >= 0 && idx < (int) placeKeys.size()) {
                        placeKey = placeKeys[idx];
                        updateSetupValidation();
                    }
                };

                for (int i = 0; i < 4; ++i) {
                    infoKeys[i] = &content.Add<exui::Label>();
                    infoKeys[i]->SetTextColor(MUTED);
                    infoVals[i] = &content.Add<exui::Label>();
                    infoVals[i]->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                }

                for (int i = 0; i < MAX_LOADER_ROWS; ++i) {
                    auto& r = loaderRows[i];
                    r.name = &content.Add<exui::Label>();
                    r.combo = &content.Add<exui::ComboBox>();
                    r.note = &content.Add<exui::Label>();
                    r.note->SetTextColor(MUTED);
                    r.note->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                    r.name->SetVisible(false);
                    r.combo->SetVisible(false);
                    r.note->SetVisible(false);
                    r.combo->OnSelectionChanged = [this, i](int idx) {
                        if (suppressLoaderEvent || i < 0 || i >= (int) rowTypes.size() || idx < 0) return;
                        onLoaderPicked(i, idx);
                    };
                }

                setupStatus = &setupPanel->Add<exui::Label>();
                setupStatus->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                installBtn = &setupPanel->Add<exui::Button>();
                installBtn->OnClick = [this] { startInstall(); };
            }

            void buildProgressView() {
                progressPanel = &Add<exui::Panel>();
                progressPanel->SetVisible(false);

                activityLabel = &progressPanel->Add<exui::Label>();
                activityLabel->SetFont(exui::DisplayFontFamily(), 13.0f, Gdiplus::FontStyleBold);
                activityLabel->SetTextColor(0xE6000000);
                activityLabel->SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

                elapsedLabel = &progressPanel->Add<exui::Label>();
                elapsedLabel->SetAlignment(Gdiplus::StringAlignmentFar, Gdiplus::StringAlignmentCenter);
                elapsedLabel->SetTextColor(MUTED);

                progressBar = &progressPanel->Add<exui::ProgressBar>();
                progressBar->SetRange(0, 1000);

                partsList = &progressPanel->Add<exui::ListView>();
                partsList->InsertColumn(L"", 240);
                partsList->InsertColumn(L"", 100);
                partsList->InsertColumn(L"", 240);
                partsList->SetRowHeight(26);

                finishBtn = &progressPanel->Add<exui::Button>();
                finishBtn->OnClick = [this] { onFinishClick(); };
            }

            std::string selectedGameKey() const {
                int row = gamesList->GetSelectedRow();
                return row >= 0 && row < (int) gameKeys.size() ? gameKeys[row] : std::string();
            }

            void chooseGame() {
                std::string chosen = selectedGameKey();
                if (chosen.empty()) return;
                modpack.reset();
                minecraft = chosen;
                selection.reset(minecraft);
                autoFabricApi = false;
                fabricApiRequested = false;
                automaticFabricApi.clear();
                for (auto& r : loaderRows) r.shownOptions.clear();
                settingUp = true;
                nameShown = Platform::widen(generatedName());
                nameEdit->SetText(nameShown);
                lastSetupRows = -1;
                Refresh();
            }

            void importPack() {
                std::wstring title = I18n::trw("ui.home.quick.import_modpack");
                std::wstring filter = I18n::trw("ui.downloads.kind.modpack");
                HWND owner = host.hwnd ? host.hwnd() : nullptr;
                auto picked = Platform::pickFiles(Platform::exeDirectory(), title.c_str(), filter.c_str(),
                                                  L"*.zip;*.mrpack");
                if (picked.empty()) return;
                auto manifest = blb::modpack::read_modpack(picked.front());
                if (!manifest) {
                    message(owner, I18n::trwf("ui.exui.downloads.import_failed", manifest.err().message), title);
                    return;
                }
                OpenModpack(ModpackSetup::fromFile(picked.front(), *manifest));
            }

            void leaveSetup() {
                settingUp = false;
                modpack.reset();
                autoFabricApi = false;
                fabricApiRequested = false;
                automaticFabricApi.clear();
            }

            std::string generatedName() const {
                if (modpack) return InstanceSettings::modpackName(modpack->title);
                return selection.defaultName();
            }

            const Instances::Source* targetSource() const {
                if (const Instances::Source* only = Instances::soleSource()) return only;
                return Instances::installSource(placeKey);
            }

            void onLoaderPicked(int rowIdx, int optionIdx) {
                loader_type type = rowTypes[rowIdx];
                if (optionIdx == 0) {
                    selection.remove(type);
                    if (type == loader_type::fabric_api || selection.chosen().count(loader_type::fabric) == 0) {
                        autoFabricApi = false;
                        automaticFabricApi.clear();
                    }
                } else if (optionIdx - 1 < (int) rowVersions[rowIdx].size()) {
                    selection.select(type, rowVersions[rowIdx][optionIdx - 1]);
                    if (type == loader_type::fabric) {
                        autoFabricApi = true;
                        fabricApiRequested = false;
                    } else if (type == loader_type::fabric_api) {
                        automaticFabricApi.clear();
                        autoFabricApi = false;
                    }
                }
                Refresh();
            }

            // Mirrors NewInstanceScreen::attachFabricApi() so Fabric users automatically get a compatible Fabric API.
            void attachFabricApi() {
                if (!autoFabricApi || modpack) return;
                const auto& chosen = selection.chosen();
                if (chosen.count(loader_type::fabric) == 0) {
                    autoFabricApi = false;
                    return;
                }
                auto selected = chosen.find(loader_type::fabric_api);
                if (selected != chosen.end()) {
                    if (automaticFabricApi.empty() || selected->second != automaticFabricApi) {
                        autoFabricApi = false;
                        return;
                    }
                    selection.remove(loader_type::fabric_api);
                    automaticFabricApi.clear();
                }
                const Catalog::LoaderVersions& api = Catalog::loader(loader_type::fabric_api, minecraft);
                if (api.status == Catalog::Status::Loading) return;
                if (api.status != Catalog::Status::Ready || api.list.empty()) {
                    autoFabricApi = false;
                    return;
                }
                const blb::install::loader_version* latest = nullptr;
                for (const auto& v : api.list) {
                    if (v.stable) {
                        latest = &v;
                        break;
                    }
                }
                if (!latest) latest = &api.list.front();
                const auto& req = Catalog::fabricApiRequirements(*latest, !fabricApiRequested);
                fabricApiRequested = true;
                if (req.status == Catalog::Status::Loading) return;
                autoFabricApi = false;
                if (req.status == Catalog::Status::Failed) {
                    Notices::add(Notices::Kind::Failed,
                                 I18n::trf("ui.instances.new.fabric_api_check_failed", req.error), 5000);
                    return;
                }
                std::string problem = Catalog::fabricApiProblem(req, chosen.at(loader_type::fabric));
                if (!problem.empty()) {
                    Notices::add(Notices::Kind::Info,
                                 I18n::trf("ui.instances.new.fabric_api_incompatible", latest->version, problem), 6000);
                    return;
                }
                selection.select(loader_type::fabric_api, latest->version);
                automaticFabricApi = latest->version;
            }

            void refreshPickView() {
                const Catalog::Versions& all = Catalog::minecraft();
                const std::string filter = trimmed(gameSearch->GetText());
                LiveForm::Rows rows;
                std::vector<std::string> keys;
                for (const auto& v : all.list) {
                    if (matchesGameKind(v) && !v.id.empty() && blb::icontains(v.id, filter)) {
                        rows.push_back({Platform::widen(v.id), gameKindLabel(v),
                                        Platform::widen(v.release_time.substr(0, 10))});
                        keys.push_back(v.id);
                    }
                }
                const size_t count = rows.size();
                const bool failed = all.list.empty() && all.status == Catalog::Status::Failed;
                const std::wstring emptyMsg = failed ? I18n::trwf("ui.instances.new.versions_failed", all.error)
                        : all.list.empty()           ? I18n::trw("ui.instances.new.versions_loading")
                        : !filter.empty()            ? I18n::trwf("ui.instances.new.no_search_results", filter)
                                                     : I18n::trw("ui.instances.new.no_matching_versions");
                gamesList->SetEmptyText(emptyMsg);
                LiveForm::fill(*gamesList, shownGames, gameKeys, std::move(rows), std::move(keys));
                if (gamesList->GetSelectedRow() < 0 && !gameKeys.empty()) {
                    gamesList->SetSelectedRow(0);
                }
                if (gamesRetryBtn->IsVisible() != failed) {
                    gamesRetryBtn->SetVisible(failed);
                    layoutAll();
                }
                folderBtn->SetEnabled(!Instances::importing());
                pickStatus->SetCaption(
                        count > 0 ? I18n::trwf(count == 1 ? I18n::key("instances.mod_manager.view_version_count_one")
                                                          : I18n::key("instances.mod_manager.view_version_count"),
                                               count)
                                  : L"");
                nextBtn->SetEnabled(!selectedGameKey().empty());
            }

            void refreshSetupView() {
                const bool pack = modpack.has_value();
                const bool multimc = pack && modpack->pack.multimc;
                setupTitle->SetCaption(multimc ? I18n::trw("ui.instances.new.import_mmc_title")
                                       : pack  ? I18n::trw("ui.instances.new.install_modpack_title")
                                               : I18n::trwf("ui.instances.new.create_version_title", minecraft));
                loadersRefreshBtn->SetVisible(!pack);

                std::vector<std::wstring> places;
                std::vector<std::string> nextPlaceKeys;
                const Instances::Source* dest = targetSource();
                int selPlace = -1;
                for (const auto& src : Instances::sources()) {
                    places.push_back(Platform::widen(src.label));
                    nextPlaceKeys.push_back(src.key);
                    if (dest && src.key == dest->key) selPlace = (int) nextPlaceKeys.size() - 1;
                }
                if (places != shownPlaces || nextPlaceKeys != placeKeys) {
                    shownPlaces = places;
                    placeKeys = std::move(nextPlaceKeys);
                    placeCombo->SetItems(places);
                }
                if (selPlace >= 0 && placeCombo->GetSelectedIndex() != selPlace) {
                    placeCombo->SetSelectedIndex(selPlace);
                }
                const bool choosePlace = Instances::soleSource() == nullptr;
                placeLabel->SetVisible(choosePlace);
                placeCombo->SetVisible(choosePlace);

                std::vector<std::pair<std::wstring, std::wstring>> info;
                if (pack) {
                    std::string names;
                    const std::string sep(I18n::tr("common.list_separator"));
                    for (const std::string& l : modpack->loaders) {
                        if (!names.empty()) names += sep;
                        names += l;
                    }
                    info = {{I18n::trw(multimc ? I18n::key("ui.instances.new.mmc_instance")
                                               : I18n::key("instances.installer.part_modpack")),
                             Platform::widen(modpack->title)},
                            {I18n::trw("common.version"), Platform::widen(modpack->version)},
                            {I18n::trw("ui.instances.new.game_version"),
                             minecraft.empty() ? I18n::trw("instances.modpack_setup.unknown_version")
                                               : L"Minecraft " + Platform::widen(minecraft)},
                            {I18n::trw("ui.instances.new.loaders"),
                             names.empty() ? I18n::trw("common.none") : Platform::widen(names)}};
                    rowTypes.clear();
                    for (auto& r : loaderRows) {
                        r.name->SetVisible(false);
                        r.combo->SetVisible(false);
                        r.note->SetVisible(false);
                    }
                } else {
                    info = {{L"Minecraft", Platform::widen(minecraft)}};
                    refreshLoaders();
                }
                for (int i = 0; i < 4; ++i) {
                    const bool vis = i < (int) info.size();
                    infoKeys[i]->SetVisible(vis);
                    infoVals[i]->SetVisible(vis);
                    if (vis) {
                        infoKeys[i]->SetCaption(info[i].first);
                        infoVals[i]->SetCaption(info[i].second);
                    }
                }

                std::wstring generated = Platform::widen(generatedName());
                if (nameEdit->GetText() == nameShown && generated != nameShown) {
                    nameEdit->SetText(generated);
                }
                nameShown = generated;
                updateSetupValidation();

                const int rowsCount = pack ? (int) info.size() : (int) rowTypes.size();
                if (rowsCount != lastSetupRows || pack != lastSetupPack || choosePlace != lastChoosePlace) {
                    lastSetupRows = rowsCount;
                    lastSetupPack = pack;
                    lastChoosePlace = choosePlace;
                    layoutSetupScroll();
                }
            }

            void refreshLoaders() {
                auto choices = selection.choices();
                if (choices.size() > MAX_LOADER_ROWS) choices.resize(MAX_LOADER_ROWS);
                std::vector<loader_type> nextTypes;
                nextTypes.reserve(choices.size());
                for (const auto& c : choices) nextTypes.push_back(c.type);
                if (rowTypes != nextTypes) {
                    rowTypes = std::move(nextTypes);
                    rowVersions.assign(rowTypes.size(), {});
                    for (auto& r : loaderRows) r.shownOptions.clear();
                }
                auto labelOfRelated = [](const std::string& coreName) {
                    if (auto t = blb::install::parse_loader_type(coreName)) return Installer::loaderName(*t);
                    return coreName;
                };
                const auto& chosen = selection.chosen();
                for (int i = 0; i < MAX_LOADER_ROWS; ++i) {
                    auto& r = loaderRows[i];
                    const bool active = i < (int) choices.size();
                    r.name->SetVisible(active);
                    r.combo->SetVisible(active);
                    r.note->SetVisible(active);
                    if (!active) continue;

                    const blb::instance::loader_choice& choice = choices[i];
                    loader_type type = choice.type;
                    r.name->SetCaption(Platform::widen(Installer::loaderName(type)));

                    auto pickedIt = chosen.find(type);
                    const bool isPicked = pickedIt != chosen.end();
                    const std::string pickedVer = isPicked ? pickedIt->second : std::string();
                    const bool available = choice.state == blb::instance::choice_state::available;

                    std::wstring note;
                    std::vector<std::wstring> options{I18n::trw("common.not_selected")};
                    std::vector<std::string> vers;
                    int selIdx = 0;
                    bool usable = false;
                    if (isPicked || available) {
                        const Catalog::LoaderVersions& list = Catalog::loader(type, minecraft);
                        for (const auto& v : list.list) {
                            std::wstring lbl = Platform::widen(v.version);
                            if (v.stable && vers.empty()) {
                                lbl = I18n::trwf("ui.instances.new.loader_latest", v.version);
                            }
                            vers.push_back(v.version);
                            options.push_back(std::move(lbl));
                            if (v.version == pickedVer) selIdx = (int) vers.size();
                        }
                        if (isPicked && selIdx == 0) {
                            vers.insert(vers.begin(), pickedVer);
                            options.insert(options.begin() + 1, Platform::widen(pickedVer));
                            selIdx = 1;
                        }
                        usable = options.size() > 1;
                        if (!isPicked && list.list.empty()) {
                            if (list.status == Catalog::Status::Loading) {
                                note = I18n::trw("ui.instances.new.loader_loading");
                            } else if (list.status == Catalog::Status::Failed) {
                                note = I18n::trw("ui.instances.new.loader_failed");
                            } else {
                                note = I18n::trw("ui.instances.new.loader_unsupported");
                            }
                        }
                    } else if (choice.state == blb::instance::choice_state::incompatible) {
                        note = I18n::trwf("ui.instances.new.loader_incompatible", labelOfRelated(choice.related));
                    } else if (choice.state == blb::instance::choice_state::requires_loader) {
                        note = I18n::trwf("ui.instances.new.loader_requires", labelOfRelated(choice.related));
                    }
                    r.note->SetCaption(note);
                    rowVersions[i] = std::move(vers);
                    if (options != r.shownOptions) {
                        suppressLoaderEvent = true;
                        r.shownOptions = options;
                        r.combo->SetItems(options);
                        suppressLoaderEvent = false;
                    }
                    if (r.combo->GetSelectedIndex() != selIdx) {
                        suppressLoaderEvent = true;
                        r.combo->SetSelectedIndex(selIdx);
                        suppressLoaderEvent = false;
                    }
                    r.combo->SetEnabled(usable);
                }
            }

            void updateSetupValidation() {
                const bool pack = modpack.has_value();
                const bool multimc = pack && modpack->pack.multimc;
                const Instances::Source* dest = targetSource();
                std::string problem = dest == nullptr ? std::string(I18n::tr("ui.instances.new.no_game_dir"))
                        : multimc                     ? Instances::checkId(dest->key, trimmed(nameEdit->GetText()))
                                                      : Instances::checkInstallId(dest->key, trimmed(nameEdit->GetText()));
                if (!problem.empty()) {
                    setupStatus->SetTextColor(DANGER);
                    setupStatus->SetCaption(Platform::widen(problem));
                } else if (autoFabricApi) {
                    setupStatus->SetTextColor(MUTED);
                    setupStatus->SetCaption(I18n::trw(fabricApiRequested
                                                              ? I18n::key("ui.instances.new.checking_fabric_api")
                                                              : I18n::key("ui.instances.new.fetching_fabric_api")));
                } else {
                    setupStatus->SetTextColor(MUTED);
                    setupStatus->SetCaption(L"");
                }
                installBtn->SetEnabled(problem.empty() && !Installer::running());
            }

            void startInstall() {
                const Instances::Source* dest = targetSource();
                if (!dest || Installer::running()) return;
                std::string name = trimmed(nameEdit->GetText());
                if (modpack) {
                    Installer::startModpack(dest->key, modpack->pack, name);
                } else {
                    Installer::start(dest->key, minecraft, selection.requests(),
                                     name == generatedName() ? std::string() : name);
                }
                Refresh();
            }

            bool progressActive() const { return Installer::running() || ended; }

            void refreshProgressState() {
                if (Installer::running()) {
                    watching = true;
                    ended = false;
                    cancelled = false;
                    savedParts = Installer::parts();
                    savedActivity = Installer::activity();
                    savedElapsed = Installer::elapsed();
                    savedError.clear();
                } else if (watching) {
                    watching = false;
                    ended = true;
                    savedParts = Installer::parts();
                    savedError = Installer::lastError();
                }
            }

            bool progressSucceeded() const { return ended && !cancelled && savedError.empty(); }

            void refreshProgressView() {
                std::wstring headline;
                if (ended) {
                    headline = cancelled            ? I18n::trw("ui.exui.downloads.progress.install_cancelled")
                            : !savedError.empty()   ? Platform::widen(savedError)
                                                    : I18n::trw("ui.downloads.transfers.completed");
                    activityLabel->SetTextColor(!savedError.empty() && !cancelled ? DANGER : 0xE6000000);
                } else {
                    headline = Platform::widen(savedActivity);
                    activityLabel->SetTextColor(0xE6000000);
                }
                activityLabel->SetCaption(headline);
                elapsedLabel->SetCaption(I18n::trwf("ui.exui.downloads.progress.elapsed",
                                                    Platform::narrow(DownloadUi::formatDuration(savedElapsed))));

                float frac = Installer::running() ? Installer::progress() : (progressSucceeded() ? 1.0f : 0.0f);
                progressBar->SetPosition(std::clamp((int) std::lround(frac * 1000.0f), 0, 1000));

                LiveForm::Rows rows;
                for (const auto& part : savedParts) {
                    std::wstring detail = Platform::widen(part.detail);
                    if (part.status == Installer::Part::Status::Running && part.fraction >= 0.0f) {
                        detail += L" (" + std::to_wstring((int) std::lround(part.fraction * 100.0f)) + L"%)";
                    }
                    rows.push_back({Platform::widen(part.label), partStatusText(part.status), std::move(detail)});
                }
                LiveForm::fill(*partsList, shownParts, std::move(rows));
                finishBtn->SetCaption(I18n::trw(!ended                ? I18n::key("common.cancel")
                                                : progressSucceeded() ? I18n::key("instances.installer.detail_done")
                                                                      : I18n::key("common.back")));
            }

            void onFinishClick() {
                if (!ended) {
                    cancelled = true;
                    Installer::cancel();
                    return;
                }
                if (progressSucceeded()) {
                    settingUp = false;
                    modpack.reset();
                }
                ended = false;
                cancelled = false;
                savedParts.clear();
                shownParts.clear();
                Refresh();
            }

            void layoutSetupScroll() {
                using exui::Layout;
                const bool pack = modpack.has_value();
                const bool choosePlace = Instances::soleSource() == nullptr;
                const int labelW = 104;
                std::vector<Layout> rows;
                rows.push_back(Layout::Row({{*nameLabel, labelW, 26, Layout::Align::Center}, {*nameEdit, 280, 26}}, 8,
                                           28));
                if (choosePlace) {
                    rows.push_back(Layout::Row(
                            {{*placeLabel, labelW, 26, Layout::Align::Center}, {*placeCombo, 280, 26}}, 8, 28));
                }
                const int infoCount = pack ? 4 : 1;
                for (int i = 0; i < infoCount; ++i) {
                    rows.push_back(Layout::Row(
                            {{*infoKeys[i], labelW, 24, Layout::Align::Center}, {*infoVals[i], 0, 24}}, 8, 26));
                }
                if (!pack) {
                    for (size_t i = 0; i < rowTypes.size() && i < MAX_LOADER_ROWS; ++i) {
                        auto& r = loaderRows[i];
                        rows.push_back(Layout::Row({{*r.name, labelW, 26, Layout::Align::Center},
                                                    {*r.combo, 220, 26},
                                                    {*r.note, 0, 26, Layout::Align::Center}},
                                                   8, 30));
                    }
                }
                setupScroll->SetContentLayout(Layout::Column(std::move(rows), 8), {4, 6, 4, 12});
            }

            void layoutAll() {
                const int w = GetWidth(), h = GetHeight();
                if (w <= 0 || h <= 0) return;
                pickPanel->SetBounds(0, 0, w, h);
                setupPanel->SetBounds(0, 0, w, h);
                progressPanel->SetBounds(0, 0, w, h);

                const int pad = 12;
                const int innerW = std::max(200, w - pad * 2);

                // Pick view layout
                const int importW = DownloadUi::measureBtn(importBtn, 92);
                const int refreshW = DownloadUi::measureBtn(gameRefreshBtn, 68);
                const int searchW = std::max(140, innerW - importW - refreshW - 12);
                gameSearch->SetBounds(pad, pad, searchW, 28);
                importBtn->SetBounds(pad + searchW + 6, pad, importW, 28);
                gameRefreshBtn->SetBounds(pad + searchW + 6 + importW + 6, pad, refreshW, 28);

                auto chkW = [](const exui::CheckBox* c, int minW) {
                    return std::max(minW, (int) std::ceil(exui::widget_detail::UnboundedTextWidth(*c)) + 30);
                };
                int cx = pad;
                const int cy = pad + 34;
                for (auto* chk : {relCheck, snapCheck, aprilCheck, oldCheck}) {
                    const int cw = chkW(chk, 72);
                    chk->SetBounds(cx, cy, cw, 24);
                    cx += cw + 10;
                }

                const int bottomY = h - pad - 28;
                const int listY = cy + 30;
                const int listH = std::max(100, bottomY - listY - 10);
                gamesList->SetBounds(pad, listY, innerW, listH);
                const int colAvail = std::max(180, innerW - 22);
                const int colDate = 110;
                const int colType = 110;
                gamesList->SetColumnWidth(0, std::max(120, colAvail - colType - colDate));
                gamesList->SetColumnWidth(1, colType);
                gamesList->SetColumnWidth(2, colDate);

                const int nextW = DownloadUi::measureBtn(nextBtn, 86);
                const int folderW = DownloadUi::measureBtn(folderBtn, 120);
                const int retryW = DownloadUi::measureBtn(gamesRetryBtn, 68);
                const int folderX = w - pad - nextW - 8 - folderW;
                nextBtn->SetBounds(w - pad - nextW, bottomY, nextW, 28);
                folderBtn->SetBounds(folderX, bottomY, folderW, 28);
                gamesRetryBtn->SetBounds(folderX - 8 - retryW, bottomY, retryW, 28);
                const int statusEnd = gamesRetryBtn->IsVisible() ? gamesRetryBtn->GetX() : folderX;
                pickStatus->SetBounds(pad, bottomY, std::max(0, statusEnd - pad - 12), 28);

                // Setup view layout
                const int backW = DownloadUi::measureBtn(setupBackBtn, 68);
                const int lRefW = DownloadUi::measureBtn(loadersRefreshBtn, 110);
                setupBackBtn->SetBounds(pad, pad, backW, 28);
                loadersRefreshBtn->SetBounds(w - pad - lRefW, pad, lRefW, 28);
                setupTitle->SetBounds(pad + backW + 10, pad, std::max(100, innerW - backW - lRefW - 20), 28);

                const int scrollY = pad + 36;
                const int scrollH = std::max(100, bottomY - scrollY - 10);
                setupScroll->SetBounds(pad, scrollY, innerW, scrollH);

                const int instW = DownloadUi::measureBtn(installBtn, 88);
                installBtn->SetBounds(w - pad - instW, bottomY, instW, 28);
                setupStatus->SetBounds(pad, bottomY, std::max(80, innerW - instW - 12), 28);

                // Progress view layout
                activityLabel->SetBounds(pad, pad, std::max(120, innerW - 130), 24);
                elapsedLabel->SetBounds(w - pad - 124, pad, 124, 24);
                progressBar->SetBounds(pad, pad + 30, innerW, 14);
                const int pListY = pad + 52;
                const int pListH = std::max(100, bottomY - pListY - 10);
                partsList->SetBounds(pad, pListY, innerW, pListH);
                const int pAvail = std::max(200, innerW - 22);
                partsList->SetColumnWidth(0, pAvail * 40 / 100);
                partsList->SetColumnWidth(1, 96);
                partsList->SetColumnWidth(2, std::max(100, pAvail - pAvail * 40 / 100 - 96));
                const int finW = DownloadUi::measureBtn(finishBtn, 86);
                finishBtn->SetBounds(w - pad - finW, bottomY, finW, 28);
            }
        };
    } // namespace

    std::shared_ptr<NewInstanceDownloadPanel> createDownloadNewInstancePanel() {
        return std::make_shared<DownloadNewInstancePanelImpl>();
    }
} // namespace ForgottenMelody
