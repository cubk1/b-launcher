#include "NewUi.h"
#include "UiSound.h"
#include "UiCommon.h"
#include "UiFont.h"
#include "UiInput.h"
#include "UiRender.h"
#include "UiState.h"
#include "UiTheme.h"
#include "UiWidgets.h"
#include "../gl/ShaderUtil.h"
#include "../overlay/UiOverlays.h"
#include "../widget/InputWidget.h"

#include "imgui.h"

#include <core/base/i18n.hpp>

#include <algorithm>
#include <cmath>

namespace NewUi {

    namespace {
        constexpr size_t POPUP_SEARCH_MIN = 12;
        constexpr float POPUP_SEARCH_H = 32.0f;
        std::string popupFilter;
        bool popupSearchFocused = false;
        float popupGripLit = 0.0f;

        bool searchable(Choice& choice, size_t count) {
            return count >= POPUP_SEARCH_MIN && !choice.reorderable();
        }

        std::string folded(std::string text) {
            for (char& c : text) {
                if (c >= 'A' && c <= 'Z') {
                    c = (char) (c - 'A' + 'a');
                }
            }
            return text;
        }
    }

    void endPopupSearch() {
        popupSearchFocused = false;
        if (UiInput::isFocused(INPUT_POPUP)) {
            UiInput::blur();
        }
    }

    void openChoice(const std::shared_ptr<Choice>& choice, float anchorX, float anchorY, float width,
                    const std::string& source) {
        bool same = popupOpen && choice->owner == popupOwner && source == popupSource;
        cancelColorEdit();
        if (same) {
            UiOverlays::close(UiOverlays::popup);
            return;
        }
        UiOverlays::open(UiOverlays::popup);
        std::vector<std::string> nextOptions = choice->options();
        std::vector<std::string> stale = popupChoice == nullptr ? std::vector<std::string>() : popupChoice->options();
        stale.insert(stale.end(), nextOptions.begin(), nextOptions.end());
        for (const std::string& option : stale) {
            UiState::remove("popup#row" + option);
            UiState::remove("popup#lift" + option);
        }
        bool anySelected = false;
        for (size_t i = 0; i < nextOptions.size() && !anySelected; i++) {
            anySelected = choice->selected(nextOptions[i]);
        }
        UiState::put("popup#checks", choice->multi() && anySelected ? 1.0f : 0.0f);
        UiState::put("popup#open", 0.0f);
        UiState::remove("popup#height");
        UiInput::set(INPUT_POPUP, "");
        popupFilter.clear();
        if (searchable(*choice, nextOptions.size())) {
            UiInput::focus(INPUT_POPUP, 40);
        } else {
            endPopupSearch();
        }
        popupOpen = true;
        popupChoice = choice;
        popupOwner = choice->owner;
        popupSource = source;
        popupMulti = choice->multi();
        popupAnchorX = anchorX;
        popupAnchorY = anchorY;
        popupWidth = width;
        popupOpenedFrame = frameCounter;
        popupOpenedPress = pressSerial;
        popupScroll = centerScrollFor(choice);
        popupScrollSmooth = popupScroll;
    }

    float centerScrollFor(const std::shared_ptr<Choice>& choice) {
        std::vector<std::string> options = choice->options();
        if (options.size() <= 6) {
            return 0;
        }
        int index = -1;
        for (size_t i = 0; i < options.size() && index < 0; i++) {
            if (choice->selected(options[i])) {
                index = (int) i;
            }
        }
        if (index < 0) {
            return 0;
        }
        float viewH = 6 * 32.0f;
        float contentH = options.size() * 32.0f;
        return UiRender::clamp(index * 32.0f + 16.0f - viewH * 0.5f, 0, contentH - viewH);
    }

