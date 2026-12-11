#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "ui/exui/windows/DeleteConfirm.h"
#include "app/instances/Instances.h"
#include "app/system/Platform.h"
#include "ui/exui/windows/Dialogs.h"

#include <core/base/i18n.hpp>

#include <algorithm>
#include <cstdio>

namespace ForgottenMelody {

    namespace {
        std::string neighbourOf(const std::string& key) {
            const auto& list = Instances::list();
            for (size_t i = 0; i < list.size(); ++i) {
                if (list[i].key == key) {
                    if (i + 1 < list.size()) return list[i + 1].key;
                    if (i > 0) return list[i - 1].key;
                    return {};
                }
            }
            return {};
        }

        std::wstring dependentsNote(const std::string& key) {
            std::vector<std::string> children = Instances::dependents(key);
            if (children.empty()) return {};
            std::string list;
            const std::string_view sep = I18n::tr("common.list_separator");
            for (const std::string& child : children) {
                if (!list.empty()) list.append(sep);
                list += child;
            }
            return I18n::trwf(children.size() == 1 ? I18n::key("ui.instances.page.dependents_note_one")
                                                   : I18n::key("ui.instances.page.dependents_note"),
                              children.size(), list);
        }

        std::wstring recycleLimitNote(bool tooLarge, const std::filesystem::path& path) {
            if (!tooLarge) return {};
            Deletion::Space space = Deletion::space(path);
            if (space.limitBytes == 0) return {};
            return I18n::trwf("ui.instances.delete.recycle_limit", formatBytesShort(space.limitBytes));
        }

        void appendLine(std::wstring& out, const std::wstring& line) {
            if (line.empty()) return;
            if (!out.empty()) out += L"\n";
            out += line;
        }
    } // namespace

    std::string formatBytesShort(uint64_t value) {
        static constexpr const char* UNITS[] = {"B", "KB", "MB", "GB", "TB"};
        double shown = static_cast<double>(value);
        int unit = 0;
        while (shown >= 1024.0 && unit < 4) {
            shown /= 1024.0;
            ++unit;
        }
        char text[32];
        std::snprintf(text, sizeof(text), unit == 0 ? "%.0f %s" : "%.1f %s", shown, UNITS[unit]);
        return text;
    }

    void deleteInstanceWithConfirm(HWND parent, const std::string& key, std::function<void(bool removed)> done) {
        const Instances::Entry* found = Instances::find(key);
        if (found == nullptr) {
            if (done) done(false);
            return;
        }
        const std::string name = found->info.id;
        const std::filesystem::path folder = found->info.directory;
        const std::string neighbour = neighbourOf(key);
        const bool wasCurrent = Instances::selected() == key;
        const std::wstring depNote = dependentsNote(key);

        auto settled = [neighbour, wasCurrent, done](bool removed) {
            if (removed && wasCurrent) {
                Instances::select(neighbour);
            }
            if (done) done(removed);
        };

        if (Deletion::mode() == Deletion::Mode::Permanent) {
            std::wstring body = I18n::trwf("ui.instances.delete.instance_lead", name);
            appendLine(body, I18n::trw("ui.instances.delete.permanent_detail"));
            appendLine(body, depNote);
            if (message(parent, body, I18n::trw("ui.instances.delete.instance_title"), exui::MsgBoxButtons::OkCancel,
                        {I18n::trw("common.cancel"), I18n::trw("ui.instances.delete.permanent_button")}) != 0) {
                if (done) done(false);
                return;
            }
            Instances::removePermanent(key, [settled](const std::string& error) { settled(error.empty()); });
            return;
        }

        // Recycle mode: confirm first, then recycle with permanent fallback if refused.
        std::wstring question = I18n::trwf("ui.exui.instances.delete_confirm", name);
        appendLine(question, depNote);
        if (message(parent, question, I18n::trw("ui.exui.instances.title"), exui::MsgBoxButtons::OkCancel,
                    {I18n::trw("common.cancel"), I18n::trw("common.delete")}) != 0) {
            if (done) done(false);
            return;
        }

        Instances::removeToRecycle(key, [parent, key, name, folder, depNote, settled](const Instances::Removal& removal) {
            if (removal.ok) {
                settled(true);
                return;
            }
            if (removal.needsPermanent) {
                std::wstring body = I18n::trwf("ui.instances.delete.recycle_failed_lead", name);
                appendLine(body, I18n::trwf("ui.instances.delete.note_sentence", removal.reason));
                appendLine(body, recycleLimitNote(removal.tooLarge, folder));
                appendLine(body, depNote);
                appendLine(body, I18n::trw("ui.instances.delete.recycle_failed_detail"));
                HWND owner = modalWindow(parent);
                if (message(owner, body, I18n::trw("ui.instances.delete.recycle_failed_title"),
                            exui::MsgBoxButtons::OkCancel,
                            {I18n::trw("common.cancel"), I18n::trw("ui.instances.delete.permanent_button")}) == 0) {
                    Instances::removePermanent(key, [settled](const std::string& error) { settled(error.empty()); });
                    return;
                }
            }
            settled(false);
        });
    }

