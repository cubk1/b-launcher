#pragma once

#include "ui/imgui/panel/UiPageTransition.h"
#include "ui/imgui/screens/shell/MainWindow.h"
#include "ui/imgui/screens/shell/ShellLayout.h"

#include <core/base/i18n.hpp>

#include <string>
#include <string_view>
#include <vector>

namespace MainWindow::detail {

    inline constexpr float ITEM_X = 8.0f;
    inline constexpr float ICON_CENTER = 16.0f;
    inline constexpr float LABEL_X = 31.0f;

    inline constexpr int PAGE_HOME = 0;
    inline constexpr int PAGE_NEW_INSTANCE = 1000;
    inline constexpr int PAGE_SETTINGS = 1001;
    inline constexpr int PAGE_ACCOUNTS = 1002;
    inline constexpr int PAGE_DOWNLOADS = 1003;
    inline constexpr int PAGE_EDIT_LOADERS = 1004;
    inline constexpr int PAGE_MULTIPLAYER = 1005;
    inline constexpr int PAGE_VERSIONS = 1006;
    inline constexpr int PAGE_TRANSFERS = 1007;
    inline constexpr int INSTANCE_PAGES = 10000;

    struct DestinationLabel {
        I18n::key_id key;

        constexpr DestinationLabel(I18n::key_id id) noexcept : key(id) {}

        operator const char*() const noexcept {
            std::string_view text = I18n::tr(key);
            return text.empty() ? "" : text.data();
        }

        operator std::string() const {
            return std::string(I18n::tr(key));
        }
    };

    struct Destination {
        const char* id;
        int glyph;
        DestinationLabel label;
        int page;
    };

    struct ScrollSnapshot {
        float scroll = 0.0f;
        float smooth = 0.0f;
        bool restored = false;
    };

    extern PageTransition pages;
    extern float layoutWidth;
    extern float layoutHeight;
    extern bool layoutMaximized;
    extern ShellLayout::Spec spec;
    extern bool topbarShown;
    extern bool launchColumn;
    extern float titleH;
    extern float openW;
    extern float openItemW;
    extern float fold;
    extern float sideW;
    extern float itemW;
    extern float searchY;
    extern float listTop;
    extern float fullListW;
    extern float listW;
    extern bool previewing;
    extern std::vector<Rect> titleControls;

    // MainWindow.cpp
    extern const Destination HOME_DESTINATION;
    int pageOf(const std::string& id);
    std::vector<const Destination*> shownDestinations();
    std::string destinationNote(int page);
    void arrive(int page, int from);
    void drawHome();

    // MainWindowSidebar.cpp
    void countFrame();
    std::string brandText();
    float brandTextX();
    void brand(float room);
    void unfold();
    void handleSearchShortcut();
    void drawSidebar();
    ScrollSnapshot saveScroll();
    void restoreScroll(const ScrollSnapshot& snapshot);

    // MainWindowChrome.cpp
    void drawTopbar();
    void drawFrame(float outer);
    void drawDecorations(bool above, float outer);
    void drawWindowButtons(bool interactive);
}
