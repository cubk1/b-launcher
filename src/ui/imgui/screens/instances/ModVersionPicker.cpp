#include "ui/imgui/screens/instances/ModVersionPicker.h"
#include "app/instances/ModManager.h"
#include "ui/imgui/screens/downloads/SourceMarks.h"
#include "ui/imgui/screens/shell/Dialog.h"
#include "ui/imgui/screens/shell/Page.h"

#include "ui/imgui/panel/NewUi.h"
#include "ui/imgui/panel/UiCommon.h"
#include "ui/imgui/panel/UiFont.h"
#include "ui/imgui/panel/UiInput.h"
#include "ui/imgui/panel/UiRender.h"
#include "ui/imgui/panel/UiState.h"
#include "ui/imgui/panel/UiTheme.h"
#include "ui/imgui/panel/UiWidgets.h"
#include "ui/imgui/value/Bind.h"
#include "ui/imgui/widget/TextFieldWidget.h"

#include <core/base/i18n.hpp>
#include <core/base/strings.hpp>

#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace ModVersionPicker {

    namespace blb = b_launcher_base;

    namespace {
        constexpr float DIALOG_W = 480.0f;
        constexpr float DIALOG_H = 460.0f;
        constexpr float PAD = 20.0f;
        constexpr float ROW = 34.0f;
        constexpr float SEGMENT = 30.0f;
        constexpr float SWITCH_W = SEGMENT * 2.0f;
        const char* const DIALOG = "mods#versions";

        struct Search {
            std::string owner;
            std::string text;
            std::shared_ptr<TextBinding> binding;
            std::filesystem::path file;
            std::optional<Addons::Source> source;
        };

        std::map<std::string, Search> searches;
        std::string pickerKey;
        std::filesystem::path pickerFile;

        Search& searchOf(const std::string& id) {
            auto found = searches.find(id);
            if (found != searches.end()) {
                return found->second;
            }
            Search& entry = searches[id];
            entry.owner = id + "#search";
            entry.binding = std::make_shared<TextBinding>(
                    entry.owner, [id] { return searches[id].text; },
                    [id](const std::string& text) { searches[id].text = text; }, "");
            entry.binding->hintKey("ui.versions.search_hint");
            entry.binding->limit = 40;
            return entry;
        }

        uint32_t tint(uint32_t ink) {
            return (ink & 0x00FFFFFFu) | 0x2E000000u;
        }

        uint32_t warningInk() {
            return UiTheme::warningInk();
        }

        float pillWidth(const std::string& text) {
            return UiFont::width(text, UiFont::MEDIUM, UiWidgets::TEXT_SMALL) + 12.0f;
        }

        float pill(const std::string& text, float x, float cy, uint32_t fill, uint32_t ink) {
            float w = pillWidth(text);
            UiRender::roundRect(x, cy - 9.0f, w, 18.0f, 6.0f, fill);
            UiRender::textY(text, x + 6.0f, cy - 9.0f, 18.0f, ink, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            return w;
        }

        void message(const std::string& text, float x, float y, float w, bool loading) {
            std::string fitted = UiFont::fitEnd(text, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, w - 40.0f);
            float textW = UiFont::width(fitted, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            float lead = loading ? 24.0f : 0.0f;
            float left = x + (w - textW - lead) * 0.5f;
            if (loading) {
                Page::spinner(left + 8.0f, y + 12.0f, 8.0f, UiTheme::accent());
            }
            UiRender::textY(fitted, left + lead, y, 24.0f, UiTheme::textMuted(), UiFont::MEDIUM,
                            UiWidgets::TEXT_CONTROL);
        }

        Addons::Source sourceFor(const std::string& key, const Mods::Mod& mod, Search& search) {
            if (search.file != mod.info.file) {
                search.file = mod.info.file;
                search.source.reset();
            }
            return search.source ? *search.source : ModManager::preferredSource(key, mod);
        }

        void sourceSwitch(Search& search, Addons::Source active, float x, float y, bool blocked) {
            UiRender::roundRect(x, y, SWITCH_W, Page::FIELD_H, 7.0f, UiTheme::surfaceRaised());
            const Addons::Source options[] = {Addons::Source::Modrinth, Addons::Source::CurseForge};
            for (int i = 0; i < 2; i++) {
                Addons::Source option = options[i];
                float segmentX = x + (float) i * SEGMENT;
                bool chosen = option == active;
                bool hovered = !blocked && NewUi::hit(segmentX, y, SEGMENT, Page::FIELD_H);
                if (chosen) {
                    UiRender::roundRect(segmentX + 2.0f, y + 2.0f, SEGMENT - 4.0f, Page::FIELD_H - 4.0f, 5.0f,
                                        UiTheme::surface());
                    UiRender::outline(segmentX + 2.0f, y + 2.0f, SEGMENT - 4.0f, Page::FIELD_H - 4.0f, 5.0f,
                                      UiTheme::border(UiTheme::outlineSoft()));
                }
                uint32_t ink = chosen ? UiTheme::accent() : hovered ? UiTheme::textSecondary() : UiTheme::textMuted();
                const float mark = 13.0f;
                SourceMarks::draw(option, segmentX + (SEGMENT - mark) * 0.5f, y + (Page::FIELD_H - mark) * 0.5f, mark,
                                  ink);
                if (hovered) {
                    Page::tooltip(Addons::sourceName(option), segmentX, y, SEGMENT, Page::FIELD_H);
                }
                if (!blocked && NewUi::click(segmentX, y, SEGMENT, Page::FIELD_H)) {
                    search.source = option;
                }
            }
        }

        void body(float x, float y, float w, float h) {
            const Mods::Mod* mod = Mods::find(pickerKey, pickerFile);
            if (mod == nullptr) {
                Dialog::close();
                return;
            }
            const std::string title(I18n::tr("ui.instances.mods.switch_version"));
            UiRender::textY(title, x + PAD, y + 16.0f, 24.0f, UiTheme::textPrimary(), UiFont::MEDIUM, Page::TITLE_SIZE);
            float nameX = x + PAD + UiFont::width(title, UiFont::MEDIUM, Page::TITLE_SIZE) + 10.0f;
            UiRender::textY(UiFont::fitEnd(ModManager::displayName(*mod), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL,
                                           x + w - PAD - nameX),
                            nameX, y + 16.0f, 24.0f, UiTheme::textMuted(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            if (list(DIALOG, pickerKey, *mod, x + PAD, y + 54.0f, w - 2.0f * PAD, h - 54.0f - 14.0f, false)) {
                Dialog::close();
            }
        }
    }

    bool list(const std::string& id, const std::string& key, const Mods::Mod& mod, float x, float y, float w, float h,
              bool blocked) {
        Search& search = searchOf(id);
        std::string query =
                Ui::trim(NewUi::textEditing == search.owner ? UiInput::get(NewUi::INPUT_TEXT) : search.text);
        float top = y + Page::FIELD_H + 8.0f;
        float bottom = y + h;
        float middle = top + (bottom - top) * 0.35f;
        Addons::Source source = sourceFor(key, mod, search);
        auto searchField = [&](float width) {
            float fieldW = width - SWITCH_W - 8.0f;
            TextFieldWidget field(search.binding);
            field.box(x, y, fieldW, Page::FIELD_H).bounds(x, y, fieldW, Page::FIELD_H).block(blocked);
            field.paint();
            sourceSwitch(search, source, x + width - SWITCH_W, y, blocked);
        };

        ModManager::VersionView view = ModManager::versionView(key, mod, source, query);
        if (view.state != ModManager::VersionState::Ready) {
            searchField(w);
            bool failed = view.state == ModManager::VersionState::Failed;
            message(view.message, x, failed ? middle - 18.0f : middle, w, view.loading);
            if (failed) {
                std::string retry(I18n::tr("common.retry"));
                float retryW = Page::buttonWidth(retry, 0xf2f1);
                if (Page::button(id + "#retry", retry, x + (w - retryW) * 0.5f, middle + 14.0f, retryW, false,
                                 blocked, 0xf2f1)) {
                    ModManager::refreshVersions(key, view.projectId);
                }
            }
            return false;
        }
        int count = (int) view.options.size();
        float listW = (float) count * ROW > bottom - top ? w - 10.0f : w;
        searchField(listW);

        Page::Scroll scroll(id + "#scroll", top, bottom, count * ROW, x, listW);
        bool outside = scroll.begin();
        const Addons::Version* picked = nullptr;
        for (int i = 0; i < count; i++) {
            float rowY = top - scroll.offset + i * ROW;
            if (rowY + ROW < top || rowY > bottom) {
                continue;
            }
            const ModManager::VersionOption& option = view.options[i];
            const Addons::Version& version = *option.version;
            bool selected = view.hasStaged ? option.staged : option.installed;
            bool hovered = !outside && !blocked && NewUi::hit(x, rowY, listW, ROW);
            float lit = UiState::motion(id + "#" + version.id, hovered ? 1.0f : 0.0f, 20.0f);
            if (lit > 0.001f) {
                UiRender::roundRect(x, rowY, listW, ROW, 8.0f, UiTheme::overlay(Ui::round(14 * lit)));
            }
            if (selected) {
                UiRender::outline(x, rowY, listW, ROW, 8.0f, UiTheme::accent(), 0xF, 1.4f);
            }
            float cy = rowY + ROW * 0.5f;
            float right = x + listW - 10.0f;
            if (selected) {
                UiWidgets::icon(Ui::glyph(0xf00c), right - 6.0f, cy, UiTheme::accentText(), 11.0f);
                right -= 22.0f;
            }
            float dateW = UiFont::width(option.date, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            UiRender::textY(option.date, right - dateW, rowY, ROW, UiTheme::textMuted(), UiFont::MEDIUM,
                            UiWidgets::TEXT_SMALL);
            float textX = x + 10.0f;
            bool prerelease = option.channel[0] != '\0';
            std::string currentLabel =
                    option.installed ? std::string(I18n::tr("ui.instances.pack_update.current")) : std::string();
            float tagsW = 0.0f;
            if (prerelease) {
                tagsW += pillWidth(option.channel) + 4.0f;
            }
            if (option.installed) {
                tagsW += pillWidth(currentLabel) + 4.0f;
            }
            if (tagsW > 0.0f) {
                tagsW += 4.0f;
            }
            float dateLimit = right - dateW - 12.0f;
            std::string number = UiFont::fitEnd(version.number, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL,
                                                std::max(40.0f, dateLimit - textX - tagsW));
            UiRender::textY(number, textX, rowY, ROW, UiTheme::textPrimary(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            float tagX = textX + UiFont::width(number, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 8.0f;
            if (prerelease && tagX + pillWidth(option.channel) <= dateLimit + 4.0f) {
                tagX += pill(option.channel, tagX, cy, tint(warningInk()), warningInk()) + 4.0f;
            }
            if (option.installed && tagX + pillWidth(currentLabel) <= dateLimit + 4.0f) {
                pill(currentLabel, tagX, cy, UiTheme::surfaceRaised(), UiTheme::textSecondary());
            }
            if (!outside && !blocked && NewUi::click(x, rowY, listW, ROW)) {
                picked = &version;
            }
        }
        scroll.end();
        if (picked == nullptr) {
            return false;
        }
        Addons::Version target = *picked;
        ModManager::stage(key, mod.info.file, target);
        return true;
    }

    void open(const std::string& key, const std::filesystem::path& file) {
        pickerKey = key;
        pickerFile = file;
        Dialog::open(DIALOG, DIALOG_W, DIALOG_H, body);
    }
}
