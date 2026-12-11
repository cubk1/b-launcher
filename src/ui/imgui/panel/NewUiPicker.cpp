#include "NewUi.h"
#include "UiCommon.h"
#include "UiFont.h"
#include "UiInput.h"
#include "UiRender.h"
#include "UiState.h"
#include "UiTheme.h"
#include "UiWidgets.h"
#include "../menu/ContextMenu.h"
#include "../menu/MenuItems.h"
#include "../overlay/UiOverlays.h"
#include "../widget/ColorPickerWidget.h"

#include <core/base/i18n.hpp>

#include <algorithm>
#include <cmath>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace NewUi {

    namespace {
        ContextMenu swatchContextMenuInstance("swatchMenu");
        ContextMenu pickerModeMenuInstance("pickerMode");
        ContextMenu contextMenuInstance("contextMenu");
    }

    ContextMenu& swatchContextMenu = swatchContextMenuInstance;
    ContextMenu& pickerModeMenu = pickerModeMenuInstance;
    ContextMenu& contextMenu = contextMenuInstance;

    void beginColorEdit(const std::shared_ptr<ColorValue>& color, int cell, const std::string& value) {
        commitColorEdit();
        colorEditing = color->owner;
        colorEditValue = color;
        colorEditingCell = cell;
        UiInput::set(INPUT_COLOR, value);
        UiInput::focus(INPUT_COLOR, cell == 0 ? 8 : 3);
        UiInput::select(INPUT_COLOR, value);
    }

    void cancelColorEdit() {
        colorEditing.clear();
        colorEditValue = nullptr;
        colorEditingCell = -1;
        UiInput::set(INPUT_COLOR, "");
        if (UiInput::isFocused(INPUT_COLOR)) {
            UiInput::blur();
        }
    }

    void commitColorEdit() {
        std::shared_ptr<ColorValue> color = colorEditValue;
        int cell = colorEditingCell;
        std::string text = Ui::trim(UiInput::get(INPUT_COLOR));
        cancelColorEdit();
        if (color == nullptr || text.empty() || !color->available()) {
            return;
        }
        uint32_t argb = color->get();
        if (cell == 0) {
            std::string hex = text.starts_with("#") ? text.substr(1) : text;
            long long parsed = 0;
            if (Ui::parseHex(hex, parsed)) {
                color->set(hex.size() <= 6 ? (uint32_t) (0xFF000000LL | parsed) : (uint32_t) parsed);
            }
            return;
        }
        int value = 0;
        if (!Ui::parseInt(text, value)) {
            return;
        }
        int alpha = (argb >> 24) & 0xFF;
        if (pickerMode == 1) {
            int r = (argb >> 16) & 0xFF;
            int g = (argb >> 8) & 0xFF;
            int b = argb & 0xFF;
            int clamped = std::max(0, std::min(255, value));
            if (cell == 1) r = clamped;
            if (cell == 2) g = clamped;
            if (cell == 3) b = clamped;
            if (cell == 4) alpha = clamped;
            color->set(((uint32_t) alpha << 24) | ((uint32_t) r << 16) | ((uint32_t) g << 8) | (uint32_t) b);
            return;
        }
        float hsb[3];
        Ui::rgbToHsb((argb >> 16) & 0xFF, (argb >> 8) & 0xFF, argb & 0xFF, hsb);
        if (cell == 1) hsb[0] = std::max(0, std::min(360, value)) / 360.0f;
        if (cell == 2) hsb[1] = std::max(0, std::min(100, value)) / 100.0f;
        if (cell == 3) hsb[2] = std::max(0, std::min(100, value)) / 100.0f;
        if (cell == 4) alpha = std::max(0, std::min(255, value));
        color->set(((uint32_t) alpha << 24) | (Ui::hsbToRgb(hsb[0], hsb[1], hsb[2]) & 0xFFFFFFu));
    }

    bool scrollColor(double amount) {
        std::shared_ptr<ColorValue> color = hoveredColor;
        if (color == nullptr || !color->available()) {
            return false;
        }
        int direction = amount > 0 ? 1 : -1;
        uint32_t argb = color->get();
        int alpha = (argb >> 24) & 0xFF;
        int r = (argb >> 16) & 0xFF;
        int g = (argb >> 8) & 0xFF;
        int b = argb & 0xFF;
        const std::string& channel = hoveredColorChannel;
        if (channel == "alpha" || channel == "red" || channel == "green" || channel == "blue") {
            int step = direction * 5;
            alpha = channel == "alpha" ? std::max(0, std::min(255, alpha + step)) : alpha;
            r = channel == "red" ? std::max(0, std::min(255, r + step)) : r;
            g = channel == "green" ? std::max(0, std::min(255, g + step)) : g;
            b = channel == "blue" ? std::max(0, std::min(255, b + step)) : b;
            color->set(((uint32_t) alpha << 24) | ((uint32_t) r << 16) | ((uint32_t) g << 8) | (uint32_t) b);
            return true;
        }
        float hsb[3];
        Ui::rgbToHsb(r, g, b, hsb);
        if (channel == "hue") {
            hsb[0] = std::fmod(hsb[0] + direction * 2.0f / 360.0f + 1.0f, 1.0f);
            hsb[1] = std::max(0.0001f, hsb[1]);
            hsb[2] = std::max(0.0001f, hsb[2]);
        } else if (channel == "sat") {
            hsb[1] = UiRender::saturate(hsb[1] + direction * 0.02f);
        } else {
            hsb[2] = UiRender::saturate(hsb[2] + direction * 0.02f);
        }
        color->set(((uint32_t) alpha << 24) | (Ui::hsbToRgb(hsb[0], hsb[1], hsb[2]) & 0xFFFFFFu));
        return true;
    }

    void openPicker(const std::shared_ptr<ColorValue>& color, float x, float y) {
        bool same = color->owner == pickerOwner;
        cancelColorEdit();
        if (same) {
            UiOverlays::close(UiOverlays::picker);
            return;
        }
        UiOverlays::open(UiOverlays::picker);
        pickerOwner = color->owner;
        pickerColor = color;
        pickerOpenedFrame = frameCounter;
        pickerOpenedPress = pressSerial;
        pickerX = x;
        pickerY = y;
    }

    void openSwatchMenu(const std::shared_ptr<ColorValue>& color, float x, float y) {
        UiOverlays::open(UiOverlays::swatch);
        UiState::remove("swatchMenu#open" + color->owner);
        cancelColorEdit();
        swatchMenuOwner = color->owner;
        swatchMenuColor = color;
        swatchMenuX = x;
        swatchMenuY = y;
    }

    void swatchMenuLayer() {
        float open = UiState::motionFrom("swatchMenu#open" + swatchMenuOwner, !swatchMenuOwner.empty() ? 1.0f : 0.0f,
                                         12.0f, 0.0f);
        if (open < 0.002f || swatchMenuOwner.empty()) {
            return;
        }
        if (swatchMenuColor == nullptr || !swatchMenuColor->available()) {
            swatchMenuOwner.clear();
            return;
        }
        MenuItems items;
        items.push_back(std::make_shared<SwatchMenuItem>(swatchMenuColor, 0,
                                                         std::string(I18n::tr("ui.panel.edit.copy")), 0xf0c5));
        items.push_back(std::make_shared<SwatchMenuItem>(swatchMenuColor, 1,
                                                         std::string(I18n::tr("ui.panel.edit.paste")), 0xf0ea));
        items.push_back(std::make_shared<SwatchMenuItem>(swatchMenuColor, 2,
                                                         std::string(I18n::tr("ui.panel.picker.reset")), 0xf0e2));
        swatchContextMenu.minWidth = 132.0f;
        swatchContextMenu.fill(items);
        float sizeX = swatchContextMenu.menuWidth();
        float sizeY = swatchContextMenu.menuHeight();
        float lx = limitX();
        float ly = limitY();
        float px = UiRender::clamp(swatchMenuX, 6.0f, std::max(6.0f, lx - sizeX - 6.0f));
        float py = UiRender::clamp(swatchMenuY, 6.0f, std::max(6.0f, ly - sizeY - 6.0f));
        float eased = 1.0f - (float) std::pow(1.0f - open, 3.0);
        float savedAlpha = UiRender::alphaMul;
        float savedScale = UiRender::scaleFactor;
        float savedPivotX = UiRender::pivotX;
        float savedPivotY = UiRender::pivotY;
        UiRender::alphaMul = savedAlpha * open;
        UiRender::scaleFactor = savedScale * UiRender::lerp(0.965f, 1.0f, eased);
        UiRender::pivotX = px * UiRender::uiScale;
        UiRender::pivotY = py * UiRender::uiScale;
        swatchRectX = px;
        swatchRectY = py;
        swatchRectW = sizeX;
        swatchRectH = sizeY;
        swatchContextMenu.bounds(px, py, 0, 0).paint();
        UiRender::alphaMul = savedAlpha;
        UiRender::scaleFactor = savedScale;
        UiRender::pivotX = savedPivotX;
        UiRender::pivotY = savedPivotY;
    }

    void colorPickerLayer() {
        if (!pickerOwner.empty() && (pickerColor == nullptr || !pickerColor->available())) {
            pickerOwner.clear();
        }
        float open = UiState::motionFrom("picker#open", !pickerOwner.empty() ? 1.0f : 0.0f, 12.0f, 0.0f);
        if (open < 0.002f || pickerOwner.empty()) {
            if (!colorEditing.empty()) {
                commitColorEdit();
            }
            return;
        }
        float sizeX = 214;
        float sizeY = pickerColor->hueOnly ? 35.0f : pickerColor->opaque ? 261.0f : 282.0f;
        float lx = limitX();
        float ly = limitY();
        float px = UiRender::clamp(pickerX, 6.0f, std::max(6.0f, lx - sizeX - 6.0f));
        float py = UiRender::clamp(pickerY, 6.0f, std::max(6.0f, ly - sizeY - 6.0f));
        markOverlayUnion(px, py, sizeX, sizeY);
        markAbove(px, py, sizeX, sizeY);
        pickerRectX = px;
        pickerRectY = py;
        pickerRectW = sizeX;
        pickerRectH = sizeY;

        float eased = 1.0f - (float) std::pow(1.0f - open, 3.0);
        float savedAlpha = UiRender::alphaMul;
        float savedScale = UiRender::scaleFactor;
        float savedPivotX = UiRender::pivotX;
        float savedPivotY = UiRender::pivotY;
        UiRender::alphaMul = savedAlpha * open;
        UiRender::scaleFactor = savedScale * UiRender::lerp(0.965f, 1.0f, eased);
        UiRender::pivotX = (px + sizeX * 0.5f) * UiRender::uiScale;
        UiRender::pivotY = py * UiRender::uiScale;

        UiRender::shadow(px, py, sizeX, sizeY, 14.0f, 10.0f, 4.0f, UiTheme::shadow());
        UiWidgets::overlayPanel(px, py, sizeX, sizeY, 14.0f, UiTheme::surface(), 0xF);

        ColorPickerWidget(pickerColor, false,
                          frameCounter > pickerOpenedFrame && pressSerial != pickerOpenedPress &&
                                  swatchMenuOwner.empty())
                .bounds(px, py, sizeX, sizeY)
                .paint();

        UiRender::alphaMul = savedAlpha;
        UiRender::scaleFactor = savedScale;
        UiRender::pivotX = savedPivotX;
        UiRender::pivotY = savedPivotY;
    }

    bool insideRect(bool active, float x, float y, float w, float h) {
        return active && mouseX >= x && mouseX <= x + w && mouseY >= y && mouseY <= y + h;
    }

    std::string pickerModeName() {
        return pickerMode == 0 ? "HEX" : (pickerMode == 1 ? "RGB" : "HSV");
    }

    void pickerCursor(float cx, float cy, uint32_t argb) {
        UiRender::circle(cx, cy, 7.0f, UiTheme::pickerRing());
        UiRender::circle(cx, cy, 5.2f, argb | 0xFF000000u);
    }

    void pickerHandle(float cx, float cy, uint32_t argb) {
        UiRender::roundRect(cx - 5, cy - 8, 10, 16, 5.0f, UiTheme::pickerRing());
        UiRender::roundRect(cx - 3.4f, cy - 6.4f, 6.8f, 12.8f, 3.4f, argb);
    }

    std::vector<std::shared_ptr<MenuItem>> pickerModes() {
        MenuItems modes;
        modes.push_back(std::make_shared<PickerModeItem>(0, "HEX", 0xf1fc));
        modes.push_back(std::make_shared<PickerModeItem>(1, "RGB", 0xf53f));
        modes.push_back(std::make_shared<PickerModeItem>(2, "HSV", 0xf5c3));
        return modes;
    }

    void pickerModeLayer(const std::string& owner, float x, float baseYPos) {
        float open =
                UiState::motionFrom("pickerMode#open" + owner, owner == pickerModeOwner ? 1.0f : 0.0f, 12.0f, 0.0f);
        if (open < 0.002f) {
            return;
        }
        pickerModeMenu.fill(pickerModes());
        float sizeY = pickerModeMenu.menuHeight();
        float sy = baseYPos - sizeY - 6;
        float eased = 1.0f - (float) std::pow(1.0f - open, 3.0);
        float savedAlpha = UiRender::alphaMul;
        float savedScale = UiRender::scaleFactor;
        float savedPivotX = UiRender::pivotX;
        float savedPivotY = UiRender::pivotY;
        UiRender::alphaMul = savedAlpha * open;
        UiRender::scaleFactor = savedScale * UiRender::lerp(0.965f, 1.0f, eased);
        UiRender::pivotX = x * UiRender::uiScale;
        UiRender::pivotY = (sy + sizeY) * UiRender::uiScale;
        pickerModeMenu.block(owner != pickerModeOwner);
        pickerModeMenu.bounds(x, sy, 0, 0).paint();
        UiRender::alphaMul = savedAlpha;
        UiRender::scaleFactor = savedScale;
        UiRender::pivotX = savedPivotX;
        UiRender::pivotY = savedPivotY;
    }

    void openMenu(const std::string& owner, std::function<MenuItems()> items, float x, float y, float minWidth) {
        ActionMenuItem::resetConfirmation();
        if (owner == menuOwner) {
            UiOverlays::close(UiOverlays::menu);
            return;
        }
        UiOverlays::open(UiOverlays::menu);
        contextMenu.closeChild();
        menuOwner = owner;
        menuItems = std::move(items);
        menuX = x;
        menuY = y;
        menuMinWidth = minWidth;
        UiState::remove("contextMenu#open");
    }

    void openMenu(const std::string& owner, const MenuItems& items, float x, float y, float minWidth) {
        openMenu(owner, std::function<MenuItems()>([items] { return items; }), x, y, minWidth);
    }

    void closeMenu() {
        if (!menuOwner.empty()) {
            UiOverlays::close(UiOverlays::menu);
        }
    }

    void menuLayer() {
        float open = UiState::motionFrom("contextMenu#open", !menuOwner.empty() ? 1.0f : 0.0f, 12.0f, 0.0f);
        if (open < 0.002f || menuOwner.empty() || !menuItems) {
            return;
        }
        contextMenu.minWidth = menuMinWidth;
        contextMenu.fill(menuItems());
        float sizeX = contextMenu.menuWidth();
        float sizeY = contextMenu.menuHeight();
        float px = UiRender::clamp(menuX, 6.0f, std::max(6.0f, limitX() - sizeX - 6.0f));
        float py = UiRender::clamp(menuY, 6.0f, std::max(6.0f, limitY() - sizeY - 6.0f));
        float eased = 1.0f - (float) std::pow(1.0f - open, 3.0);
        float savedAlpha = UiRender::alphaMul;
        float savedScale = UiRender::scaleFactor;
        float savedPivotX = UiRender::pivotX;
        float savedPivotY = UiRender::pivotY;
        UiRender::alphaMul = savedAlpha * open;
        UiRender::scaleFactor = savedScale * UiRender::lerp(0.965f, 1.0f, eased);
        UiRender::pivotX = px * UiRender::uiScale;
        UiRender::pivotY = py * UiRender::uiScale;
        contextMenu.bounds(px, py, 0, 0).paint();
        UiRender::alphaMul = savedAlpha;
        UiRender::scaleFactor = savedScale;
        UiRender::pivotX = savedPivotX;
        UiRender::pivotY = savedPivotY;
    }

    void openLink(const std::string& url) {
        if (url.empty() || !(url.starts_with("http://") || url.starts_with("https://"))) {
            return;
        }
#if defined(_WIN32)
        ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#endif
    }

    void markDoc(const std::string& target, const std::string& text, float anchorX, float rowY) {
        if (target.empty() || text.empty()) {
            return;
        }
        docHoverNext = target;
        docHoverNextText = text;
        docHoverX = anchorX;
        docHoverY = rowY;
    }

    void advanceDocHover() {
        if (docHoverNext.empty()) {
            docHoverTarget.clear();
            docHoverTime = 0;
            return;
        }
        docHoverText = docHoverNextText;
        if (docHoverNext != docHoverTarget) {
            docHoverTarget = docHoverNext;
            docHoverTime = 0;
            UiState::remove("doc#reveal");
        } else {
            docHoverTime += UiRender::deltaTime();
        }
    }

    void docLayer() {
        advanceDocHover();
        bool ready = !docHoverTarget.empty() && docHoverTime >= 1.0f;
        float open = UiState::motionFrom("doc#reveal", ready ? 1.0f : 0.0f, 16.0f, 0.0f);
        if (open < 0.002f || docHoverTarget.empty()) {
            return;
        }

        float lx = limitX();
        float ly = limitY();
        float contentPad = 14.0f;
        float lineH = 19.0f;
        float room = std::max(180.0f, lx - docHoverX - 26.0f);
        float maxW = std::min(380.0f, room);
        std::vector<std::string> lines =
                UiFont::wrap(docHoverText, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, maxW - contentPad * 2);
        float widest = 0.0f;
        for (const std::string& line : lines) {
            widest = std::max(widest, UiFont::width(line, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL));
        }
        float sizeX = std::min(maxW, widest + contentPad * 2);
        float sizeY = std::min(lines.size() * lineH + contentPad * 2 - 4.0f, ly - 24.0f);

        float px = docHoverX + 10.0f;
        if (px + sizeX > lx - 6.0f) {
            px = std::max(6.0f, docHoverX - 10.0f - sizeX);
        }
        float py = UiRender::clamp(docHoverY - 8.0f, 6.0f, std::max(6.0f, ly - sizeY - 6.0f));

        float eased = 1.0f - (float) std::pow(1.0f - open, 3.0);
        float savedAlpha = UiRender::alphaMul;
        float savedScale = UiRender::scaleFactor;
        float savedPivotX = UiRender::pivotX;
        float savedPivotY = UiRender::pivotY;
        UiRender::alphaMul = savedAlpha * open;
        UiRender::scaleFactor = savedScale * UiRender::lerp(0.965f, 1.0f, eased);
        UiRender::pivotX = px * UiRender::uiScale;
        UiRender::pivotY = (py + 20.0f) * UiRender::uiScale;

        UiRender::shadow(px, py, sizeX, sizeY, 12.0f, 12.0f, 4.0f, UiTheme::shadow());
        UiRender::roundRect(px, py, sizeX, sizeY, 12.0f, UiTheme::docSurface());
        UiWidgets::overlayPanel(px, py, sizeX, sizeY, 12.0f, UiTheme::docSurface(), 0xF);

        UiRender::enableScissor((int) UiRender::transformX(px), (int) UiRender::transformY(py),
                                (int) std::ceil(UiRender::transformX(px + sizeX)),
                                (int) std::ceil(UiRender::transformY(py + sizeY)));
        for (size_t i = 0; i < lines.size(); i++) {
            UiRender::textY(lines[i], px + contentPad, py + contentPad - 2.0f + i * lineH, lineH,
                            UiTheme::textSecondary(), UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
        }
        UiRender::unscissor();

        UiRender::alphaMul = savedAlpha;
        UiRender::scaleFactor = savedScale;
        UiRender::pivotX = savedPivotX;
        UiRender::pivotY = savedPivotY;
    }
}