    float listScrollbar(const std::string& owner, float trackX, float trackY, float trackH, float viewH,
                        float maxScroll, float shown, float scroll) {
        float thumbH = std::max(24.0f, trackH * (viewH / (viewH + maxScroll)));
        float thumbY = trackY + (trackH - thumbH) * (shown / maxScroll);
        bool dragging = owner == scrollDragOwner;
        bool trackHover = hit(trackX - 3, trackY, 10, trackH);
        if (!dragging && pendingClick && !clickConsumed && trackHover) {
            clickConsumed = true;
            scrollDragOwner = owner;
            scrollDragOffset = rawHit(trackX - 3, thumbY, 10, thumbH) ? mouseY - thumbY : thumbH * 0.5f;
            dragging = true;
        }
        if (dragging) {
            if (!mouseDown) {
                scrollDragOwner.clear();
            } else {
                float ratio =
                        UiRender::saturate((mouseY - scrollDragOffset - trackY) / std::max(1.0f, trackH - thumbH));
                scroll = ratio * maxScroll;
                thumbY = trackY + (trackH - thumbH) * ratio;
            }
        }
        float lit = UiState::motion(owner + "#thumb", dragging ? 1.0f : (trackHover ? 0.6f : 0.0f), 18.0f);
        UiRender::roundRect(trackX, trackY, 4, trackH, 2.0f, UiTheme::scrollTrack());
        UiRender::roundRect(trackX, thumbY, 4, thumbH, 2.0f,
                            UiRender::mix(UiTheme::scrollThumb(), UiTheme::textFaint(), lit));
        return scroll;
    }

    std::string tooltipWaiting;
    float tooltipWaited = 0.0f;
    constexpr float TOOLTIP_DELAY = 0.5f;

    void tooltipNow(const std::string& text, float x, float y) {
        if (tooltipWaiting != text) {
            tooltipWaiting = text;
            tooltipWaited = TOOLTIP_DELAY;
        }
        tooltipText = text;
        tooltipX = x;
        tooltipY = y;
    }

    void tooltipLayer() {
        if (tooltipText.empty()) {
            tooltipWaiting.clear();
            tooltipWaited = 0.0f;
            return;
        }
        if (tooltipText != tooltipWaiting) {
            tooltipWaiting = tooltipText;
            tooltipWaited = 0.0f;
        }
        tooltipWaited += UiRender::deltaTime();
        if (tooltipWaited < TOOLTIP_DELAY) {
            tooltipText.clear();
            return;
        }
        float fadeIn = UiRender::saturate((tooltipWaited - TOOLTIP_DELAY) / 0.12f);
        float savedTipAlpha = UiRender::alphaMul;
        UiRender::alphaMul = savedTipAlpha * fadeIn;
        drawTooltip();
        UiRender::alphaMul = savedTipAlpha;
    }