    bool deleteResourcesWithConfirm(
            HWND parent, const std::wstring& dialogTitle, const std::vector<ResourceDeleteItem>& items,
            const std::function<Deletion::Outcome(const std::filesystem::path&, bool permanently)>& erase) {
        if (items.empty() || !erase) return false;

        const bool permanentMode = Deletion::mode() == Deletion::Mode::Permanent;
        if (permanentMode) {
            if (Deletion::confirmPermanent()) {
                std::wstring body;
                if (items.size() == 1) {
                    body = I18n::trwf("ui.instances.delete.file_lead", items.front().displayName);
                } else {
                    body = I18n::trwf("ui.exui.workbench.delete_permanent_many", items.size());
                }
                appendLine(body, I18n::trw("ui.instances.delete.permanent_detail"));
                if (message(parent, body, I18n::trw("ui.instances.delete.file_title"), exui::MsgBoxButtons::OkCancel,
                            {I18n::trw("common.cancel"), I18n::trw("ui.instances.delete.permanent_button")}) != 0) {
                    return false;
                }
            }
            bool anyDeleted = false;
            for (const auto& item : items) {
                Deletion::Outcome outcome = erase(item.path, true);
                if (outcome.ok) {
                    anyDeleted = true;
                } else {
                    message(parent, I18n::trwf("ui.instances.delete.delete_failed", item.displayName, outcome.reason),
                            dialogTitle);
                }
            }
            return anyDeleted;
        }

        // Recycle mode: try recycling each item; collect any that need permanent fallback into one prompt.
        struct Fallback {
            ResourceDeleteItem item;
            std::string reason;
            bool tooLarge = false;
        };
        bool anyDeleted = false;
        std::vector<Fallback> fallbacks;
        for (const auto& item : items) {
            Deletion::Outcome outcome = erase(item.path, false);
            if (outcome.ok) {
                anyDeleted = true;
            } else if (outcome.needsPermanent) {
                fallbacks.push_back({item, outcome.reason, outcome.tooLarge});
            } else {
                message(parent, I18n::trwf("ui.instances.delete.delete_failed", item.displayName, outcome.reason),
                        dialogTitle);
            }
        }
        if (fallbacks.empty()) return anyDeleted;

        std::wstring body;
        if (fallbacks.size() == 1) {
            body = I18n::trwf("ui.instances.delete.recycle_failed_lead", fallbacks.front().item.displayName);
            appendLine(body, I18n::trwf("ui.instances.delete.note_sentence", fallbacks.front().reason));
            appendLine(body, recycleLimitNote(fallbacks.front().tooLarge, fallbacks.front().item.path));
        } else {
            body = I18n::trwf("ui.exui.workbench.recycle_failed_many", fallbacks.size());
            appendLine(body, I18n::trwf("ui.instances.delete.note_sentence", fallbacks.front().reason));
            appendLine(body, recycleLimitNote(fallbacks.front().tooLarge, fallbacks.front().item.path));
        }
        appendLine(body, I18n::trw("ui.instances.delete.recycle_failed_detail"));
        if (message(parent, body, I18n::trw("ui.instances.delete.recycle_failed_title"), exui::MsgBoxButtons::OkCancel,
                    {I18n::trw("common.cancel"), I18n::trw("ui.instances.delete.permanent_button")}) == 0) {
            for (const auto& fb : fallbacks) {
                Deletion::Outcome outcome = erase(fb.item.path, true);
                if (outcome.ok) {
                    anyDeleted = true;
                } else {
                    message(parent, I18n::trwf("ui.instances.delete.delete_failed", fb.item.displayName, outcome.reason),
                            dialogTitle);
                }
            }
        }
        return anyDeleted;
    }
}