    void drawTooltip() {
        float w = UiFont::width(tooltipText, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + 22;
        UiRender::shadow(tooltipX, tooltipY, w, 28, 9.0f, 8.0f, 3.0f, UiTheme::shadow());
        UiWidgets::overlayPanel(tooltipX, tooltipY, w, 28, 9.0f, UiTheme::surfaceRaised(), 0xF);
        UiRender::textY(tooltipText, tooltipX + 11, tooltipY, 28, UiTheme::textPrimary(), UiFont::MEDIUM,
                        UiWidgets::TEXT_CONTROL);
        tooltipText.clear();
    }

    void popupLayer() {
        float open = UiState::motionFrom("popup#open", popupOpen ? 1.0f : 0.0f, 12.0f, 0.0f);
        if (open < 0.002f) {
            return;
        }
        if (popupChoice == nullptr) {
            return;
        }
        std::shared_ptr<Choice> choice = popupChoice;
        std::vector<std::string> all = choice->options();
        int total = (int) all.size();
        bool search = searchable(*choice, all.size());
        std::string query = search ? folded(Ui::trim(UiInput::get(INPUT_POPUP))) : std::string();
        if (query != popupFilter) {
            popupFilter = query;
            popupScroll = 0;
            popupScrollSmooth = 0;
        }
        std::vector<std::string> labels;
        std::vector<std::string> details;
        std::vector<std::string> options;
        labels.reserve(total);
        details.reserve(total);
        for (const std::string& option : all) {
            labels.push_back(choice->optionLabel(option));
            details.push_back(choice->optionDetail(option));
            if (query.empty() || folded(labels.back()).find(query) != std::string::npos ||
                folded(details.back()).find(query) != std::string::npos ||
                folded(option).find(query) != std::string::npos) {
                options.push_back(option);
            }
        }
        int count = (int) options.size();
        int maxVisible = 6;
        bool scrollable = count > maxVisible;
        if (popupOpen && search && popupSearchFocused && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            UiOverlays::close(UiOverlays::popup);
        }
        if (popupOpen && search && popupSearchFocused && !query.empty() && count > 0 &&
            (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false))) {
            UiSound::request(UiSound::TICK);
            choice->choose(options.front());
            if (!popupMulti) {
                popupOpen = false;
                endPopupSearch();
            }
        }
        static std::vector<std::string> measuredLabels;
        static std::vector<std::string> measuredDetails;
        static float measuredScale = 0.0f;
        static float measuredWidest = 0.0f;
        static unsigned measuredFonts = 0;
        float scaleNow = UiRender::stableScale();
        if (labels != measuredLabels || details != measuredDetails || scaleNow != measuredScale ||
            measuredFonts != UiFont::generation()) {
            measuredFonts = UiFont::generation();
            measuredLabels = std::move(labels);
            measuredDetails = std::move(details);
            measuredScale = scaleNow;
            measuredWidest = 0.0f;
            for (int i = 0; i < count; i++) {
                const std::string& detail = measuredDetails[i];
                float extra =
                        detail.empty() ? 0.0f : 24.0f + UiFont::width(detail, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
                measuredWidest = std::max(measuredWidest,
                                          UiFont::width(measuredLabels[i], UiFont::MEDIUM, UiWidgets::TEXT_CONTROL) + extra);
            }
        }
        float widest = measuredWidest;
        bool anyOptionIcon =
                choice->anchorGlyphs() || std::any_of(all.begin(), all.end(), [&](const std::string& option) {
                    return !choice->optionIcon(option).empty() || choice->optionImage(option) != 0 ||
                            choice->optionMark(option);
                });
        if (anyOptionIcon) {
            widest += 18;
        }
        bool anySelected = false;
        for (int i = 0; i < total && popupMulti && !anySelected; i++) {
            anySelected = choice->selected(all[i]);
        }
        float checkColumn = UiState::motion("popup#checks", popupMulti && anySelected ? 1.0f : 0.0f, 16.0f);
        float textIndent = 14.0f + 20.0f * checkColumn;
        float sizeX =
                std::max(popupWidth,
                         widest + textIndent + 20 + (total > maxVisible ? 12 : 0) + (choice->reorderable() ? 24 : 0));
        float searchH = search ? POPUP_SEARCH_H : 0.0f;
        float fullH = std::min(total, maxVisible) * 32.0f + 8.0f + searchH;
        float fitH = std::min(std::max(count, 1), maxVisible) * 32.0f + 8.0f + searchH;
        float sizeY = search ? UiState::motionFrom("popup#height", fitH, 22.0f, fitH) : fullH;
        float viewH = sizeY - 8.0f - searchH;
        float contentH = count * 32.0f;
        if (!scrollable) {
            popupScroll = 0;
        }
        popupScroll = UiRender::clamp(popupScroll, 0, std::max(0.0f, contentH - viewH));
        popupScrollSmooth = UiRender::clamp(UiRender::approach(popupScrollSmooth, popupScroll, 18.0f), 0,
                                            std::max(0.0f, contentH - viewH));
        float px = popupAnchorX;
        float py = popupAnchorY + (23.0f - sizeY) * 0.5f;
        float lx = limitX();
        float ly = limitY();
        px = UiRender::clamp(px, 6.0f, std::max(6.0f, lx - sizeX - 6.0f));
        py = UiRender::clamp(py, 6.0f, std::max(6.0f, ly - sizeY - 6.0f));

        float eased = 1.0f - (float) std::pow(1.0f - open, 3.0);
        float savedAlpha = UiRender::alphaMul;
        float savedScale = UiRender::scaleFactor;
        float savedPivotX = UiRender::pivotX;
        float savedPivotY = UiRender::pivotY;
        float savedOffsetY = UiRender::offsetY;
        UiRender::alphaMul = savedAlpha * UiRender::panelFade(open);
        UiRender::scaleFactor = savedScale * UiRender::lerp(0.965f, 1.0f, eased);
        UiRender::pivotX = (px + sizeX * 0.5f) * UiRender::uiScale;
        UiRender::pivotY = py * UiRender::uiScale;
        float pixel = UiRender::pixelScale();
        UiRender::offsetY = savedOffsetY + std::round((1.0f - eased) * 8.0f * UiRender::uiScale * pixel) / pixel;

        UiRender::shadow(px, py, sizeX, sizeY, 12, 9.0f, 4.0f, UiTheme::shadow());
        UiWidgets::overlayPanel(px, py, sizeX, sizeY, 12, UiTheme::surface(), 0xF);
        UiRender::alphaMul = savedAlpha * UiRender::contentFade(open);

        if (popupOpen) {
            markOverlayUnion(px, py, sizeX, sizeY);
            markAbove(px, py, sizeX, sizeY);
        }
        popupRectX = px;
        popupRectY = py;
        popupRectW = sizeX;
        popupRectH = sizeY;
        bool accepts = popupOpen && frameCounter > popupOpenedFrame && pressSerial != popupOpenedPress;
        bool reorderable = choice->reorderable();
        if (search) {
            float fieldX = px + 6.0f;
            float fieldY = py + 6.0f;
            float fieldW = sizeX - 12.0f;
            float fieldH = 26.0f;
            bool focused = UiInput::isFocused(INPUT_POPUP);
            UiRender::roundRect(fieldX, fieldY, fieldW, fieldH, 7.0f, UiTheme::overlay(10));
            UiRender::outline(fieldX, fieldY, fieldW, fieldH, 7.0f,
                              focused ? UiTheme::accent() : UiTheme::border(UiTheme::outlineSoft()));
            UiWidgets::icon(Ui::glyph(0xf002), fieldX + 13.0f, fieldY + fieldH * 0.5f, UiTheme::textFaint(), 10.0f);
            InputWidget input(INPUT_POPUP);
            input.area(fieldX + 26.0f, fieldW - 34.0f, UiWidgets::TEXT_CONTROL, 14.0f)
                    .limit(40)
                    .hint(std::string(I18n::tr("ui.panel.popup.search")))
                    .bounds(fieldX, fieldY, fieldW, fieldH)
                    .block(!popupOpen);
            input.paint();
            if (count == 0) {
                std::string none(I18n::tr("ui.panel.popup.no_match"));
                float noneW = UiFont::width(none, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
                UiRender::textY(none, px + (sizeX - noneW) * 0.5f, py + 4 + searchH, 32.0f, UiTheme::textFaint(),
                                UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
            }
        }
        float rowW = sizeX - 8 - (scrollable ? 14 : 0);
        float listTop = py + 4 + searchH - UiRender::snapLayout(popupScrollSmooth);
        int dropIndex = -1;
        if (popupDragFrom >= count || (popupDragFrom >= 0 && !reorderable)) {
            popupDragFrom = -1;
        }
        if (popupDragFrom >= 0) {
            dropIndex = std::max(0, std::min(count - 1, Ui::round((mouseY - popupDragGrab - listTop) / 32.0f)));
        }
        popupGripLit = UiState::motion("popup#grips", popupDragFrom >= 0 ? 1.0f : 0.0f, 14.0f);
        float viewTop = py + 4 + searchH;
        UiRender::enableScissor((int) (UiRender::transformX(px)), (int) (UiRender::transformY(viewTop)),
                                (int) std::ceil(UiRender::transformX(px + sizeX)),
                                (int) std::ceil(UiRender::transformY(viewTop + viewH)));
        for (int i = 0; i < count; i++) {
            const std::string& option = options[i];
            float shiftTarget = 0.0f;
            if (popupDragFrom >= 0 && popupDragFrom < dropIndex && i > popupDragFrom && i <= dropIndex) {
                shiftTarget = -32.0f;
            } else if (popupDragFrom >= 0 && popupDragFrom > dropIndex && i >= dropIndex && i < popupDragFrom) {
                shiftTarget = 32.0f;
            }
            float shift = reorderable ? UiState::motion("popup#shift" + option, shiftTarget, 20.0f) : 0.0f;
            if (i == popupDragFrom) {
                continue;
            }
            float rx = px + 4;
            float ry = listTop + i * 32 + shift;
            if (ry + 32 < viewTop || ry > viewTop + viewH) {
                continue;
            }
            bool inView = mouseY >= viewTop && mouseY <= viewTop + viewH;
            bool keyTarget = search && i == 0 && !query.empty() && !rawHit(px, viewTop, sizeX, viewH);
            bool rowHover = popupOpen && popupDragFrom < 0 && ((hit(rx, ry, rowW, 32) && inView) || keyTarget);
            float hover = UiState::motion("popup#row" + option, rowHover ? 1.0f : 0.0f, 22.0f);
            float lift = UiState::motion("popup#lift" + option, 0.0f, 16.0f);
            if (lift > 0.001f) {
                float savedLiftAlpha = UiRender::alphaMul;
                UiRender::alphaMul = savedLiftAlpha * lift;
                UiRender::shadow(rx, ry, rowW, 32, 8.0f, 6.0f, 2.0f, UiTheme::shadow());
                UiRender::roundRect(rx + 2, ry + 2, rowW - 4, 28, 8, UiTheme::surfaceRaised());
                UiRender::alphaMul = savedLiftAlpha;
            }
            popupRow(option, rx, ry, rowW, textIndent, checkColumn, hover, reorderable);
            if (reorderable && accepts && popupDragFrom < 0 && inView && pendingClick && !clickConsumed &&
                hit(rx + rowW - 26, ry, 26, 32)) {
                clickConsumed = true;
                popupDragFrom = i;
                popupDragGrab = mouseY - ry;
            } else if (accepts && popupDragFrom < 0 && click(rx, ry, rowW, 32)) {
                UiSound::request(UiSound::TICK);
                choice->choose(option);
                if (!popupMulti) {
                    popupOpen = false;
                    endPopupSearch();
                }
            }
        }
        if (popupDragFrom >= 0) {
            std::string dragged = options[popupDragFrom];
            float dragY = UiRender::clamp(mouseY - popupDragGrab, viewTop - 8, viewTop + viewH - 24);
            UiRender::shadow(px + 4, dragY, rowW, 32, 8.0f, 6.0f, 2.0f, UiTheme::shadow());
            UiRender::roundRect(px + 6, dragY + 2, rowW - 4, 28, 8, UiTheme::surfaceRaised());
            popupRow(dragged, px + 4, dragY, rowW, textIndent, checkColumn, 1.0f, true);
            if (!mouseDown) {
                UiState::put("popup#shift" + dragged, dragY - (listTop + dropIndex * 32));
                UiState::put("popup#row" + dragged, 1.0f);
                UiState::put("popup#lift" + dragged, 1.0f);
                for (int i = 0; i < count; i++) {
                    if (i == popupDragFrom) {
                        continue;
                    }
                    int moved = popupDragFrom < dropIndex && i > popupDragFrom && i <= dropIndex
                            ? -1
                            : (popupDragFrom > dropIndex && i >= dropIndex && i < popupDragFrom ? 1 : 0);
                    float current = UiState::getOrDefault("popup#shift" + options[i], 0.0f);
                    UiState::put("popup#shift" + options[i], current - moved * 32.0f);
                }
                choice->reorder(popupDragFrom, dropIndex);
                popupDragFrom = -1;
            }
        }

        UiRender::unscissor();
        if (scrollable) {
            float trackX = px + sizeX - 10;
            float trackY = viewTop + 2;
            float trackH = viewH - 4;
            float thumbH = std::max(24.0f, trackH * (viewH / contentH));
            float maxScrollLocal = std::max(1.0f, contentH - viewH);
            float thumbY = trackY + (trackH - thumbH) * (popupScrollSmooth / maxScrollLocal);
            bool dragging = scrollDragOwner == "popup";
            if (!dragging && popupOpen && pendingClick && !clickConsumed && hit(trackX - 4, trackY, 14, trackH)) {
                clickConsumed = true;
                scrollDragOwner = "popup";
                scrollDragOffset = rawHit(trackX - 4, thumbY, 14, thumbH) ? mouseY - thumbY : thumbH * 0.5f;
                dragging = true;
            }
            if (dragging) {
                if (!mouseDown) {
                    scrollDragOwner.clear();
                } else {
                    float ratio =
                            UiRender::saturate((mouseY - scrollDragOffset - trackY) / std::max(1.0f, trackH - thumbH));
                    popupScroll = ratio * maxScrollLocal;
                    popupScrollSmooth = popupScroll;
                    thumbY = trackY + (trackH - thumbH) * ratio;
                }
            }
            UiRender::roundRect(trackX, trackY, 6, trackH, 3.0f, UiTheme::surfaceRaised());
            UiRender::roundRect(trackX, thumbY, 6, thumbH, 3.0f,
                                dragging ? UiTheme::textFaint() : UiTheme::outlineSoft());
        }

        popupSearchFocused = popupOpen && UiInput::isFocused(INPUT_POPUP);
        UiRender::alphaMul = savedAlpha;
        UiRender::scaleFactor = savedScale;
        UiRender::pivotX = savedPivotX;
        UiRender::pivotY = savedPivotY;
        UiRender::offsetY = savedOffsetY;
    }

    void popupRow(const std::string& option, float rx, float ry, float rowW, float textIndent, float checkColumn,
                  float hover, bool grip) {
        if (hover > 0.001f) {
            UiRender::roundRect(rx + 2, ry + 2, rowW - 4, 32 - 4, 8, UiTheme::overlay(Ui::round(14 * hover)));
        }
        bool selected = popupChoice != nullptr && popupChoice->selected(option);
        if (selected && checkColumn > 0.01f) {
            float savedCheckAlpha = UiRender::alphaMul;
            UiRender::alphaMul = savedCheckAlpha * checkColumn;
            UiWidgets::check(rx + 16, ry + 16, UiTheme::textPrimary());
            UiRender::alphaMul = savedCheckAlpha;
        }
        std::string label = popupChoice != nullptr ? popupChoice->optionLabel(option) : option;
        std::string optionGlyph = popupChoice != nullptr ? popupChoice->optionIcon(option) : std::string();
        uint32_t optionImage = popupChoice != nullptr ? popupChoice->optionImage(option) : 0u;
        float optionTextX = rx + textIndent;
        uint32_t optionColor = popupChoice != nullptr ? popupChoice->optionColor(option, selected)
                                                      : (selected ? UiTheme::textPrimary() : UiTheme::textMuted());
        if (popupChoice != nullptr && popupChoice->anchorGlyphs()) {
            UiWidgets::anchorGlyph(option, optionTextX + 6, ry + 16, optionColor);
            optionTextX += 18;
        } else if (popupChoice != nullptr && popupChoice->optionMark(option)) {
            popupChoice->paintOptionMark(option, optionTextX - 1, ry + 9, 14.0f);
            optionTextX += 18;
        } else if (optionImage != 0) {
            float imageRadius = popupChoice->optionImageRadius(option);
            if (imageRadius > 0.0f) {
                ShaderUtil::roundTex(UiRender::transformX(optionTextX - 1), UiRender::transformY(ry + 9),
                                     UiRender::transformW(14.0f), UiRender::transformW(14.0f),
                                     UiRender::transformW(imageRadius), optionImage, 0.0f, 0.0f, 1.0f, 1.0f,
                                     UiRender::applyAlpha(0xFFFFFFFFu));
            } else {
                UiRender::texture(optionImage, optionTextX - 1, ry + 9, 14, 14);
            }
            optionTextX += 18;
        } else if (!optionGlyph.empty()) {
            UiWidgets::iconBeside(optionGlyph, optionTextX + 6, label, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL, ry, 32,
                                  optionColor, 10.5f);
            optionTextX += 18;
        }
        UiRender::textY(label, optionTextX, ry, 32, optionColor, UiFont::MEDIUM, UiWidgets::TEXT_CONTROL);
        std::string detail = popupChoice != nullptr ? popupChoice->optionDetail(option) : std::string();
        if (!detail.empty()) {
            float detailW = UiFont::width(detail, UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
            UiRender::textY(detail, rx + rowW - 12.0f - (grip ? 26.0f : 0.0f) - detailW, ry, 32, UiTheme::textMuted(),
                            UiFont::MEDIUM, UiWidgets::TEXT_SMALL);
        }
        if (grip) {
            bool gripHover = hit(rx + rowW - 26, ry, 26, 32);
            UiWidgets::icon(Ui::glyph(0xf58e), rx + rowW - 14, ry + 16,
                            gripHover ? UiTheme::textSecondary()
                                      : UiRender::mix(UiTheme::textFaint(), UiTheme::textSecondary(), popupGripLit),
                            10.0f);
        }
    }
}
